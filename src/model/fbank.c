/* SPDX-License-Identifier: GPL-2.0-only */
#include "fbank.h"

#include <math.h>
#include <string.h>

#define PI 3.14159265358979323846

enum { FFT_SIZE = 512, FFT_BINS = FFT_SIZE / 2 + 1 };

static const double LOWEST_HZ = 20.0, HIGHEST_HZ = 7600.0;
static const double PREEMPHASIS = 0.97;
static const double DITHER = 8.0; /* on a 16-bit scale: hides differences in digital silence */

/* ---- Fourier transform --------------------------------------------------- */

/* In place, radix 2. */
static void fft(double re[FFT_SIZE], double im[FFT_SIZE])
{
    for (int i = 1, j = 0; i < FFT_SIZE; i++) {
        int bit = FFT_SIZE / 2;
        for (; j & bit; bit /= 2)
            j ^= bit;
        j ^= bit;
        if (i < j) {
            const double t = re[i];
            re[i] = re[j];
            re[j] = t;
        }
    }

    for (int half = 1; half < FFT_SIZE; half *= 2) {
        for (int k = 0; k < half; k++) {
            const double angle = -PI * k / half;
            const double c = cos(angle), s = sin(angle);
            for (int i = k; i < FFT_SIZE; i += 2 * half) {
                const int j = i + half;
                const double x = re[j] * c - im[j] * s, y = re[j] * s + im[j] * c;
                re[j] = re[i] - x;
                im[j] = im[i] - y;
                re[i] += x;
                im[i] += y;
            }
        }
    }
}

/* ---- Mel bands ----------------------------------------------------------- */

static double hz_to_mel(double hz)
{
    return 1127.0 * log(1.0 + hz / 700.0);
}

/* Triangular bands, evenly spaced on the mel scale. */
static void mel_bands(const double power[FFT_BINS], float out[FBANK_BANDS])
{
    const double lowest = hz_to_mel(LOWEST_HZ);
    const double spacing = (hz_to_mel(HIGHEST_HZ) - lowest) / (FBANK_BANDS + 1);

    double sums[FBANK_BANDS] = {0.0};
    for (int bin = 0; bin < FFT_BINS; bin++) {
        const double hz = (double)bin * FBANK_SAMPLE_RATE / FFT_SIZE;
        const double position = (hz_to_mel(hz) - lowest) / spacing;
        if (position <= 0.0 || position >= FBANK_BANDS + 1)
            continue;
        /* Between the centers of two bands, each gets a part. */
        const int above = (int)position;
        const double share = position - above;
        if (above < FBANK_BANDS)
            sums[above] += share * power[bin];
        if (above > 0)
            sums[above - 1] += (1.0 - share) * power[bin];
    }
    for (int band = 0; band < FBANK_BANDS; band++)
        out[band] = (float)log(fmax(sums[band], 1.0));
}

/* ---- Spectrogram --------------------------------------------------------- */

/* Uniform noise from -1 to 1. */
static double next_noise(unsigned *state)
{
    *state = *state * 1664525u + 1013904223u;
    return (double)(*state >> 8) / (1 << 23) - 1.0;
}

static void frame_bands(const float *samples, unsigned *noise, float out[FBANK_BANDS])
{
    double re[FFT_SIZE] = {0.0}, im[FFT_SIZE] = {0.0}, power[FFT_BINS];

    double mean = 0.0;
    for (int i = 0; i < FBANK_FRAME_SIZE; i++) {
        re[i] = samples[i] * 32768.0 + DITHER * next_noise(noise);
        mean += re[i] / FBANK_FRAME_SIZE;
    }

    double previous = re[0] - mean;
    for (int i = 0; i < FBANK_FRAME_SIZE; i++) {
        const double current = re[i] - mean;
        const double hann = 0.5 - 0.5 * cos(2.0 * PI * i / (FBANK_FRAME_SIZE - 1));
        re[i] = (current - PREEMPHASIS * previous) * pow(hann, 0.85);
        previous = current;
    }

    fft(re, im);
    for (int bin = 0; bin < FFT_BINS; bin++)
        power[bin] = re[bin] * re[bin] + im[bin] * im[bin];
    mel_bands(power, out);
}

void fbank_compute(const float samples[FBANK_SAMPLES], float out[FBANK_FRAMES][FBANK_BANDS])
{
    enum { SKIPPED = FBANK_CONTEXT_FRAMES - FBANK_FRAMES };
    double mean[FBANK_BANDS] = {0.0};
    unsigned noise = 1;

    for (int frame = 0; frame < FBANK_CONTEXT_FRAMES; frame++) {
        float bands[FBANK_BANDS];
        frame_bands(samples + frame * FBANK_HOP_SIZE, &noise, bands);
        for (int band = 0; band < FBANK_BANDS; band++)
            mean[band] += bands[band] / (double)FBANK_CONTEXT_FRAMES;
        if (frame >= SKIPPED)
            memcpy(out[frame - SKIPPED], bands, sizeof bands);
    }
    for (int frame = 0; frame < FBANK_FRAMES; frame++)
        for (int band = 0; band < FBANK_BANDS; band++)
            out[frame][band] -= (float)mean[band];
}
