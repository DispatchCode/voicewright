/* SPDX-License-Identifier: GPL-2.0-only */
/* Voice analysis algorithms: pure functions, no state and no allocations. */
#ifndef DSP_H
#define DSP_H

#include <stdbool.h>

/* The only sample rate used by the program. Its Nyquist frequency, 5500 Hz, is the
 * recommended formant ceiling for an adult female voice. */
#define DSP_SAMPLE_RATE 11000

#define DSP_FRAME_SIZE 550 /* 50 ms window */
#define DSP_HOP_SIZE 110   /* one result every 10 ms */

#define DSP_F0_MIN 70 /* Hz */
#define DSP_F0_MAX 500

#define DSP_FORMANT_COUNT 3

/* RMS level of the frame in dBFS, never below -100. */
float dsp_level_db(const float frame[DSP_FRAME_SIZE]);

/* Fundamental frequency in Hz (YIN algorithm), or 0 if the frame is unvoiced.
 * previous_f0 is the result for the previous frame, 0 if unvoiced or unknown. */
float dsp_pitch(const float frame[DSP_FRAME_SIZE], float previous_f0);

/* Estimates F1..F3 in Hz (LPC, Burg's method). Missing formants are set to 0. */
void dsp_formants(const float frame[DSP_FRAME_SIZE], float formants[DSP_FORMANT_COUNT]);

/* Vocal weight in dB: how much the first harmonic stands above the second, once the
 * effect of the first two formants, which must be known, is removed (H1*-H2*).
 * Thick vocal folds that close firmly give low values: a heavy voice.
 *
 * Only possible when F1 is well above the second harmonic: closer than that, small
 * errors in F1 become large errors here. */
bool dsp_weight_is_measurable(float f0, const float formants[DSP_FORMANT_COUNT]);
float dsp_weight(const float frame[DSP_FRAME_SIZE], float f0,
                 const float formants[DSP_FORMANT_COUNT]);

#endif
