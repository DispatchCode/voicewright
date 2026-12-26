/* SPDX-License-Identifier: GPL-2.0-only */
/* Voicewright: pitch, formants and resonance of a voice in real time.
 *
 * Usage: voicewright [file]     WAV, MP3 or FLAC; listens to the microphone by default */
#include "analyzer.h"
#include "audio.h"
#include "drift.h"
#include "history.h"
#include "layout.h"
#include "model/voice_model.h"
#include "profile.h"
#include "reference.h"
#include "session.h"
#include "ui.h"

#include "raylib.h"

#include <stdarg.h>
#include <stdio.h>
#include <time.h>

typedef struct {
    Audio *audio; /* NULL when no source is available */
    Analyzer analyzer;
    Session session;
    VoiceModel *model;
    Drift drift;
    Reference reference;
    TargetRange target;
    History history;
    Layout layout;
    char reference_path[1024], history_path[1024], layout_path[1024];
    bool paused;
    bool source_ended; /* already reported */
    char message[320];
} App;

static void set_message(App *app, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(app->message, sizeof app->message, format, arguments);
    va_end(arguments);
}

/* Files are left out: old recordings would end up under today's date. */
static void save_to_history(App *app)
{
    HistoryEntry entry;
    if (!app->audio || !audio_is_microphone(app->audio) ||
        !history_summarize(&entry, &app->session, time(NULL)))
        return;
    if (history_add(&app->history, app->history_path, &entry))
        set_message(app, "Session added to the history.");
    else
        set_message(app, "Session not saved: cannot write to the program folder.");
}

static void start_new_session(App *app)
{
    app->message[0] = '\0';
    save_to_history(app);
    session_clear(&app->session);
    analyzer_reset(&app->analyzer);
    drift_reset(&app->drift);
    voice_model_reset(app->model);
}

static void replace_source(App *app, Audio *audio)
{
    audio_close(app->audio);
    app->audio = audio;
    app->paused = false;
    app->source_ended = false;
}

static void open_file(App *app, const char *path)
{
    Audio *audio = audio_open_file(path);
    if (!audio) {
        set_message(app, "Cannot read this file: WAV, MP3 or FLAC expected.");
        return;
    }
    start_new_session(app); /* before the old source goes away */
    replace_source(app, audio);
}

static void open_microphone(App *app)
{
    replace_source(app, NULL); /* some systems do not share the device */
    app->audio = audio_open_microphone();
    if (!app->audio)
        set_message(app, "No microphone: check the connection and permissions, then press R.");
}

/* Also the way back to the microphone after a file or a disconnection. */
static void restart(App *app)
{
    start_new_session(app);
    if (!app->audio || !audio_is_microphone(app->audio) || audio_finished(app->audio))
        open_microphone(app);
}

static void export_csv(App *app)
{
    char name[64];
    const time_t now = time(NULL);
    strftime(name, sizeof name, "voicewright_%Y-%m-%d_%H-%M-%S.csv", localtime(&now));

    FILE *file = fopen(name, "w");
    bool saved = file != NULL;
    if (file) {
        session_write_csv(&app->session, file);
        saved = !ferror(file);
        saved = fclose(file) == 0 && saved;
    }
    set_message(app, saved ? "Saved %s in the current folder." : "Cannot write %s.", name);
}

/* Next to the executable, so it is found whatever folder the program starts from. */
static void make_data_path(char *path, size_t size, const char *name)
{
    snprintf(path, size, "%s%s", GetApplicationDirectory(), name);
}

static void load_saved_data(App *app)
{
    make_data_path(app->reference_path, sizeof app->reference_path, "voicewright_reference.txt");
    make_data_path(app->layout_path, sizeof app->layout_path, "voicewright_layout.txt");
    make_data_path(app->history_path, sizeof app->history_path, "voicewright_history.csv");
    reference_load(&app->reference, app->reference_path);
    layout_load(&app->layout, app->layout_path);
    if (!history_open(&app->history, app->history_path))
        set_message(app, "The program folder is not writable: nothing will be remembered.");
}

static void set_reference(App *app)
{
    if (!reference_from_session(&app->reference, &app->session))
        set_message(app, "Not enough voice for a reference: at least 8 seconds are needed.");
    else if (!reference_save(&app->reference, app->reference_path))
        set_message(app, "Reference set but not saved: the program folder is not writable.");
    else
        set_message(app, "Reference saved: from now on you are compared with this voice.");
}

