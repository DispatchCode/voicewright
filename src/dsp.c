/* SPDX-License-Identifier: GPL-2.0-only */

#include "dsp.h"

#include <math.h>
#include <string.h>

#define PI 3.14159265358979323846

/* ---- Level --------------------------------------------------------------- */

float dsp_level_db(const float frame[DSP_FRAME_SIZE])
{
    float energy = 0.0f;
    for (int i = 0; i < DSP_FRAME_SIZE; i++)
        energy += frame[i] * frame[i];

    const float mean_square = energy / DSP_FRAME_SIZE;
    return 10.0f * log10f(fmaxf(mean_square, 1e-10f));
}

/* ---- Pitch: YIN ---------------------------------------------------------- */

enum {
    FILTER_SETTLING = 50, /* first samples, spoiled by the filter transient */
    LAG_MIN = DSP_SAMPLE_RATE / DSP_F0_MAX,
    LAG_MAX = DSP_SAMPLE_RATE / DSP_F0_MIN + 1,
    YIN_SIZE = DSP_FRAME_SIZE - FILTER_SETTLING,
    YIN_WINDOW = YIN_SIZE - LAG_MAX
};

/* Highest accepted aperiodicity: lower values make the detector stricter. Both
 * constants were tuned on 160 real sentences, checking the results against phoneme
 * labels and Praat. */
static const float YIN_THRESHOLD = 0.30f;

/* How much worse than the best a shorter period may be and still win. Too low
 * gives octave errors downwards, too high gives them upwards. */
static const float YIN_TOLERANCE = 0.05f;

/* To follow a voice from one frame to the next. */
static const float YIN_FOLLOW_THRESHOLD = 0.50f;
static const float YIN_MAX_CHANGE = 1.10f;

/* Cumulative mean normalized difference: about 1 where the signal does not repeat,
 * close to 0 at multiples of the period. */
static void yin_difference(const float signal[YIN_SIZE], float diff[LAG_MAX + 1])
{
    float cumulative = 0.0f;
    diff[0] = 1.0f;

    for (int lag = 1; lag <= LAG_MAX; lag++) {
        float sum = 0.0f;
        for (int i = 0; i < YIN_WINDOW; i++) {
            const float delta = signal[i] - signal[i + lag];
            sum += delta * delta;
        }
        cumulative += sum;
        diff[lag] = cumulative > 0.0f ? sum * (float)lag / cumulative : 1.0f;
    }
}

static bool is_local_minimum(const float *diff, int lag)
{
    return diff[lag] <= diff[lag - 1] && diff[lag] < diff[lag + 1];
}

/* The shortest period among those nearly as good as the best one, or 0. Two or
 * three periods repeat just as well as one, so the shortest is the right one. */
static int yin_find_period(const float diff[LAG_MAX + 1])
{
    float best = YIN_THRESHOLD;
    for (int lag = LAG_MIN; lag < LAG_MAX; lag++)
        if (is_local_minimum(diff, lag) && diff[lag] < best)
            best = diff[lag];
    if (best >= YIN_THRESHOLD)
        return 0;

    int lag = LAG_MIN;
    while (!is_local_minimum(diff, lag) || diff[lag] > best + YIN_TOLERANCE)
        lag++;
    return lag;
}

/* The best period close to the previous one, or 0. A voice that is already going on
 * may get breathy or weak for a moment: weaker evidence is enough to follow it. */
static int yin_follow_period(const float diff[LAG_MAX + 1], float previous_f0)
{
    const float previous = DSP_SAMPLE_RATE / previous_f0;
    const int first = (int)fmaxf(previous / YIN_MAX_CHANGE, LAG_MIN);
    const int last = (int)fminf(previous * YIN_MAX_CHANGE, LAG_MAX - 1);

    int best = 0;
    for (int lag = first; lag <= last; lag++)
        if (is_local_minimum(diff, lag) && diff[lag] < (best ? diff[best] : YIN_FOLLOW_THRESHOLD))
            best = lag;
    return best;
}

/* Offset of the vertex of a parabola through three evenly spaced points. */
static float parabolic_offset(float left, float center, float right)
{
    const float curvature = left - 2.0f * center + right;
    return curvature > 0.0f ? 0.5f * (left - right) / curvature : 0.0f;
}

/* Second-order Butterworth low-pass. In a bright voice the high frequencies fall
 * out of step whenever the period is not a whole number of samples, and the voice
 * would look aperiodic. */
