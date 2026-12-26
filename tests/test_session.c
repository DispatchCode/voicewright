/* SPDX-License-Identifier: GPL-2.0-only */
/* Checks resonance, profile, personal reference and drifts. */
#include "analyzer.h"
#include "drift.h"
#include "history.h"
#include "layout.h"
#include "profile.h"
#include "reference.h"
#include "resonance.h"
#include "test_support.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

static Session session;
static Drift drift;

typedef enum { I, E, A, O, U, VOWEL_COUNT } Vowel;

/* ---- Resonance ----------------------------------------------------------- */

/* Neutral formants (male-female geometric mean) of the Italian vowels. */
static const double NEUTRAL[VOWEL_COUNT][DSP_FORMANT_COUNT] = {
    {314, 2453, 3327}, {414, 2285, 2948}, {806, 1514, 2613}, {476, 921, 2567}, {342, 813, 2497}};
static const double NEUTRAL_TRACT_CM = 15.98;

/* Shortening the vocal tract must scale the result accordingly, for every vowel. */
static void test_scaling(void)
{
    static const char *const names[VOWEL_COUNT] = {
        "tract -10%: i", "tract -10%: e", "tract -10%: a", "tract -10%: o", "tract -10%: u"};
    for (int v = 0; v < VOWEL_COUNT; v++) {
        float normal[DSP_FORMANT_COUNT], shorter[DSP_FORMANT_COUNT];
        for (int i = 0; i < DSP_FORMANT_COUNT; i++) {
            normal[i] = (float)NEUTRAL[v][i];
            shorter[i] = normal[i] / 0.9f;
        }
        check_near(names[v], resonance_tract(shorter) / resonance_tract(normal), 0.9, 0.005);
    }
    const float missing[DSP_FORMANT_COUNT] = {500, 1500, 0};
    const float nonsense[DSP_FORMANT_COUNT] = {200, 400, 5000};
    check_near("missing formant", resonance_tract(missing), 0, 0);
    check_near("absurd formants", resonance_tract(nonsense), 0, 0);
}

/* From synthetic audio to the final resonance. */
static double tract_of_text(const Vowel *text, int length, double tract, double f0)
{
    enum { COUNT = DSP_SAMPLE_RATE };
    static float signal[COUNT];
    static Analyzer analyzer;
    const double scale = NEUTRAL_TRACT_CM / tract;

    analyzer_reset(&analyzer);
    session_clear(&session);
    for (int n = 0; n < length; n++) {
        double formants[VOWEL_FORMANTS] = {0, 0, 0, 3800 * scale, 4700 * scale};
        for (int i = 0; i < DSP_FORMANT_COUNT; i++)
            formants[i] = NEUTRAL[text[n]][i] * scale;
        synthesize_vowel(signal, COUNT, f0, formants);
        analyzer_feed(&analyzer, signal, COUNT, &session);
    }
    return histogram_median(&session.tract_cm);
}

static void test_size_from_audio(void)
{
    static const Vowel text[] = {I, E, A, O, A};
    const double neutral = tract_of_text(text, 5, 16.0, 130);
    check_near("audio: smaller voice", tract_of_text(text, 5, 15.0, 130) / neutral, 15.0 / 16,
               0.02);
    check_near("audio: larger voice", tract_of_text(text, 5, 17.0, 130) / neutral, 17.0 / 16, 0.02);
    check_near("audio: pitch does not matter", tract_of_text(text, 5, 16.0, 200) / neutral, 1,
               0.04);
}

/* ---- Profile and reference ----------------------------------------------- */

static void add_measurements(int count, float f0, float tract_cm)
{
    const Measurement m = {.f0 = f0, .tract_cm = tract_cm, .has_weight = f0 > 0};
    for (int i = 0; i < count; i++)
        session_add(&session, &m);
}

static void add_pause(int count)
{
    add_measurements(count, 0, 0);
}

