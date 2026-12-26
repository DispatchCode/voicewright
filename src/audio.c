/* SPDX-License-Identifier: GPL-2.0-only */
/* This file must not include raylib: windows.h, pulled in by miniaudio, defines
 * clashing names (Rectangle, CloseWindow, ...). */
#include "audio.h"
#include "dsp.h"

#include "miniaudio.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

enum {
    CAPTURE_SAMPLE_RATE = 48000,
    /* On Windows the UI stops while its window is being dragged. */
    RING_SECONDS = 10
};

static const ma_uint32 SAMPLE_RATES[STREAM_COUNT] = {DSP_SAMPLE_RATE, AUDIO_MODEL_SAMPLE_RATE};

/* After a pause a file resumes where it stopped instead of catching up. */
static const double MAX_FILE_STEP_S = 0.1;

/* A working microphone sends samples all the time, even in silence. Not every system
 * reports that one was unplugged, but they all stop sending. */
static const double MICROPHONE_TIMEOUT_S = 3.0;

typedef enum { SOURCE_MICROPHONE, SOURCE_FILE } SourceKind;

typedef struct {
    /* The audio thread writes to the ring buffer, the UI reads from it. */
    ma_resampler resampler;
    ma_pcm_rb ring;
    bool timing; /* last_read_s is valid */
} MicrophoneStream;

/* Decoded at the pace of the caller's clock. */
typedef struct {
    ma_decoder decoder;
    double frames_due;
} FileStream;

typedef struct {
    union {
        MicrophoneStream microphone;
        FileStream file;
    };
    double last_read_s;
    bool finished;
} StreamState;

struct Audio {
    SourceKind kind;
    char name[256];
    ma_device device; /* microphone only */
    StreamState streams[STREAM_COUNT];
};

static void capture(MicrophoneStream *stream, const float *source, ma_uint32 frame_count)
{
    /* Several passes may be needed because the ring buffer wraps around. When it
     * is full the extra samples are dropped: the audio thread must never wait. */
    while (frame_count > 0) {
        ma_uint32 writable = ma_pcm_rb_get_subbuffer_size(&stream->ring);
        void *destination;
        if (ma_pcm_rb_acquire_write(&stream->ring, &writable, &destination) != MA_SUCCESS ||
            writable == 0)
            return;

        ma_uint64 consumed = frame_count, produced = writable;
        ma_resampler_process_pcm_frames(&stream->resampler, source, &consumed, destination,
                                        &produced);
        ma_pcm_rb_commit_write(&stream->ring, (ma_uint32)produced);
        if (consumed == 0 && produced == 0)
            return;
        source += consumed;
        frame_count -= (ma_uint32)consumed;
    }
}

static void on_capture(ma_device *device, void *output, const void *input, ma_uint32 frame_count)
{
    (void)output;
    Audio *audio = device->pUserData;
    for (int i = 0; i < STREAM_COUNT; i++)
        capture(&audio->streams[i].microphone, input, frame_count);
}

static bool open_microphone_stream(MicrophoneStream *stream, ma_uint32 sample_rate)
{
    if (ma_pcm_rb_init(ma_format_f32, 1, RING_SECONDS * sample_rate, NULL, NULL, &stream->ring) !=
        MA_SUCCESS)
        return false;

    /* Operating system resamplers can be poor enough to shift the formants, so
     * capture at a native rate and convert here, with the same filter used for
     * files. */
    ma_resampler_config config = ma_resampler_config_init(
        ma_format_f32, 1, CAPTURE_SAMPLE_RATE, sample_rate, ma_resample_algorithm_linear);
    config.linear.lpfOrder = MA_MAX_FILTER_ORDER;
    if (ma_resampler_init(&config, NULL, &stream->resampler) != MA_SUCCESS) {
        ma_pcm_rb_uninit(&stream->ring);
        return false;
    }
    return true;
}

static void close_microphone_stream(MicrophoneStream *stream)
{
    ma_resampler_uninit(&stream->resampler, NULL);
    ma_pcm_rb_uninit(&stream->ring);
}

Audio *audio_open_microphone(void)
{
    Audio *audio = calloc(1, sizeof *audio);
    if (!audio)
        return NULL;
    audio->kind = SOURCE_MICROPHONE;

    int opened = 0;
    for (; opened < STREAM_COUNT; opened++)
        if (!open_microphone_stream(&audio->streams[opened].microphone, SAMPLE_RATES[opened]))
            goto fail;

    ma_device_config config = ma_device_config_init(ma_device_type_capture);
    config.capture.format = ma_format_f32;
    config.capture.channels = 1;
    config.sampleRate = CAPTURE_SAMPLE_RATE;
    config.dataCallback = on_capture;
    config.pUserData = audio;

    if (ma_device_init(NULL, &config, &audio->device) != MA_SUCCESS)
        goto fail;
    snprintf(audio->name, sizeof audio->name, "%s", audio->device.capture.name);
    if (ma_device_start(&audio->device) != MA_SUCCESS) {
        ma_device_uninit(&audio->device);
        goto fail;
    }
    return audio;

fail:
    while (opened > 0)
        close_microphone_stream(&audio->streams[--opened].microphone);
    free(audio);
    return NULL;
}

