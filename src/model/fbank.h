/* SPDX-License-Identifier: GPL-2.0-only */
/* Input of the neural network: a mel spectrogram, computed as it was in training. */
#ifndef FBANK_H
#define FBANK_H

#define FBANK_SAMPLE_RATE 16000
#define FBANK_BANDS 64

#define FBANK_FRAME_SIZE 400 /* 25 ms */
#define FBANK_HOP_SIZE 160   /* 10 ms */

/* The result covers the last 1.44 seconds; the average level is taken over 3. */
#define FBANK_FRAMES 144
#define FBANK_CONTEXT_FRAMES 300
#define FBANK_SAMPLES ((FBANK_CONTEXT_FRAMES - 1) * FBANK_HOP_SIZE + FBANK_FRAME_SIZE)

void fbank_compute(const float samples[FBANK_SAMPLES], float out[FBANK_FRAMES][FBANK_BANDS]);

#endif
