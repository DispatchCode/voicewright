/* SPDX-License-Identifier: GPL-2.0-only */
/* Turns a stream of samples into measurements, one every DSP_HOP_SIZE samples. */
#ifndef ANALYZER_H
#define ANALYZER_H

#include "dsp.h"
#include "session.h"

#include <stddef.h>

/* Length of the median filters that remove isolated errors. */
#define ANALYZER_SMOOTHING 5

typedef struct {
    float values[ANALYZER_SMOOTHING];
    int count, next;
} MedianFilter;

typedef struct {
    float frame[DSP_FRAME_SIZE]; /* sliding window, oldest sample first */
    size_t filled;
    float peak_db;       /* recent loudness of the voice */
    float background_db; /* level of the pauses */
    float previous_f0;   /* before smoothing; 0 if the last frame was unvoiced */
    MedianFilter f0;
    MedianFilter formants[DSP_FORMANT_COUNT];
} Analyzer;

void analyzer_reset(Analyzer *analyzer);

/* Accepts blocks of any length and appends the measurements to the session. */
void analyzer_feed(Analyzer *analyzer, const float *samples, size_t count, Session *session);

#endif
