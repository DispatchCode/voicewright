/* SPDX-License-Identifier: GPL-2.0-only */
#include "voice_model.h"
#include "platform.h"
#include "sha256.h"
#include "voicenet.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Files --------------------------------------------------------------- */

typedef struct {
    const char *name, *sha256;
    long long size;
} ModelFile;

enum { FILE_NETWORK, FILE_CLASSIFIER, FILE_COUNT, FOLDER_SIZE = 1100, PATH_SIZE = 1200 };

/* Published by INA with inaSpeechSegmenter (MIT). */
#define DOWNLOAD_URL \
    "https://github.com/ina-foss/inaSpeechSegmenter/releases/download/interspeech23/"
static const ModelFile FILES[FILE_COUNT] = {
    {"final.onnx", "f550bf3d7766478a0684b8f564184db81c3346a7c99a61051f033b42b8f08373", 60669003},
    {"interspeech2023_all.hdf5", "d0fca1b2395949377dbd8ed0def4bd8ab5c73613245e5797509445d77070cded",
     1642344},
};

/* Whether the model is installed is told by the name of its folder alone: there is no
 * setting that could disagree with it. */
static const char INSTALLED_FOLDER[] = "voice-model";
static const char DOWNLOADED_FOLDER[] = "voice-model-not-installed";

static const size_t SCORE_INTERVAL = FBANK_SAMPLE_RATE; /* samples */

struct VoiceModel {
    char installed[FOLDER_SIZE], downloaded[FOLDER_SIZE];
    ModelState state;
    char error[160];
    double progress;

    Process *download;
    Task *task; /* while it runs, the results below are its own */
    bool files_are_good;
    VoiceNet *net;
    float task_samples[FBANK_SAMPLES];
    float task_score;

    bool discard_score; /* the one being computed */
    bool has_score;
    float score;

    float samples[FBANK_SAMPLES]; /* sliding window, oldest first */
    size_t filled, since_last_score;
};

static void make_path(char path[PATH_SIZE], const char *folder, const char *name)
{
    snprintf(path, PATH_SIZE, "%s/%s", folder, name);
}

static long long file_size_in(const char *folder, int file)
{
    char path[PATH_SIZE];
    make_path(path, folder, FILES[file].name);
    return platform_file_size(path);
}

static bool is_complete(const char *folder)
{
    for (int i = 0; i < FILE_COUNT; i++)
        if (file_size_in(folder, i) != FILES[i].size)
            return false;
    return true;
}

static bool is_intact(const char *folder)
{
    for (int i = 0; i < FILE_COUNT; i++) {
        char path[PATH_SIZE];
        make_path(path, folder, FILES[i].name);
        if (!sha256_file_matches(path, FILES[i].sha256))
            return false;
    }
    return true;
}

/* Touches nothing but the files of the model. */
static bool remove_files(const char *folder)
{
    for (int i = 0; i < FILE_COUNT; i++) {
        char path[PATH_SIZE];
        make_path(path, folder, FILES[i].name);
        remove(path);
    }
    return platform_remove_folder(folder);
}

/* ---- States -------------------------------------------------------------- */

static void set_error(VoiceModel *model, const char *error)
{
    snprintf(model->error, sizeof model->error, "%s", error);
}

static void check_download(void *context)
{
    VoiceModel *model = context;
    model->files_are_good = is_intact(model->downloaded);
}

static void load_net(void *context)
{
    VoiceModel *model = context;
    char network[PATH_SIZE], classifier[PATH_SIZE];
    make_path(network, model->installed, FILES[FILE_NETWORK].name);
    make_path(classifier, model->installed, FILES[FILE_CLASSIFIER].name);
    model->files_are_good = is_intact(model->installed);
    model->net = model->files_are_good ? voicenet_load(network, classifier) : NULL;
}

static void start_loading(VoiceModel *model)
{
    model->state = MODEL_LOADING;
    model->task = task_start(load_net, model);
}