static void toggle_pause(App *app)
{
    app->paused = !app->paused;
    if (app->audio)
        audio_set_paused(app->audio, app->paused);
    voice_model_reset(app->model); /* never join speech from before and after */
}

static void handle_dropped_files(App *app)
{
    if (!IsFileDropped())
        return;
    const FilePathList files = LoadDroppedFiles();
    if (files.count > 0)
        open_file(app, files.paths[0]);
    UnloadDroppedFiles(files);
}

static void process_audio(App *app)
{
    if (!app->audio || app->paused)
        return;
    enum { CAPACITY = 1024 };
    const double now = GetTime();
    float samples[CAPACITY];
    size_t count;
    while ((count = audio_read(app->audio, STREAM_ANALYSIS, now, samples, CAPACITY)) > 0)
        analyzer_feed(&app->analyzer, samples, count, &app->session);
    while ((count = audio_read(app->audio, STREAM_MODEL, now, samples, CAPACITY)) > 0)
        voice_model_feed(app->model, samples, count);

    if (audio_finished(app->audio) && !app->source_ended) {
        app->source_ended = true;
        set_message(app, audio_is_microphone(app->audio)
                             ? "The microphone has stopped: check it, then press R."
                             : "End of file. Press R to go back to the microphone.");
    }
}

/* Scores the last second or so, but only if it was mostly speech. */
static void update_model(App *app)
{
    static const float MIN_VOICE = 0.4f; /* consonants and short pauses are the rest */
    static const size_t WINDOW = (size_t)(VOICE_MODEL_WINDOW_S * DSP_SAMPLE_RATE / DSP_HOP_SIZE);

    voice_model_update(app->model);
    float score;
    if (voice_model_take_score(app->model, &score))
        session_add_score(&app->session, score);
    if (voice_model_wants_to_score(app->model) &&
        session_recent_voice(&app->session, WINDOW) >= MIN_VOICE)
        voice_model_start_score(app->model);
}

static void handle_action(App *app, UiAction action)
{
    switch (action) {
    case UI_TOGGLE_PAUSE:    toggle_pause(app); break;
    case UI_NEW_SESSION:     restart(app); break;
    case UI_EXPORT:          export_csv(app); break;
    case UI_SET_REFERENCE:   set_reference(app); break;
    case UI_MODEL_DOWNLOAD:  voice_model_download(app->model); break;
    case UI_MODEL_CANCEL:    voice_model_cancel(app->model); break;
    case UI_MODEL_INSTALL:   voice_model_install(app->model); break;
    case UI_MODEL_UNINSTALL: voice_model_uninstall(app->model); break;
    case UI_MODEL_DELETE:    voice_model_delete(app->model); break;
    case UI_NONE:            break;
    }
}

int main(int argc, char **argv)
{
    static App app; /* static: too large for the stack, and it starts zeroed */
    session_init(&app.session);
    analyzer_reset(&app.analyzer);
    drift_init(&app.drift);
    app.target = (TargetRange){PROFILE_MIN_TARGET_HZ, PROFILE_MAX_TARGET_HZ};

    app.layout = LAYOUT_DEFAULT;
    load_saved_data(&app);
    ui_init(&app.layout);
    app.model = voice_model_open(GetApplicationDirectory());
    if (!app.model) {
        ui_shutdown();
        return 1;
    }
    if (argc > 1)
        open_file(&app, argv[1]);
    else
        open_microphone(&app);

    while (!WindowShouldClose()) {
        handle_dropped_files(&app);
        process_audio(&app);
        update_model(&app);
        const DriftLimits limits = drift_limits(app.target.low, &app.reference);
        drift_update(&app.drift, &app.session, &limits);

        const UiView view = {
            .session = &app.session,
            .drift = &app.drift,
            .reference = &app.reference,
            .history = &app.history,
            .model = app.model,
            .target = &app.target,
            .layout = &app.layout,
            .source_name = app.audio ? audio_name(app.audio) : "No audio source",
            .message = app.message,
            .paused = app.paused,
        };
        handle_action(&app, ui_frame(&view));
    }

    save_to_history(&app);
    layout_save(&app.layout, app.layout_path);
    audio_close(app.audio);
    voice_model_close(app.model);
    drift_free(&app.drift);
    session_free(&app.session);
    ui_shutdown();
    return 0;
}
