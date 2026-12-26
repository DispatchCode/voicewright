/* SPDX-License-Identifier: GPL-2.0-only */
/* Analyzes an audio file: measurements as CSV on standard output, summary on
 * standard error. */
#include "analyzer.h"
#include "audio.h"
#include "drift.h"
#include "profile.h"
#include "session.h"

#include <stdio.h>

static void print_summary(const Session *session)
{
    const Profile profile = profile_compute(session);
    if (profile.ready)
        fprintf(stderr, "Pitch %.0f Hz (%s), resonance %.2f cm (%s), weight %.1f dB\n",
                profile.pitch.value, zone_name(profile.pitch.zone), profile.resonance.value,
                zone_name(profile.resonance.zone), histogram_median(&session->weight_db));
    else
        fputs("Not enough voice for a profile.\n", stderr);

    Drift drift;
    const Reference none = {0};
    const DriftLimits limits = drift_limits(PROFILE_MIN_TARGET_HZ, &none);
    drift_init(&drift);
    drift_update(&drift, session, &limits);
    fprintf(stderr, "Drifts: %u in pitch (below %.0f Hz), %u in resonance (above %.1f cm)\n",
            drift.count_by_kind[DRIFT_PITCH], limits.min_f0, drift.count_by_kind[DRIFT_RESONANCE],
            limits.max_tract_cm);
    drift_free(&drift);
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s file.wav|mp3|flac > measurements.csv\n", argv[0]);
        return 2;
    }

    Audio *audio = audio_open_file(argv[1]);
    if (!audio) {
        fprintf(stderr, "Cannot read %s\n", argv[1]);
        return 1;
    }

    static Analyzer analyzer;
    static Session session;
    analyzer_reset(&analyzer);
    session_init(&session);

    /* A simulated clock, much faster than the real one. */
    float samples[DSP_SAMPLE_RATE / 10];
    for (double now_s = 0.0; !audio_finished(audio); now_s += 0.05) {
        const size_t count =
            audio_read(audio, STREAM_ANALYSIS, now_s, samples, DSP_SAMPLE_RATE / 10);
        analyzer_feed(&analyzer, samples, count, &session);
    }
    audio_close(audio);

    session_write_csv(&session, stdout);
    print_summary(&session);
    session_free(&session);
    return 0;
}
