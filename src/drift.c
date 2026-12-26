/* SPDX-License-Identifier: GPL-2.0-only */

#include "drift.h"

#include "profile.h"

#include <stdlib.h>
#include <string.h>

/* Durations in 10 ms measurements. */
enum {
    PAUSE_LENGTH = 30,         /* silence that separates two phrases */
    MAX_PHRASE_LENGTH = 1500,  /* longer phrases are evaluated anyway */
    MIN_DIVISIBLE_PHRASE = 60, /* shorter ones have no start, middle and end */
    MIN_EVENT_LENGTH = 20,
    BLOCK_LENGTH = 500, /* 5 seconds */
    MINUTE_LENGTH = 60 * DSP_SAMPLE_RATE / DSP_HOP_SIZE
};

void drift_init(Drift *drift)
{
    memset(drift, 0, sizeof *drift);
    histogram_reset(&drift->block, 0.0f, TRACT_BIN_CM);
}

void drift_free(Drift *drift)
{
    free(drift->events);
    drift_init(drift);
}

void drift_reset(Drift *drift)
{
    DriftEvent *const events = drift->events;
    const size_t capacity = drift->event_capacity;
    drift_init(drift);
    drift->events = events;
    drift->event_capacity = capacity;
}

DriftLimits drift_limits(float min_f0, const Reference *reference)
{
    return (DriftLimits){
        .min_f0 = min_f0,
        .max_tract_cm = reference->tract_cm > 0.0f
                            ? reference->tract_cm + REFERENCE_TRACT_MARGIN_CM
                            : (PROFILE_MALE_TRACT_CM + PROFILE_FEMALE_TRACT_CM) / 2.0f,
    };
}

/* ---- Events -------------------------------------------------------------- */

static void add_event(Drift *drift, DriftKind kind, size_t first, size_t last)
{
    if (drift->event_count == drift->event_capacity) {
        const size_t capacity = drift->event_capacity ? drift->event_capacity * 2 : 64;
        DriftEvent *events = realloc(drift->events, capacity * sizeof *events);
        if (!events)
            return;
        drift->events = events;
        drift->event_capacity = capacity;
    }
    drift->events[drift->event_count++] = (DriftEvent){first, last, kind};
    drift->count_by_kind[kind]++;
}

/* ---- Pitch: one phrase at a time ----------------------------------------- */

static bool is_low_pitch(const Drift *drift, const Measurement *m)
{
    return m->f0 < drift->limits.min_f0;
}

static void count_share(DriftShare *share, bool low)
{
    share->total++;
    share->low += low;
}

static void close_run(Drift *drift, unsigned length, size_t first, size_t last)
{
    if (length >= MIN_EVENT_LENGTH)
        add_event(drift, DRIFT_PITCH, first, last);
}

static void close_phrase(Drift *drift, const Session *session)
{
    const unsigned voiced = drift->phrase_voiced;
    drift->phrase_voiced = 0;

    unsigned position = 0, run = 0;
    size_t run_first = 0, run_last = 0;
    for (size_t i = drift->phrase_first; i <= drift->phrase_last; i++) {
        const Measurement *m = &session->items[i];
        if (m->f0 <= 0.0f) /* unvoiced consonants do not end a drift */
            continue;
        const bool low = is_low_pitch(drift, m);
        if (voiced >= MIN_DIVISIBLE_PHRASE)
            count_share(&drift->parts[position++ * PART_COUNT / voiced], low);

        if (low) {
            if (run++ == 0)
                run_first = i;
            run_last = i;
        } else {
            close_run(drift, run, run_first, run_last);
            run = 0;
        }
    }
    close_run(drift, run, run_first, run_last);
}

/* ---- Resonance: in blocks ------------------------------------------------ */

static void add_to_block(Drift *drift, float tract_cm, size_t index)
{
    if (drift->block.total == 0)
        drift->block_first = index;
    histogram_add(&drift->block, tract_cm);
    if (drift->block.total < BLOCK_LENGTH)
        return;

    if (histogram_median(&drift->block) > drift->limits.max_tract_cm)
        add_event(drift, DRIFT_RESONANCE, drift->block_first, index);
    histogram_reset(&drift->block, 0.0f, TRACT_BIN_CM);
}

/* ---- Session scan -------------------------------------------------------- */

static void add_to_minute(Drift *drift, const Measurement *m)
{
    count_share(&drift->current_minute, is_low_pitch(drift, m));
    if (drift->current_minute.total < MINUTE_LENGTH)
        return;

    drift->last_minute = drift->current_minute;
    if (drift->minutes++ == 0)
        drift->first_minute = drift->current_minute;
    drift->current_minute = (DriftShare){0};
}

static void scan_next(Drift *drift, const Session *session)
{
    const size_t index = drift->next++;
    const Measurement *m = &session->items[index];

    if (m->f0 > 0.0f) {
        if (drift->phrase_voiced++ == 0)
            drift->phrase_first = index;
        drift->phrase_last = index;
        add_to_minute(drift, m);
        if (m->tract_cm > 0.0f)
            add_to_block(drift, m->tract_cm, index);
    }
    if (drift->phrase_voiced > 0 && (index - drift->phrase_last >= PAUSE_LENGTH ||
                                     index - drift->phrase_first >= MAX_PHRASE_LENGTH))
        close_phrase(drift, session);
}

void drift_update(Drift *drift, const Session *session, const DriftLimits *limits)
{
    const bool same_limits = drift->limits.min_f0 == limits->min_f0 &&
                             drift->limits.max_tract_cm == limits->max_tract_cm;
    if (!same_limits || session->count < drift->next) {
        drift_reset(drift);
        drift->limits = *limits;
    }
    while (drift->next < session->count)
        scan_next(drift, session);
}

/* ---- Summaries ----------------------------------------------------------- */

static float share_of(DriftShare share)
{
    return share.total ? (float)share.low / (float)share.total : 0.0f;
}

bool drift_weakest_part(const Drift *drift, PhrasePart *part)
{
    float worst = 0.0f;
    for (int p = 0; p < PART_COUNT; p++) {
        const float share = share_of(drift->parts[p]);
        if (share > worst) {
            worst = share;
            *part = (PhrasePart)p;
        }
    }
    return worst > 0.0f;
}

bool drift_trend(const Drift *drift, float *first, float *last)
{
    *first = share_of(drift->first_minute);
    *last = share_of(drift->last_minute);
    return drift->minutes >= 2;
}