static void check_profile(const char *what, float f0, float tract_cm, Zone pitch, Zone resonance)
{
    session_clear(&session);
    add_measurements(SESSION_COMPARABLE_LENGTH - 1, f0, tract_cm);
    check_near("profile without enough data", profile_compute(&session).ready, 0, 0);
    add_measurements(1, f0, tract_cm);
    const Profile profile = profile_compute(&session);
    check_near(what, profile.pitch.zone, pitch, 0);
    check_near("  and resonance", profile.resonance.zone, resonance, 0);
}

/* A voice that changes must show at once in the recent values, while the session keeps its
 * own median, and a voice past the averages must not stop at them. */
static void test_recent_voice(void)
{
    session_clear(&session);
    check_near("recent voice: none yet", session_recent(&session).tract_cm, 0, 0);
    add_measurements(1200, 200, 16.0f);
    add_measurements(400, 230, 15.0f);
    add_pause(300); /* a pause changes nothing */
    const RecentVoice recent = session_recent(&session);
    check_near("recent voice: resonance", recent.tract_cm, 15.0, 0.05);
    check_near("recent voice: pitch", recent.f0, 230, 1);
    check_near("session: resonance", histogram_median(&session.tract_cm), 16.0, 0.05);
    check_near("position past the female average", profile_resonance(15.25f).position, 1.5, 0.01);
}

static void test_layout(void)
{
    static const char PATH[] = "test_layout.tmp";
    Layout layout = LAYOUT_DEFAULT, loaded = LAYOUT_DEFAULT;
    for (int i = 0; i < 3; i++)
        layout_zoom_by(&layout, 1);
    layout.panel_width = 333.0f;
    layout_save(&layout, PATH);
    check_near("layout: loaded", layout_load(&loaded, PATH), 1, 0);
    check_near("layout: zoom", loaded.zoom, 1.3, 0.001);
    check_near("layout: panel width", loaded.panel_width, 333, 0);
    layout_zoom_by(&layout, 100);
    check_near("layout: largest zoom", layout.zoom, 2.0, 0.001);

    FILE *file = fopen(PATH, "w");
    fputs("zoom nan\npanel_width 9\nprofile_height 1\npitch_share 7\n", file);
    fclose(file);
    check_near("layout: nonsense refused", layout_load(&loaded, PATH), 0, 0);
    remove(PATH);
}

static void test_profile(void)
{
    check_profile("profile: average man", 121, 17.2f, ZONE_MASCULINE, ZONE_MASCULINE);
    check_profile("profile: average woman", 197, 15.9f, ZONE_FEMININE, ZONE_FEMININE);
    check_profile("profile: only pitch raised", 260, 17.2f, ZONE_FEMININE, ZONE_MASCULINE);
    check_profile("profile: only resonance reduced", 121, 15.9f, ZONE_MASCULINE, ZONE_FEMININE);
}

static void write_text(const char *path, const char *text)
{
    FILE *file = fopen(path, "w");
    if (file) {
        fputs(text, file);
        fclose(file);
    }
}

static void test_reference(void)
{
    static const char path[] = "test_reference.tmp";
    static const char *const corrupted[] = {"", "some other file", "f0_hz 200",
                                            "f0_hz nan tract_cm 15", "f0_hz 200 tract_cm 999"};
    Reference saved = {0}, loaded = {0};

    session_clear(&session);
    add_measurements(100, 200, 15);
    check_near("reference: too little voice", reference_from_session(&saved, &session), 0, 0);
    add_measurements(800, 200, 15);
    check_near("reference: created", reference_from_session(&saved, &session), 1, 0);
    check_near("reference: saved", reference_save(&saved, path), 1, 0);
    check_near("reference: loaded", reference_load(&loaded, path), 1, 0);
    check_near("reference: tract", loaded.tract_cm, 15.0, 0.06);

    for (size_t i = 0; i < sizeof corrupted / sizeof *corrupted; i++) {
        write_text(path, corrupted[i]);
        check_near("reference: corrupted file", reference_load(&loaded, path), 0, 0);
    }
    check_near("reference: previous one kept", loaded.tract_cm, 15.0, 0.06);
    remove(path);
    check_near("reference: missing file", reference_load(&loaded, path), 0, 0);
}