static void keep_low_frequencies(const float frame[DSP_FRAME_SIZE], float out[YIN_SIZE])
{
    static const double CUTOFF_HZ = 900.0;
    const double k = tan(PI * CUTOFF_HZ / DSP_SAMPLE_RATE);
    const double norm = 1.0 / (1.0 + sqrt(2.0) * k + k * k);
    const double gain = k * k * norm;
    const double a1 = 2.0 * (k * k - 1.0) * norm;
    const double a2 = (1.0 - sqrt(2.0) * k + k * k) * norm;

    double z1 = 0.0, z2 = 0.0;
    for (int i = 0; i < DSP_FRAME_SIZE; i++) {
        const double low = gain * frame[i] + z1;
        z1 = 2.0 * gain * frame[i] - a1 * low + z2;
        z2 = gain * frame[i] - a2 * low;
        if (i >= FILTER_SETTLING)
            out[i - FILTER_SETTLING] = (float)low;
    }
}

float dsp_pitch(const float frame[DSP_FRAME_SIZE], float previous_f0)
{
    float signal[YIN_SIZE], diff[LAG_MAX + 1];
    keep_low_frequencies(frame, signal);
    yin_difference(signal, diff);

    int lag = yin_find_period(diff);
    if (lag == 0 && previous_f0 > 0.0f)
        lag = yin_follow_period(diff, previous_f0);
    if (lag == 0)
        return 0.0f;

    const float period = (float)lag + parabolic_offset(diff[lag - 1], diff[lag], diff[lag + 1]);
    return DSP_SAMPLE_RATE / period;
}

/* ---- Formants: LPC (Burg) and polynomial roots --------------------------- */

enum { LPC_ORDER = 10 }; /* two poles for each of the 5 expected formants */

static const double PREEMPHASIS_HZ = 50.0;
static const double FORMANT_MIN_HZ = 90.0;
static const double FORMANT_MAX_HZ = DSP_SAMPLE_RATE / 2.0 - 50.0;

/* Minimal complex type: MSVC does not support the standard <complex.h>. */
typedef struct {
    double re, im;
} Complex;

static Complex c_sub(Complex a, Complex b)
{
    return (Complex){a.re - b.re, a.im - b.im};
}

static Complex c_mul(Complex a, Complex b)
{
    return (Complex){a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re};
}

static Complex c_div(Complex a, Complex b)
{
    const double norm = b.re * b.re + b.im * b.im;
    return (Complex){(a.re * b.re + a.im * b.im) / norm, (a.im * b.re - a.re * b.im) / norm};
}

/* Pre-emphasis, to offset the natural high-frequency roll-off, and Gaussian
 * window. */
static void prepare_lpc_frame(const float *frame, double out[DSP_FRAME_SIZE])
{
    const double emphasis = exp(-2.0 * PI * PREEMPHASIS_HZ / DSP_SAMPLE_RATE);
    const double center = (DSP_FRAME_SIZE - 1) / 2.0;

    out[0] = 0.0;
    for (int i = 1; i < DSP_FRAME_SIZE; i++) {
        const double x = (i - center) / center;
        out[i] = (frame[i] - emphasis * frame[i - 1]) * exp(-12.0 * x * x);
    }
}

/* Coefficients a[1..p] of the filter A(z) = 1 + a1 z^-1 + ... + ap z^-p. */
static bool lpc_burg(const double signal[DSP_FRAME_SIZE], double a[LPC_ORDER + 1])
{
    double forward[DSP_FRAME_SIZE], backward[DSP_FRAME_SIZE];
    memcpy(forward, signal, sizeof forward);
    memcpy(backward, signal, sizeof backward);

    memset(a, 0, (LPC_ORDER + 1) * sizeof *a);
    a[0] = 1.0;

    for (int order = 1; order <= LPC_ORDER; order++) {
        double numerator = 0.0, denominator = 0.0;
        for (int i = order; i < DSP_FRAME_SIZE; i++) {
            numerator += forward[i] * backward[i - 1];
            denominator += forward[i] * forward[i] + backward[i - 1] * backward[i - 1];
        }
        if (denominator <= 1e-20)
            return false;
        const double reflection = -2.0 * numerator / denominator;

        for (int i = 0; i <= order / 2; i++) {
            const double low = a[i], high = a[order - i];
            a[i] = low + reflection * high;
            a[order - i] = high + reflection * low;
        }
        /* Backwards, because backward[i - 1] must still hold its previous value. */
        for (int i = DSP_FRAME_SIZE - 1; i >= order; i--) {
            const double f = forward[i], b = backward[i - 1];
            forward[i] = f + reflection * b;
            backward[i] = b + reflection * f;
        }
    }
    return true;
}

