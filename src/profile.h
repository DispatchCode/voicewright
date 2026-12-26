/* SPDX-License-Identifier: GPL-2.0-only */
/* Places pitch and resonance between the averages of male and female voices. They
 * are never merged into a score: a high pitch would hide a large resonance, while
 * listeners would not be fooled.
 *
 * Weight is left out on purpose. It is repeatable for one person, but on real voices
 * it pointed to the wrong side 19% of the time. */
#ifndef PROFILE_H
#define PROFILE_H

#include "session.h"

#include <stdbool.h>

/* Reference averages for adult voices. */
extern const float PROFILE_MALE_F0_HZ, PROFILE_FEMALE_F0_HZ;
extern const float PROFILE_MALE_TRACT_CM, PROFILE_FEMALE_TRACT_CM;
extern const float PROFILE_MALE_SCORE, PROFILE_FEMALE_SCORE;

/* Target range suggested at startup. */
#define PROFILE_MIN_TARGET_HZ 180.0f
#define PROFILE_MAX_TARGET_HZ 220.0f

typedef enum { ZONE_MASCULINE, ZONE_AMBIGUOUS, ZONE_FEMININE } Zone;

/* Bounds of the ambiguous zone, on the scale below. */
#define PROFILE_AMBIGUOUS_FROM 0.35f
#define PROFILE_AMBIGUOUS_TO 0.65f

typedef struct {
    float value;    /* Hz, cm, or the score of the voice model */
    float position; /* 0 = male average, 1 = female average; it can go past both */
    Zone zone;
} Cue;

typedef struct {
    bool ready; /* false until enough voice has been collected */
    Cue pitch, resonance;
    bool model_ready; /* the same, for the optional voice model */
    Cue model;
} Profile;

Profile profile_compute(const Session *session);

/* The same for single values. */
Cue profile_pitch(float f0_hz);
Cue profile_resonance(float tract_cm);
Cue profile_model(float score);

const char *zone_name(Zone zone);

#endif