/* ---- History ------------------------------------------------------------- */

static void test_history(void)
{
    static const char path[] = "test_history.tmp";
    static History history;
    HistoryEntry entry;
    remove(path);

    session_clear(&session);
    add_measurements(500, 200, 15);
    check_near("history: too little voice", history_summarize(&entry, &session, 0), 0, 0);
    add_measurements(1500, 200, 15);
    check_near("history: summary", history_summarize(&entry, &session, time(NULL)), 1, 0);
    check_near("history: seconds of voice", entry.voice_s, 20, 0.01);

    check_near("history: file created", history_open(&history, path), 1, 0);
    check_near("history: starts empty", history.count, 0, 0);
    for (int i = 0; i < HISTORY_SHOWN + 5; i++) {
        entry.f0 = 150.0f + (float)i;
        check_near("history: added", history_add(&history, path, &entry), 1, 0);
    }
    check_near("history: keeps the latest", history.entries[0].f0, 155, 0);
    history_open(&history, path);
    check_near("history: reloaded", history.count, HISTORY_SHOWN, 0);
    check_near("history: oldest shown", history.entries[0].f0, 155, 0);
    check_near("history: newest", history.entries[HISTORY_SHOWN - 1].f0, 214, 0);

    /* Damaged by hand, and without the final end of line. */
    write_text(path, "date,voice_s,f0_hz,tract_cm\n"
                     "2026-12-01 10:00,20,200.0,16.00,15.0\r\n"
                     "2026-12-02 10:00,20,nan,16.00,15.0\n"
                     "2026-12-03 10:00;20;200;16;15\n"
                     "yesterday,20,200,16,15\n\n"
                     "2026-12-04 10:00,20,210.0,16.00,15.0");
    history_open(&history, path);
    check_near("history: damaged lines skipped", history.count, 2, 0);
    history_add(&history, path, &entry);
    history_open(&history, path);
    check_near("history: nothing lost by adding", history.count, 3, 0);
    check_near("history: line before is intact", history.entries[1].f0, 210, 0);
    remove(path);
    check_near("history: unwritable folder", history_open(&history, "missing/history.csv"), 0, 0);
}

/* ---- Drifts -------------------------------------------------------------- */

static DriftLimits make_limits(float min_f0, float max_tract_cm)
{
    return (DriftLimits){.min_f0 = min_f0, .max_tract_cm = max_tract_cm};
}

static void test_drift_position(void)
{
    const DriftLimits limits = make_limits(180, 15.7f);
    PhrasePart part = PART_START;

    session_clear(&session);
    drift_reset(&drift);
    for (int phrase = 0; phrase < 3; phrase++) { /* pitch falls at the end of the phrase */
        add_measurements(100, 210, 15);
        add_measurements(40, 160, 15);
        add_pause(50);
    }
    add_measurements(100, 210, 15); /* too short to count: 0.1 seconds */
    add_measurements(10, 160, 15);
    add_pause(50);

    drift_update(&drift, &session, &limits);
    check_near("pitch drifts", drift.count_by_kind[DRIFT_PITCH], 3, 0);
    drift_weakest_part(&drift, &part);
    check_near("pitch: phrase end", part, PART_END, 0);
    check_near("first drift: start", (double)drift.events[0].first, 100, 0);
    check_near("first drift: end", (double)drift.events[0].last, 139, 0);

    const DriftLimits lower = make_limits(150, 15.7f);
    drift_update(&drift, &session, &lower);
    check_near("lower limit: recomputed", drift.count_by_kind[DRIFT_PITCH], 0, 0);
}

