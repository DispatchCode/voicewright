/* SPDX-License-Identifier: GPL-2.0-only */
/* The optional voice model: downloads, installs and removes it, and runs it in the
 * background. The rest of the program works the same without it. */
#ifndef VOICE_MODEL_H
#define VOICE_MODEL_H

#include "fbank.h"

#include <stdbool.h>
#include <stddef.h>

#define VOICE_MODEL_SAMPLE_RATE FBANK_SAMPLE_RATE

/* Length of the stretch of speech that each score is about. */
#define VOICE_MODEL_WINDOW_S ((double)FBANK_FRAMES * FBANK_HOP_SIZE / FBANK_SAMPLE_RATE)

typedef enum {
    MODEL_ABSENT,
    MODEL_DOWNLOADING,
    MODEL_CHECKING, /* that the files arrived intact */
    MODEL_DOWNLOADED,
    MODEL_LOADING,
    MODEL_INSTALLED
} ModelState;

typedef struct VoiceModel VoiceModel;

/* The folder is where the files of the model are, or will be, kept. An installed model
 * starts loading at once. Returns NULL when out of memory. */
VoiceModel *voice_model_open(const char *folder);
void voice_model_close(VoiceModel *model);

/* To be called often: it notices when something in the background is over. */
void voice_model_update(VoiceModel *model);

ModelState voice_model_state(const VoiceModel *model);
double voice_model_progress(const VoiceModel *model); /* of the download, 0..1 */
double voice_model_size_mb(void);
const char *voice_model_error(const VoiceModel *model); /* "" if the last operation went well */

/* Each works only in the state given; otherwise it does nothing. */
void voice_model_download(VoiceModel *model);  /* ABSENT */
void voice_model_cancel(VoiceModel *model);    /* DOWNLOADING */
void voice_model_install(VoiceModel *model);   /* DOWNLOADED */
void voice_model_uninstall(VoiceModel *model); /* INSTALLED; the files are kept */
void voice_model_delete(VoiceModel *model);    /* DOWNLOADED */

/* Adds mono samples at VOICE_MODEL_SAMPLE_RATE. */
void voice_model_feed(VoiceModel *model, const float *samples, size_t count);

/* Forgets the samples, and the score being computed if any. */
void voice_model_reset(VoiceModel *model);

/* True when a second or more has passed since the last score and a new one can start. */
bool voice_model_wants_to_score(const VoiceModel *model);
void voice_model_start_score(VoiceModel *model);

/* Takes the score that has just been computed, if there is one. */
bool voice_model_take_score(VoiceModel *model, float *score);

#endif