static const char *file_name_of(const char *path)
{
    const char *name = path;
    for (const char *c = path; *c; c++)
        if (*c == '/' || *c == '\\')
            name = c + 1;
    return name;
}

Audio *audio_open_file(const char *path)
{
    Audio *audio = calloc(1, sizeof *audio);
    if (!audio)
        return NULL;
    audio->kind = SOURCE_FILE;

    for (int i = 0; i < STREAM_COUNT; i++) {
        ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 1, SAMPLE_RATES[i]);
        config.resampling.linear.lpfOrder = MA_MAX_FILTER_ORDER;
        if (ma_decoder_init_file(path, &config, &audio->streams[i].file.decoder) != MA_SUCCESS) {
            while (i > 0)
                ma_decoder_uninit(&audio->streams[--i].file.decoder);
            free(audio);
            return NULL;
        }
    }
    snprintf(audio->name, sizeof audio->name, "%s", file_name_of(path));
    return audio;
}

void audio_close(Audio *audio)
{
    if (!audio)
        return;
    if (audio->kind == SOURCE_MICROPHONE) {
        /* If the PulseAudio server has gone, uninit waits forever without this. On
         * other systems it is better avoided: it may hang after the computer sleeps. */
        if (audio->device.pContext->backend == ma_backend_pulseaudio)
            ma_device_stop(&audio->device);
        ma_device_uninit(&audio->device);
        for (int i = 0; i < STREAM_COUNT; i++)
            close_microphone_stream(&audio->streams[i].microphone);
    } else {
        for (int i = 0; i < STREAM_COUNT; i++)
            ma_decoder_uninit(&audio->streams[i].file.decoder);
    }
    free(audio);
}

void audio_set_paused(Audio *audio, bool paused)
{
    /* A file stops by itself when nobody reads it. */
    if (audio->kind != SOURCE_MICROPHONE)
        return;
    if (paused)
        ma_device_stop(&audio->device);
    else
        ma_device_start(&audio->device);
    for (int i = 0; i < STREAM_COUNT; i++)
        audio->streams[i].microphone.timing = false;
}

static size_t read_microphone(StreamState *stream, double now_s, float *samples, size_t capacity)
{
    size_t total = 0;
    while (total < capacity) {
        ma_uint32 chunk = (ma_uint32)(capacity - total);
        void *source;
        if (ma_pcm_rb_acquire_read(&stream->microphone.ring, &chunk, &source) != MA_SUCCESS ||
            chunk == 0)
            break;
        ma_copy_pcm_frames(samples + total, source, chunk, ma_format_f32, 1);
        ma_pcm_rb_commit_read(&stream->microphone.ring, chunk);
        total += chunk;
    }

    if (total > 0 || !stream->microphone.timing)
        stream->last_read_s = now_s;
    stream->microphone.timing = true;
    stream->finished = now_s - stream->last_read_s > MICROPHONE_TIMEOUT_S;
    return total;
}

static size_t read_file(StreamState *stream, ma_uint32 sample_rate, double now_s, float *samples,
                        size_t capacity)
{
    const double step = fmin(fmax(now_s - stream->last_read_s, 0.0), MAX_FILE_STEP_S);
    stream->last_read_s = now_s;
    stream->file.frames_due += step * sample_rate;

    size_t wanted = (size_t)stream->file.frames_due;
    if (wanted > capacity)
        wanted = capacity;
    if (stream->finished || wanted == 0)
        return 0;

    ma_uint64 read = 0;
    ma_decoder_read_pcm_frames(&stream->file.decoder, samples, wanted, &read);
    stream->file.frames_due -= (double)read;
    stream->finished = read < wanted;
    return (size_t)read;
}

size_t audio_read(Audio *audio, Stream stream, double now_s, float *samples, size_t capacity)
{
    StreamState *state = &audio->streams[stream];
    return audio->kind == SOURCE_MICROPHONE
               ? read_microphone(state, now_s, samples, capacity)
               : read_file(state, SAMPLE_RATES[stream], now_s, samples, capacity);
}

bool audio_is_microphone(const Audio *audio)
{
    return audio->kind == SOURCE_MICROPHONE;
}

const char *audio_name(const Audio *audio)
{
    return audio->name;
}

bool audio_finished(const Audio *audio)
{
    return audio->streams[STREAM_ANALYSIS].finished;
}
