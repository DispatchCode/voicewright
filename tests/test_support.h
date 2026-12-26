/* SPDX-License-Identifier: GPL-2.0-only */
/* Checks and voice synthesis shared by the tests. */
#ifndef TEST_SUPPORT_H
#define TEST_SUPPORT_H

#include "dsp.h"

#include <math.h>
#include <stdio.h>

#define PI 3.14159265358979323846

static int failures = 0;

static inline void check_near(const char *what, double actual, double expected, double tolerance)
{
    const int ok = fabs(actual - expected) <= tolerance; /* also false for NaN */
    printf("%s %-38s expected %8.2f, got %8.2f\n", ok ? "ok  " : "FAIL", what, expected, actual);
    failures += !ok;
}

static inline int check_report(void)
{
    printf("%s\n", failures ? "TESTS FAILED" : "All tests passed");
    return failures != 0;
}

/* Two-pole resonator: simulates one formant. */
static inline void resonate(float *signal, int count, double frequency, double bandwidth)
{
    const double r = exp(-PI * bandwidth / DSP_SAMPLE_RATE);
    const double a1 = 2.0 * r * cos(2.0 * PI * frequency / DSP_SAMPLE_RATE), a2 = -r * r;
    double y1 = 0.0, y2 = 0.0;
    for (int i = 0; i < count; i++) {
        const double y = signal[i] + a1 * y1 + a2 * y2;
        y2 = y1;
        y1 = y;
        signal[i] = (float)y;
    }
}

/* Synthetic vowel: glottal pulses, spectral roll-off and five formants, as many as
 * the LPC model expects below 5500 Hz. */
enum { VOWEL_FORMANTS = 5 };
static inline void synthesize_vowel(float *signal, int count, double f0,
                                    const double formants[VOWEL_FORMANTS])
{
    const double tilt = exp(-2.0 * PI * 50.0 / DSP_SAMPLE_RATE); /* -6 dB per octave */
    double phase = 0.0, source = 0.0;
    for (int i = 0; i < count; i++) {
        phase += f0 / DSP_SAMPLE_RATE;
        source = tilt * source + (phase >= 1.0 ? 0.01 : 0.0);
        phase -= floor(phase);
        signal[i] = (float)source;
    }
    for (int k = 0; k < VOWEL_FORMANTS; k++)
        resonate(signal, count, formants[k], 60.0 + 40.0 * k);
}

#endif