/* A single word still counts, without a position in the phrase. */
static void test_drift_short_phrase(void)
{
    const DriftLimits limits = make_limits(180, 15.7f);
    PhrasePart part;
    session_clear(&session);
    drift_reset(&drift);
    add_measurements(30, 160, 15);
    add_pause(50);
    drift_update(&drift, &session, &limits);
    check_near("short phrase: drift", drift.count_by_kind[DRIFT_PITCH], 1, 0);
    check_near("short phrase: no position", drift_weakest_part(&drift, &part), 0, 0);
}

static void test_drift_resonance(void)
{
    const DriftLimits limits = make_limits(180, 15.7f);
    session_clear(&session);
    drift_reset(&drift);
    add_measurements(500, 210, 15);
    add_measurements(100, 210, 17); /* a single second is not enough to tell */
    add_measurements(400, 210, 15);
    drift_update(&drift, &session, &limits);
    check_near("resonance: brief swing", drift.count_by_kind[DRIFT_RESONANCE], 0, 0);
    add_measurements(500, 210, 16.5f);
    drift_update(&drift, &session, &limits);
    check_near("resonance: lasting drift", drift.count_by_kind[DRIFT_RESONANCE], 1, 0);
    check_near("resonance: block start", (double)drift.events[0].first, 1000, 0);
}

/* The result must not depend on how many measurements arrive at a time. */
static void test_drift_incremental(void)
{
    const DriftLimits limits = make_limits(180, 15.7f);
    static Drift incremental;
    static Session partial;
    srand(7);
    session_clear(&session);
    for (int i = 0; i < 400; i++) {
        add_measurements(rand() % 60, 150.0f + (float)(rand() % 80),
                         14.0f + (float)(rand() % 40) / 10);
        add_pause(rand() % 45);
    }
    drift_reset(&drift);
    drift_update(&drift, &session, &limits);

    session_init(&partial);
    drift_init(&incremental);
    for (size_t i = 0; i < session.count; i++) {
        session_add(&partial, &session.items[i]);
        drift_update(&incremental, &partial, &limits);
    }
    bool same = incremental.event_count == drift.event_count &&
                memcmp(incremental.parts, drift.parts, sizeof drift.parts) == 0;
    for (size_t i = 0; i < drift.event_count && same; i++) {
        const DriftEvent *a = &incremental.events[i], *b = &drift.events[i];
        same = a->first == b->first && a->last == b->last && a->kind == b->kind;
    }
    check_near("drifts: incremental = all at once", same && drift.event_count > 20, 1, 0);
    drift_free(&incremental);
    session_free(&partial);
}

static void test_drift_trend(void)
{
    const DriftLimits limits = make_limits(180, 15.7f);
    float first = 0, last = 0;
    session_clear(&session);
    drift_reset(&drift);
    add_measurements(6000, 210, 15);
    drift_update(&drift, &session, &limits);
    check_near("trend: more voice needed", drift_trend(&drift, &first, &last), 0, 0);
    for (int i = 0; i < 100; i++) {
        add_measurements(30, 210, 15);
        add_measurements(30, 160, 15);
    }
    drift_update(&drift, &session, &limits);
    check_near("trend: available", drift_trend(&drift, &first, &last), 1, 0);
    check_near("trend: first minute", first, 0.0, 0);
    check_near("trend: last minute", last, 0.5, 0.001);
}

/* ---- Robustness ---------------------------------------------------------- */

/* Extreme signals: no value may be NaN or outside physical limits. */
/* Speech with pauses over a steady 100 Hz hum: the pauses must stay silent. */
static void test_hum(void)
{
    enum { COUNT = 12 * DSP_SAMPLE_RATE };
    static float signal[COUNT];
    static Analyzer analyzer;
    static const double formants[VOWEL_FORMANTS] = {600, 1700, 2800, 3900, 4800};
    synthesize_vowel(signal, COUNT, 210, formants);
    for (int i = 0; i < COUNT; i++) {
        const double t = (double)i / DSP_SAMPLE_RATE;
        const bool speaking = t > 1.0 && fmod(t, 1.5) < 1.0;
        signal[i] = (speaking ? 20.0f * signal[i] : 0.0f) + (float)(0.004 * sin(2 * PI * 100 * t));
    }
    analyzer_reset(&analyzer);
    session_clear(&session);
    analyzer_feed(&analyzer, signal, COUNT, &session);
    check_near("hum: share taken for a voice", histogram_fraction_between(&session.f0, 90, 110), 0,
               0.02);
    check_near("hum: median F0", histogram_median(&session.f0), 210, 1.5);
}