VoiceModel *voice_model_open(const char *folder)
{
    VoiceModel *model = calloc(1, sizeof *model);
    if (!model)
        return NULL;
    /* The folder of the program ends with a separator. */
    snprintf(model->installed, sizeof model->installed, "%s%s", folder, INSTALLED_FOLDER);
    snprintf(model->downloaded, sizeof model->downloaded, "%s%s", folder, DOWNLOADED_FOLDER);

    if (is_complete(model->installed))
        start_loading(model);
    else
        model->state = is_complete(model->downloaded) ? MODEL_DOWNLOADED : MODEL_ABSENT;
    return model;
}

void voice_model_close(VoiceModel *model)
{
    if (!model)
        return;
    voice_model_cancel(model);
    task_finish(model->task);
    voicenet_free(model->net);
    free(model);
}

void voice_model_download(VoiceModel *model)
{
    if (model->state != MODEL_ABSENT)
        return;
    set_error(model, "");
    if (!platform_make_folder(model->downloaded)) {
        set_error(model, "The program folder is not writable.");
        return;
    }

    char paths[FILE_COUNT][PATH_SIZE];
    make_path(paths[0], model->downloaded, FILES[0].name);
    make_path(paths[1], model->downloaded, FILES[1].name);
    const char *const arguments[] = {
        "--silent",
        "--fail",
        "--fail-early",
        "--location",
        "--proto",
        "=https",
        "--retry",
        "2",
        "--speed-limit",
        "1000",
        "--speed-time",
        "30", /* give up on a dead line */
        "--connect-timeout",
        "20",
        "--output",
        paths[0],
        DOWNLOAD_URL "final.onnx",
        "--output",
        paths[1],
        DOWNLOAD_URL "interspeech2023_all.hdf5",
        NULL,
    };
    model->download = process_start_curl(arguments);
    if (!model->download) {
        remove_files(model->downloaded);
        set_error(model, "curl is not available: install it, or see the README.");
        return;
    }
    model->progress = 0.0;
    model->state = MODEL_DOWNLOADING;
}

static void abandon_download(VoiceModel *model)
{
    process_free(model->download);
    model->download = NULL;
    remove_files(model->downloaded);
    model->state = MODEL_ABSENT;
}

void voice_model_cancel(VoiceModel *model)
{
    if (model->state == MODEL_DOWNLOADING)
        abandon_download(model);
}

/* Moves the folder; false, with an error, if the system refuses. */
static bool move_folder(VoiceModel *model, const char *from, const char *to)
{
    const bool moved = rename(from, to) == 0;
    set_error(model, moved ? "" : "Cannot rename the folder of the model.");
    return moved;
}

void voice_model_install(VoiceModel *model)
{
    if (model->state == MODEL_DOWNLOADED && move_folder(model, model->downloaded, model->installed))
        start_loading(model);
}

static void unload(VoiceModel *model)
{
    voice_model_reset(model);
    task_finish(model->task);
    model->task = NULL;
    voicenet_free(model->net);
    model->net = NULL;
}

void voice_model_uninstall(VoiceModel *model)
{
    if (model->state != MODEL_INSTALLED || !move_folder(model, model->installed, model->downloaded))
        return;
    unload(model);
    model->state = MODEL_DOWNLOADED;
}

void voice_model_delete(VoiceModel *model)
{
    if (model->state != MODEL_DOWNLOADED)
        return;
    remove_files(model->downloaded);
    const bool deleted = !is_complete(model->downloaded);
    set_error(model, deleted ? "" : "Cannot delete the files.");
    if (deleted)
        model->state = MODEL_ABSENT;
}

/* ---- Background work ----------------------------------------------------- */

static void update_download(VoiceModel *model)
{
    long long received = 0, total = 0;
    for (int i = 0; i < FILE_COUNT; i++) {
        const long long size = file_size_in(model->downloaded, i);
        received += size > 0 ? size : 0;
        total += FILES[i].size;
    }
    model->progress = (double)received / (double)total;

    switch (process_state(model->download)) {
    case PROCESS_RUNNING: break;
    case PROCESS_FAILED:
        abandon_download(model);
        set_error(model, "Download failed: check the connection and try again.");
        break;
    case PROCESS_SUCCEEDED:
        process_free(model->download);
        model->download = NULL;
        model->state = MODEL_CHECKING;
        model->task = task_start(check_download, model);
        break;
    }
}

