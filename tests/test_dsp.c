/* SPDX-License-Identifier: GPL-2.0-only */
/* Checks the algorithms on synthetic signals with a known answer. */
#include "analyzer.h"
#include "dsp.h"
#include "session.h"
#include "test_support.h"

static void test_pitch(void)
{
    static const double frequencies[] = {80, 110, 165, 204, 260, 400};
    for (size_t k = 0; k < sizeof frequencies / sizeof *frequencies; k++) {
        float frame[DSP_FRAME_SIZE];
        for (int i = 0; i < DSP_FRAME_SIZE; i++) {
            const double t = 2.0 * PI * frequencies[k] * i / DSP_SAMPLE_RATE;
            frame[i] = (float)(0.3 * sin(t) + 0.2 * sin(2 * t) + 0.1 * sin(3 * t));
        }
        check_near("F0", dsp_pitch(frame, 0), frequencies[k], frequencies[k] * 0.005);
    }
}

static void test_unvoiced(void)
{
    float silence[DSP_FRAME_SIZE] = {0}, noise[DSP_FRAME_SIZE], formants[DSP_FORMANT_COUNT];
    unsigned state = 1;
    for (int i = 0; i < DSP_FRAME_SIZE; i++) {
        state = state * 1664525u + 1013904223u;
        noise[i] = (float)(state >> 16) / 32768.0f - 1.0f;
    }
    check_near("F0 of silence", dsp_pitch(silence, 0), 0, 0);
    check_near("F0 of noise", dsp_pitch(noise, 0), 0, 0);
    dsp_formants(silence, formants);
    check_near("F1 of silence", formants[0], 0, 0);
}

/* The source is known: harmonic levels fall by a chosen amount, then two formants
 * color the sound. The measure must give back the source, whatever the vowel. */
static void test_weight(void)
{
    enum { COUNT = 4 * DSP_FRAME_SIZE };
    static const float vowels[][DSP_FORMANT_COUNT] = {
        {320, 2300, 3000}, {420, 900, 2600}, {800, 1400, 2600}};
    static const double drops_db[] = {-5.0, 0.0, 6.0};
    for (int v = 0; v < 3; v++) {
        for (int d = 0; d < 3; d++) {
            float signal[COUNT];
            const double second = pow(10.0, -drops_db[d] / 20.0);
            for (int i = 0; i < COUNT; i++) {
                const double t = 2.0 * PI * 190.0 * i / DSP_SAMPLE_RATE;
                signal[i] = (float)(0.01 * (sin(t) + second * sin(2 * t)));
            }
            resonate(signal, COUNT, vowels[v][0], 80);
            resonate(signal, COUNT, vowels[v][1], 100);
            check_near("weight, dB", dsp_weight(signal + COUNT - DSP_FRAME_SIZE, 190, vowels[v]),
                       drops_db[d], 0.3);
        }
    }
}

static void test_vowel_session(void)
{
    enum { COUNT = DSP_SAMPLE_RATE };
    static const double expected[VOWEL_FORMANTS] = {600, 1700, 2800, 3900, 4800};
    static float signal[COUNT];
    static Analyzer analyzer;
    static Session session;

    synthesize_vowel(signal, COUNT, 200.0, expected);
    for (int i = 0; i < COUNT; i++)
        signal[i] *= 20.0f; /* as loud as speech */
    analyzer_reset(&analyzer);
    session_init(&session);
    for (int i = 0; i < COUNT; i += 77) /* blocks not aligned to the hop */
        analyzer_feed(&analyzer, signal + i, (size_t)(COUNT - i < 77 ? COUNT - i : 77), &session);

    check_near("number of measurements", (double)session.count,
               (COUNT - DSP_FRAME_SIZE) / DSP_HOP_SIZE + 1, 0);
    check_near("vowel: F0", histogram_median(&session.f0), 200, 2);
    for (int k = 0; k < DSP_FORMANT_COUNT; k++)
        check_near("vowel: formant", histogram_median(&session.formants[k]), expected[k], 60);
    check_near("% in range", 100 * histogram_fraction_between(&session.f0, 180, 220), 100, 1);
    session_free(&session);
}

int main(void)
{
    test_pitch();
    test_unvoiced();
    test_weight();
    test_vowel_session();
    return check_report();
}