/* All the roots of a monic polynomial (Durand-Kerner method). */
static void polynomial_roots(const double a[LPC_ORDER + 1], Complex roots[LPC_ORDER])
{
    enum { MAX_ITERATIONS = 200 };
    const double tolerance = 1e-16; /* on the squared correction */

    /* Start on a circle inside the unit circle, rotated off the real axis. */
    for (int i = 0; i < LPC_ORDER; i++) {
        const double angle = 2.0 * PI * i / LPC_ORDER + 0.4;
        roots[i] = (Complex){0.9 * cos(angle), 0.9 * sin(angle)};
    }

    for (int iteration = 0; iteration < MAX_ITERATIONS; iteration++) {
        double largest_step = 0.0;
        for (int i = 0; i < LPC_ORDER; i++) {
            Complex value = {1.0, 0.0};
            Complex product = {1.0, 0.0};
            for (int k = 1; k <= LPC_ORDER; k++) {
                value = c_mul(value, roots[i]);
                value.re += a[k];
            }
            for (int k = 0; k < LPC_ORDER; k++)
                if (k != i)
                    product = c_mul(product, c_sub(roots[i], roots[k]));

            const Complex step = c_div(value, product);
            roots[i] = c_sub(roots[i], step);
            largest_step = fmax(largest_step, step.re * step.re + step.im * step.im);
        }
        if (largest_step < tolerance)
            break;
    }
}

/* Inserts a frequency into a fixed-length ascending list. */
static void insert_formant(float formants[DSP_FORMANT_COUNT], float frequency)
{
    for (int i = 0; i < DSP_FORMANT_COUNT; i++) {
        if (formants[i] == 0.0f || frequency < formants[i]) {
            const float displaced = formants[i];
            formants[i] = frequency;
            if (displaced == 0.0f)
                return;
            frequency = displaced;
        }
    }
}

void dsp_formants(const float frame[DSP_FRAME_SIZE], float formants[DSP_FORMANT_COUNT])
{
    double signal[DSP_FRAME_SIZE];
    double coefficients[LPC_ORDER + 1];
    Complex roots[LPC_ORDER];

    memset(formants, 0, DSP_FORMANT_COUNT * sizeof *formants);
    prepare_lpc_frame(frame, signal);
    if (!lpc_burg(signal, coefficients))
        return;
    polynomial_roots(coefficients, roots);

    for (int i = 0; i < LPC_ORDER; i++) {
        if (roots[i].im <= 0.0) /* one root of each conjugate pair is enough */
            continue;
        const double frequency = atan2(roots[i].im, roots[i].re) * DSP_SAMPLE_RATE / (2.0 * PI);

        /* No bandwidth filter: dropping a wide formant would shift all the
         * following ones down a place, and F4 would be read as F3. */
        if (frequency > FORMANT_MIN_HZ && frequency < FORMANT_MAX_HZ)
            insert_formant(formants, (float)frequency);
    }
}

/* ---- Weight -------------------------------------------------------------- */

/* Level in dB of one frequency, through a Hann window. */
static double level_at(const float frame[DSP_FRAME_SIZE], double frequency)
{
    const double step = 2.0 * PI * frequency / DSP_SAMPLE_RATE;
    double re = 0.0, im = 0.0;
    for (int i = 0; i < DSP_FRAME_SIZE; i++) {
        const double sample = frame[i] * (0.5 - 0.5 * cos(2.0 * PI * i / (DSP_FRAME_SIZE - 1)));
        re += sample * cos(step * i);
        im += sample * sin(step * i);
    }
    return 10.0 * log10(re * re + im * im + 1e-20);
}

/* How much a formant boosts a frequency, in dB (Iseli and Alwan, 2004). */
static double formant_boost(double frequency, double formant, double bandwidth)
{
    const double r = exp(-PI * bandwidth / DSP_SAMPLE_RATE);
    const double pole = 2.0 * PI * formant / DSP_SAMPLE_RATE;
    const double omega = 2.0 * PI * frequency / DSP_SAMPLE_RATE;
    const double at_zero = 1.0 - 2.0 * r * cos(pole) + r * r;
    const double below = 1.0 - 2.0 * r * cos(omega - pole) + r * r;
    const double above = 1.0 - 2.0 * r * cos(omega + pole) + r * r;
    return 10.0 * log10(at_zero * at_zero / (below * above));
}

static double source_level(const float frame[DSP_FRAME_SIZE], double frequency,
                           const float formants[DSP_FORMANT_COUNT])
{
    return level_at(frame, frequency) - formant_boost(frequency, formants[0], 80.0) -
           formant_boost(frequency, formants[1], 100.0);
}

bool dsp_weight_is_measurable(float f0, const float formants[DSP_FORMANT_COUNT])
{
    static const float MIN_F1_TO_F0 = 2.4f;
    return formants[0] > MIN_F1_TO_F0 * f0 && formants[1] > 0.0f;
}

float dsp_weight(const float frame[DSP_FRAME_SIZE], float f0,
                 const float formants[DSP_FORMANT_COUNT])
{
    return (float)(source_level(frame, f0, formants) - source_level(frame, 2.0 * f0, formants));
}