static void finish_check(VoiceModel *model)
{
    model->state = model->files_are_good ? MODEL_DOWNLOADED : MODEL_ABSENT;
    if (!model->files_are_good) {
        remove_files(model->downloaded);
        set_error(model, "The files received are not the expected ones and were deleted.");
    }
}

static void finish_loading(VoiceModel *model)
{
    if (model->net) {
        model->state = MODEL_INSTALLED;
        return;
    }
    /* Back to a state where the files can be deleted. */
    if (move_folder(model, model->installed, model->downloaded))
        set_error(model, model->files_are_good
                             ? "Not enough memory to load the model."
                             : "The files are damaged: delete and download again.");
    model->state = MODEL_DOWNLOADED;
}

static void finish_score(VoiceModel *model)
{
    model->has_score = !model->discard_score;
    model->score = model->task_score;
    model->discard_score = false;
}

void voice_model_update(VoiceModel *model)
{
    if (model->state == MODEL_DOWNLOADING) {
        update_download(model);
        return;
    }
    if (model->task && !task_is_over(model->task))
        return;
    const bool ended = model->task != NULL;
    task_finish(model->task);
    model->task = NULL;

    if (model->state == MODEL_CHECKING)
        finish_check(model);
    else if (model->state == MODEL_LOADING)
        finish_loading(model);
    else if (ended)
        finish_score(model);
}

ModelState voice_model_state(const VoiceModel *model)
{
    return model->state;
}

double voice_model_progress(const VoiceModel *model)
{
    return model->progress;
}

double voice_model_size_mb(void)
{
    double size = 0.0;
    for (int i = 0; i < FILE_COUNT; i++)
        size += (double)FILES[i].size / 1e6;
    return size;
}

const char *voice_model_error(const VoiceModel *model)
{
    return model->error;
}

/* ---- Scores -------------------------------------------------------------- */

void voice_model_feed(VoiceModel *model, const float *samples, size_t count)
{
    if (model->state != MODEL_INSTALLED)
        return;
    model->since_last_score += count;
    if (count > FBANK_SAMPLES) {
        samples += count - FBANK_SAMPLES;
        count = FBANK_SAMPLES;
    }
    const size_t space = FBANK_SAMPLES - model->filled;
    const size_t excess = count > space ? count - space : 0;
    model->filled -= excess;
    memmove(model->samples, model->samples + excess, model->filled * sizeof *samples);
    memcpy(model->samples + model->filled, samples, count * sizeof *samples);
    model->filled += count;
}

void voice_model_reset(VoiceModel *model)
{
    model->filled = model->since_last_score = 0;
    model->has_score = false;
    model->discard_score = model->state == MODEL_INSTALLED && model->task != NULL;
}

bool voice_model_wants_to_score(const VoiceModel *model)
{
    return model->state == MODEL_INSTALLED && !model->task && model->filled == FBANK_SAMPLES &&
           model->since_last_score >= SCORE_INTERVAL;
}

static void compute_score(void *context)
{
    VoiceModel *model = context;
    float features[FBANK_FRAMES][FBANK_BANDS];
    fbank_compute(model->task_samples, features);
    model->task_score = voicenet_score(model->net, features);
}

void voice_model_start_score(VoiceModel *model)
{
    if (!voice_model_wants_to_score(model))
        return;
    model->since_last_score = 0;
    memcpy(model->task_samples, model->samples, sizeof model->samples);
    model->task = task_start(compute_score, model);
}

bool voice_model_take_score(VoiceModel *model, float *score)
{
    if (!model->has_score)
        return false;
    *score = model->score;
    model->has_score = false;
    return true;
}
