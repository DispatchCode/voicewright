/* SPDX-License-Identifier: GPL-2.0-only */
/* Finds drifts: stretches where the voice leaves the intended range.
 *
 * Pitch can be measured in an instant, so drifts are also located within the
 * phrase. Resonance swings with every phoneme, so it is judged in blocks of 5
 * seconds of voice. On real sentences that gives 0.5% false alarms; blocks of 0.2
 * seconds gave 25%. */
#ifndef DRIFT_H
#define DRIFT_H

#include "reference.h"
#include "session.h"

#include <stdbool.h>
#include <stddef.h>

typedef enum { DRIFT_PITCH, DRIFT_RESONANCE, DRIFT_KIND_COUNT } DriftKind;
typedef enum { PART_START, PART_MIDDLE, PART_END, PART_COUNT } PhrasePart;

typedef struct {
    float min_f0; /* Hz */
    float max_tract_cm;
} DriftLimits;

typedef struct {
    size_t first, last; /* inclusive indices into the session measurements */
    DriftKind kind;
} DriftEvent;

typedef struct {
    unsigned total, low;
} DriftShare;

typedef struct {
    DriftLimits limits;
    DriftEvent *events;
    size_t event_count, event_capacity;
    unsigned count_by_kind[DRIFT_KIND_COUNT];

    /* Measurements below the minimum pitch, by phrase part and by minute of voice. */
    DriftShare parts[PART_COUNT];
    DriftShare first_minute, last_minute, current_minute;
    unsigned minutes; /* complete ones */

    size_t next; /* first measurement not examined yet */

    /* Current phrase. */
    size_t phrase_first, phrase_last;
    unsigned phrase_voiced;

    /* Current resonance block. */
    size_t block_first;
    Histogram block;
} Drift;

void drift_init(Drift *drift);
void drift_free(Drift *drift);
void drift_reset(Drift *drift);

/* Limits for a given minimum pitch. Resonance is compared with the personal
 * reference or, without one, with the midpoint between the male and female
 * averages. */
DriftLimits drift_limits(float min_f0, const Reference *reference);

/* Examines the new measurements, or all of them if the limits have changed. Pitch
 * is evaluated when a phrase ends, that is, after a short pause. */
void drift_update(Drift *drift, const Session *session, const DriftLimits *limits);

/* Phrase part where pitch drifts the most; false if it never does. */
bool drift_weakest_part(const Drift *drift, PhrasePart *part);

/* Share below the minimum pitch in the first and last full minute of voice. False
 * until there are at least two. */
bool drift_trend(const Drift *drift, float *first, float *last);

#endif
