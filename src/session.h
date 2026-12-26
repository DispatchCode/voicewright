/* SPDX-License-Identifier: GPL-2.0-only */
/* Measurements collected during the session, and their statistics. */
#ifndef SESSION_H
#define SESSION_H

#include "dsp.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

typedef struct {
    float f0; /* Hz; 0 means unvoiced, and then only level_db is meaningful */
    float formants[DSP_FORMANT_COUNT];
    float tract_cm; /* 0 if it could not be estimated */
    bool has_weight;
    float weight_db; /* only if has_weight */
    float level_db;
} Measurement;

/* Fixed-width histogram: O(1) insertion, and percentiles without sorting the whole
 * session on every frame. */
#define HISTOGRAM_BINS 600
#define TRACT_BIN_CM 0.05f

typedef struct {
    float origin, bin_width;
    unsigned total;
    unsigned bins[HISTOGRAM_BINS];
} Histogram;

/* Voice needed before a session can be compared with another: 8 seconds. */
#define SESSION_COMPARABLE_LENGTH 800

/* About as much speech as the last 4 seconds of voice. */
#define SESSION_RECENT_SCORES 4

typedef struct {
    Measurement *items; /* one measurement every DSP_HOP_SIZE samples */
    size_t count, capacity;
    Histogram f0;
    Histogram formants[DSP_FORMANT_COUNT];
    Histogram tract_cm;
    Histogram weight_db;
    Histogram model_score;                      /* only fed if the voice model is installed */
    float recent_scores[SESSION_RECENT_SCORES]; /* circular */
} Session;

/* Medians of the last few seconds of voice; 0 when there is too little. The weight can
 * be 0 or less, so it has a flag. */
typedef struct {
    float f0, tract_cm, weight_db;
    bool has_weight;
} RecentVoice;

void session_init(Session *session);
void session_free(Session *session);
void session_clear(Session *session);

/* Returns false when out of memory: the measurement is dropped. */
bool session_add(Session *session, const Measurement *measurement);

/* Pauses are skipped, so this does not change while nobody speaks. */
RecentVoice session_recent(const Session *session);

/* Adds a score of the voice model. */
void session_add_score(Session *session, float score);
float session_recent_score(const Session *session); /* average; 0 if there are too few */

/* Fraction (0..1) of the last count measurements in which there was a voice. */
float session_recent_voice(const Session *session, size_t count);

void histogram_reset(Histogram *histogram, float origin, float bin_width);
void histogram_add(Histogram *histogram, float value);

/* Percentile (0..1) of the collected values, or 0 if there are none. */
float histogram_percentile(const Histogram *histogram, float fraction);
float histogram_median(const Histogram *histogram);

/* Fraction (0..1) of the values between low and high. */
float histogram_fraction_between(const Histogram *histogram, float low, float high);

double session_time_at(size_t index);
void session_write_csv(const Session *session, FILE *out);

#endif
