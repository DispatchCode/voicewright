/* SPDX-License-Identifier: GPL-2.0-only */
/* Audio source: the microphone, or a file read in real time. Samples are mono floats. */
#ifndef AUDIO_H
#define AUDIO_H

#include <stdbool.h>
#include <stddef.h>

typedef struct Audio Audio;

/* The same sound at two sample rates. Both must be read regularly. */
typedef enum {
    STREAM_ANALYSIS, /* DSP_SAMPLE_RATE */
    STREAM_MODEL,    /* AUDIO_MODEL_SAMPLE_RATE, for the optional voice model */
    STREAM_COUNT
} Stream;

#define AUDIO_MODEL_SAMPLE_RATE 16000

/* Both return NULL on failure. */
Audio *audio_open_microphone(void);
Audio *audio_open_file(const char *path);
void audio_close(Audio *audio);

void audio_set_paused(Audio *audio, bool paused);

/* Copies the available samples of a stream without blocking and returns how many there were.
 * now_s is the current time in seconds; it paces file playback. */
size_t audio_read(Audio *audio, Stream stream, double now_s, float *samples, size_t capacity);

bool audio_is_microphone(const Audio *audio);

/* Device or file name, in UTF-8. */
const char *audio_name(const Audio *audio);

/* True once a file has been read to the end, or if the microphone has stopped sending,
 * for instance because it was unplugged. */
bool audio_finished(const Audio *audio);

#endif
