/* SPDX-License-Identifier: GPL-2.0-only */
/* Size of the voice, from its formants. */
#ifndef RESONANCE_H
#define RESONANCE_H

#include "dsp.h"

/* Apparent vocal tract length in cm: the shorter it is, the smaller the voice
 * sounds. The effect of the vowel being spoken is reduced, not removed. Returns 0
 * if the formants do not look like a vowel. */
float resonance_tract(const float formants[DSP_FORMANT_COUNT]);

#endif