/* A sentence said softly over room noise, and one that turns breathy halfway. */
static void test_weak_voice(void)
{
    enum { COUNT = 6 * DSP_SAMPLE_RATE };
    static float signal[COUNT];
    static Analyzer analyzer;
    static const double formants[VOWEL_FORMANTS] = {600, 1700, 2800, 3900, 4800};
    synthesize_vowel(signal, COUNT, 210, formants);
    srand(3);
    double energy = 0.0;
    for (int i = 0; i < COUNT; i++)
        energy += signal[i] * signal[i];
    const double rms = sqrt(energy / COUNT);
    for (int i = 0; i < COUNT; i++) {
        const double t = (double)i / DSP_SAMPLE_RATE;
        const double noise = 2.0 * rand() / RAND_MAX - 1.0;
        const double voice = t < 1.0 || (t > 3.0 && t < 4.0) ? 0.0 : signal[i] / rms;
        const double breath = t > 5.0 ? 0.8 : 0.4;
        signal[i] = (float)(0.02 * (voice + breath * 1.7 * noise));
    }
    analyzer_reset(&analyzer);
    session_clear(&session);
    analyzer_feed(&analyzer, signal, COUNT, &session);
    check_near("weak voice: seconds found", session_time_at(session.f0.total), 4.0, 0.2);
    check_near("weak voice: median F0", histogram_median(&session.f0), 210, 3);
}

static void test_extreme_signals(void)
{
    enum { COUNT = 5 * DSP_SAMPLE_RATE, KINDS = 5 };
    static float signal[COUNT];
    static Analyzer analyzer;
    srand(1);
    int invalid = 0;
    for (int kind = 0; kind < KINDS; kind++) {
        for (int i = 0; i < COUNT; i++) {
            const float noise = 2.0f * (float)rand() / (float)RAND_MAX - 1.0f;
            const float sine = (float)sin(2 * PI * 200.0 * i / DSP_SAMPLE_RATE);
            const float samples[KINDS] = {noise, 0.7f, sine > 0 ? 1.0f : -1.0f,
                                          i % 5000 == 0 ? 1.0f : 0.0f, 1e-20f * noise};
            signal[i] = samples[kind];
        }
        analyzer_reset(&analyzer);
        session_clear(&session);
        analyzer_feed(&analyzer, signal, COUNT, &session);
        for (size_t i = 0; i < session.count; i++) {
            const Measurement *m = &session.items[i];
            bool ok = isfinite(m->level_db) && isfinite(m->weight_db) &&
                      (m->f0 == 0.0f || (m->f0 > 60 && m->f0 < 560)) &&
                      (m->tract_cm == 0.0f || (m->tract_cm > 12 && m->tract_cm < 20));
            for (int k = 0; k < DSP_FORMANT_COUNT; k++)
                ok = ok && m->formants[k] >= 0.0f && m->formants[k] < 5500.0f;
            invalid += !ok;
        }
    }
    check_near("extreme signals: invalid values", invalid, 0, 0);
}

int main(void)
{
    session_init(&session);
    drift_init(&drift);
    test_scaling();
    test_size_from_audio();
    test_profile();
    test_recent_voice();
    test_layout();
    test_reference();
    test_history();
    test_drift_position();
    test_drift_short_phrase();
    test_drift_resonance();
    test_drift_incremental();
    test_drift_trend();
    test_hum();
    test_weak_voice();
    test_extreme_signals();
    drift_free(&drift);
    session_free(&session);
    return check_report();
}
