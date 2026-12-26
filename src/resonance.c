/* SPDX-License-Identifier: GPL-2.0-only */

#include "resonance.h"

#include <math.h>
#include <stdbool.h>

/* ---- Direct estimate: formant spacing ------------------------------------ */

/* A tube closed at one end resonates at F[i] = (i + 1/2) * spacing. The spacing is
 * a least-squares fit through the origin. */
static float tract_from_spacing(const float formants[DSP_FORMANT_COUNT])
{
    static const float SPEED_OF_SOUND_CM_S = 35000.0f;

    float numerator = 0.0f, denominator = 0.0f;
    for (int i = 0; i < DSP_FORMANT_COUNT; i++) {
        const float order = (float)i + 0.5f;
        numerator += order * formants[i];
        denominator += order * order;
    }
    return SPEED_OF_SOUND_CM_S * denominator / (2.0f * numerator);
}

/* ---- Estimate by comparison with the Italian vowels ---------------------- */

/* Average formants of 20 men and 20 women: Cosi, Ferrero and Vagges (1995),
 * "Rappresentazioni acustiche e uditive delle vocali italiane". */
typedef struct {
    float male[DSP_FORMANT_COUNT], female[DSP_FORMANT_COUNT];
} VowelPrototype;

static const VowelPrototype PROTOTYPES[] = {
    {{291, 2251, 3079}, {339, 2672, 3595}}, /* i */
    {{394, 2082, 2752}, {436, 2508, 3158}}, /* close e */
    {{513, 1989, 2669}, {630, 2302, 2999}}, /* open e */
    {{742, 1420, 2532}, {875, 1614, 2697}}, /* a */
    {{552, 949, 2569}, {688, 1115, 2712}},  /* open o */
    {{447, 856, 2528}, {506, 990, 2606}},   /* close o */
    {{325, 789, 2529}, {360, 838, 2466}},   /* u */
};
enum { PROTOTYPE_COUNT = sizeof PROTOTYPES / sizeof *PROTOTYPES };

/* F3 depends less on the vowel and more on size, so it weighs more. */
static const float WEIGHTS[DSP_FORMANT_COUNT] = {1.0f / 6, 2.0f / 6, 3.0f / 6};

/* Vocal tract halfway between the male and female averages of the prototypes. */
static const float NEUTRAL_TRACT_CM = 15.98f;

static const float MAX_LOG_SCALE = 0.22f; /* about 25% either side of the neutral voice */
static const float SCALE_PENALTY = 0.05f; /* for equal error, prefer moderate scales */
static const float MAX_COST = 0.017f;     /* above this: consonant, transition or error */

/* A shorter vocal tract multiplies all formants by the same factor, which on a log
 * scale is a common shift. Look for the prototype that, once shifted in the best
 * way, leaves the smallest error. */
static bool tract_from_prototypes(const float formants[DSP_FORMANT_COUNT], float *tract_cm)
{
    float best_cost = MAX_COST;
    for (int p = 0; p < PROTOTYPE_COUNT; p++) {
        float distance[DSP_FORMANT_COUNT], scale = 0.0f;
        for (int i = 0; i < DSP_FORMANT_COUNT; i++) {
            const float neutral = sqrtf(PROTOTYPES[p].male[i] * PROTOTYPES[p].female[i]);
            distance[i] = logf(formants[i] / neutral);
            scale += WEIGHTS[i] * distance[i];
        }
        scale = fminf(fmaxf(scale, -MAX_LOG_SCALE), MAX_LOG_SCALE);

        float cost = SCALE_PENALTY * scale * scale;
        for (int i = 0; i < DSP_FORMANT_COUNT; i++)
            cost += WEIGHTS[i] * (distance[i] - scale) * (distance[i] - scale);

        if (cost < best_cost) {
            best_cost = cost;
            *tract_cm = NEUTRAL_TRACT_CM * expf(-scale);
        }
    }
    return best_cost < MAX_COST;
}

/* The direct estimate varies too much with the vowel. The comparison corrects too
 * much when vowels are blurred, as in spontaneous speech. On 160 real sentences
 * their geometric mean was more reliable than either. */
float resonance_tract(const float formants[DSP_FORMANT_COUNT])
{
    for (int i = 0; i < DSP_FORMANT_COUNT; i++)
        if (formants[i] <= 0.0f)
            return 0.0f;

    float corrected = 0.0f;
    if (!tract_from_prototypes(formants, &corrected))
        return 0.0f;
    return sqrtf(corrected * tract_from_spacing(formants));
}
