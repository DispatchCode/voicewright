/* SPDX-License-Identifier: GPL-2.0-only */
/* The neural network of the voice model: from a stretch of speech to a score that is
 * higher the more feminine the voice sounds to the network.
 *
 * It is a ResNet-101 (VBx, Brno University of Technology) that describes the speaker,
 * followed by a small classifier (inaSpeechSegmenter, INA). */
#ifndef VOICENET_H
#define VOICENET_H

#include "fbank.h"

typedef struct VoiceNet VoiceNet;

/* Reads the two original files. They must be intact, which is for the caller to check.
 * Returns NULL if they cannot be read. */
VoiceNet *voicenet_load(const char *onnx_path, const char *classifier_path);
void voicenet_free(VoiceNet *net);

/* Takes a few tenths of a second. Not thread safe: one call at a time for each net. */
float voicenet_score(VoiceNet *net, float features[FBANK_FRAMES][FBANK_BANDS]);

#endif
