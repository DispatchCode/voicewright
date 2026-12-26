/* SPDX-License-Identifier: GPL-2.0-only */
#include "voicenet.h"

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Files --------------------------------------------------------------- */

typedef struct {
    const uint8_t *data;
    size_t size;
} Bytes;

static uint8_t *read_file(const char *path, size_t *size)
{
    FILE *file = fopen(path, "rb");
    if (!file)
        return NULL;
    uint8_t *data = NULL;
    if (fseek(file, 0, SEEK_END) == 0) {
        const long length = ftell(file);
        rewind(file);
        data = length > 0 ? malloc((size_t)length) : NULL;
        if (data && fread(data, 1, (size_t)length, file) != (size_t)length) {
            free(data);
            data = NULL;
        }
        *size = data ? (size_t)length : 0;
    }
    fclose(file);
    return data;
}

/* ---- ONNX: just enough of the format to find the weights by name ----------- */

/* Protocol Buffers field: a number, or bytes that may hold more fields. */
typedef struct {
    unsigned number;
    Bytes bytes;
} Field;

static uint64_t next_varint(Bytes *in)
{
    uint64_t value = 0;
    for (int shift = 0; in->size > 0 && shift < 64; shift += 7) {
        const uint8_t byte = *in->data++;
        in->size--;
        value |= (uint64_t)(byte & 0x7F) << shift;
        if (!(byte & 0x80))
            break;
    }
    return value;
}

static bool next_field(Bytes *in, Field *field)
{
    enum { VARINT = 0, FIXED64 = 1, BYTES = 2, FIXED32 = 5 };
    if (in->size == 0)
        return false;

    const uint64_t key = next_varint(in);
    uint64_t length = 0;
    switch (key & 7) {
    case VARINT:  next_varint(in); break;
    case FIXED64: length = 8; break;
    case BYTES:   length = next_varint(in); break;
    case FIXED32: length = 4; break;
    default:      return false;
    }
    if (length > in->size)
        return false;
    *field = (Field){(unsigned)(key >> 3), {in->data, (size_t)length}};
    in->data += length;
    in->size -= (size_t)length;
    return true;
}

/* First field with that number, or empty. */
static Bytes find_field(Bytes in, unsigned number)
{
    Field field;
    while (next_field(&in, &field))
        if (field.number == number)
            return field.bytes;
    return (Bytes){NULL, 0};
}

/* Copies the values of a tensor; false if it is missing or of another size. */
static bool read_tensor(Bytes graph, const char *name, float *out, size_t count)
{
    enum { GRAPH_INITIALIZER = 5, TENSOR_NAME = 8, TENSOR_RAW_DATA = 9 };
    Field field;
    while (next_field(&graph, &field)) {
        if (field.number != GRAPH_INITIALIZER)
            continue;
        const Bytes found = find_field(field.bytes, TENSOR_NAME);
        if (found.size != strlen(name) || memcmp(found.data, name, found.size) != 0)
            continue;
        const Bytes raw = find_field(field.bytes, TENSOR_RAW_DATA);
        if (raw.size != count * sizeof *out)
            return false;
        memcpy(out, raw.data, raw.size); /* little endian, like every supported system */
        return true;
    }
    return false;
}

/* ---- Convolutions -------------------------------------------------------- */

/* Output channels are computed in groups of LANES, a few positions at a time, so that
 * the sums stay in processor registers. */
enum { LANES = 16, POSITIONS = 6 };

typedef struct {
    int inputs, outputs, kernel; /* kernel: 1 or 3 */
    float *weights;              /* [group][kernel * kernel * inputs][LANES] */
    float *bias;
} Convolution;

/* Channels last: values[(time * bands + band) * channels + channel]. */
typedef struct {
    int frames, bands, channels;
    float *values;
} Tensor;

/* For every position, the sums of its count inputs times each of the LANES weights. This is
 * where all the time goes. */
#if defined(__GNUC__)
static void multiply_portable(const float *in, int count, const float *weights, float out[][LANES])
{
    enum { QUADS = LANES / 4 };
    typedef float Quad __attribute__((vector_size(4 * sizeof(float))));
    for (int p = 0; p < POSITIONS; p++, in += count) {
        Quad sums[QUADS] = {{0}};
        for (int i = 0; i < count; i++) {
#pragma GCC unroll 4
            for (int q = 0; q < QUADS; q++) {
                Quad quad;
                memcpy(&quad, weights + i * LANES + q * 4, sizeof quad);
                sums[q] += in[i] * quad;
            }
        }
        memcpy(out[p], sums, sizeof sums);
    }
}
#else
static void multiply_portable(const float *in, int count, const float *weights, float out[][LANES])
{
    memset(out, 0, POSITIONS * sizeof *out);
    for (int p = 0; p < POSITIONS; p++, in += count)
        for (int i = 0; i < count; i++)
            for (int lane = 0; lane < LANES; lane++)
                out[p][lane] += in[i] * weights[i * LANES + lane];
}
#endif

#if defined(__GNUC__) && defined(__x86_64__)
#define CAN_USE_AVX2 1

enum { HALF = LANES / 2 }; /* the size of an AVX register */
typedef float Half __attribute__((vector_size(HALF * sizeof(float))));

/* The same, faster: all the positions advance together, so the processor
 * never waits for the previous sum. */
__attribute__((target("avx2,fma"))) static void
multiply_avx2(const float *in, int count, const float *weights, float out[][LANES])
{
    Half left[POSITIONS] = {{0}}, right[POSITIONS] = {{0}};
    for (int i = 0; i < count; i++, weights += LANES) {
        Half l, r;
        memcpy(&l, weights, sizeof l);
        memcpy(&r, weights + HALF, sizeof r);
#pragma GCC unroll 6
        for (int p = 0; p < POSITIONS; p++) {
            const float value = in[p * count + i];
            left[p] += value * l;
            right[p] += value * r;
        }
    }
    for (int p = 0; p < POSITIONS; p++) {
        memcpy(out[p], &left[p], sizeof left[p]);
        memcpy(out[p] + HALF, &right[p], sizeof right[p]);
    }
}
#else
#define CAN_USE_AVX2 0
#endif

typedef void Multiply(const float *in, int count, const float *weights, float out[][LANES]);

static Multiply *best_multiply(void)
{
#if CAN_USE_AVX2
    if (__builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma"))
        return multiply_avx2;
#endif
    return multiply_portable;
}

static int group_count(const Convolution *conv)
{
    return (conv->outputs + LANES - 1) / LANES;
}

static size_t patch_size(const Convolution *conv)
{
    return (size_t)conv->kernel * (size_t)conv->kernel * (size_t)conv->inputs;
}

static size_t tensor_size(const Tensor *tensor)
{
    return (size_t)tensor->frames * (size_t)tensor->bands * (size_t)tensor->channels;
}

/* Input values seen by one output position; zeros outside the edges. */
static void gather_patch(const Tensor *in, int kernel, int frame, int band, float *patch)
{
    const size_t channels = (size_t)in->channels;
    const int reach = kernel / 2;
    for (int f = frame - reach; f <= frame + reach; f++) {
        for (int b = band - reach; b <= band + reach; b++, patch += channels) {
            if (f < 0 || f >= in->frames || b < 0 || b >= in->bands)
                memset(patch, 0, channels * sizeof *patch);
            else
                memcpy(patch, in->values + (size_t)(f * in->bands + b) * channels,
                       channels * sizeof *patch);
        }
    }
}

/* Every activation in this network is either a ReLU or none. */
static void convolve(const Convolution *conv, Multiply *multiply, const Tensor *in, int stride,
                     bool relu, float *patches, Tensor *out)
{
    out->frames = (in->frames + stride - 1) / stride;
    out->bands = (in->bands + stride - 1) / stride;
    out->channels = conv->outputs;

    const size_t patch = patch_size(conv);
    const int positions = out->frames * out->bands;
    for (int first = 0; first < positions; first += POSITIONS) {
        const int used = positions - first < POSITIONS ? positions - first : POSITIONS;
        for (int p = 0; p < used; p++) {
            const int position = first + p;
            gather_patch(in, conv->kernel, position / out->bands * stride,
                         position % out->bands * stride, patches + (size_t)p * patch);
        }

        for (int group = 0; group < group_count(conv); group++) {
            float sums[POSITIONS][LANES];
            multiply(patches, (int)patch, conv->weights + (size_t)group * patch * LANES, sums);

            const int start = group * LANES;
            for (int p = 0; p < used; p++) {
                float *values = out->values + (size_t)(first + p) * (size_t)conv->outputs + start;
                for (int lane = 0; lane < LANES && start + lane < conv->outputs; lane++) {
                    const float value = sums[p][lane] + conv->bias[start + lane];
                    values[lane] = relu && value < 0.0f ? 0.0f : value;
                }
            }
        }
    }
}

/* ---- Network ------------------------------------------------------------- */

enum {
    STAGE_COUNT = 4,
    MAX_BLOCKS = 23,
    FIRST_CHANNELS = 32,
    EXPANSION = 4, /* output channels of a block / channels inside it */
    LAST_CHANNELS = FIRST_CHANNELS * 8 * EXPANSION,
    LAST_BANDS = FBANK_BANDS / 8,
    LAST_VALUES = LAST_CHANNELS * LAST_BANDS,
    EMBEDDING_SIZE = 256,
    HIDDEN_SIZE = 512,
    BUFFER_COUNT = 5,
    MAX_PATCH = 9 * FIRST_CHANNELS * 8, /* 3x3 convolution of the last stage */
    /* The first stage is the largest; each of the others halves both dimensions and
     * doubles the channels. */
    MAX_ACTIVATIONS = FBANK_FRAMES * FBANK_BANDS * FIRST_CHANNELS * EXPANSION
};

static const int BLOCK_COUNTS[STAGE_COUNT] = {3, 4, MAX_BLOCKS, 3};

/* The classifier was trained on embeddings multiplied by this. */
static const float EMBEDDING_SCALE = 10.0f;

/* Bottleneck block of a ResNet. */
typedef struct {
    Convolution narrow, spatial, widen;
    Convolution shortcut; /* only in the first block of a stage */
} Block;

typedef struct {
    float kernel[EMBEDDING_SIZE][HIDDEN_SIZE], bias[HIDDEN_SIZE];
    float gamma[HIDDEN_SIZE], beta[HIDDEN_SIZE]; /* batch normalization */
    float mean[HIDDEN_SIZE], variance[HIDDEN_SIZE];
    float output_kernel[HIDDEN_SIZE], output_bias;
} Classifier;

struct VoiceNet {
    Multiply *multiply;
    Convolution input;
    Block blocks[STAGE_COUNT][MAX_BLOCKS];
    float embedding_weights[EMBEDDING_SIZE][2 * LAST_VALUES];
    float embedding_bias[EMBEDDING_SIZE];
    Classifier classifier;

    /* Working memory. */
    float activations[BUFFER_COUNT][MAX_ACTIVATIONS];
    float pooled[2 * LAST_VALUES];
    float patches[POSITIONS * MAX_PATCH];
};

/* All stages but the first start by halving the resolution. */
static int block_stride(int stage, int block)
{
    return stage > 0 && block == 0 ? 2 : 1;
}

static void add_and_rectify(Tensor *out, const Tensor *other)
{
    const size_t size = tensor_size(out);
    for (size_t i = 0; i < size; i++) {
        const float sum = out->values[i] + other->values[i];
        out->values[i] = sum < 0.0f ? 0.0f : sum;
    }
}

/* Mean and deviation over time of every channel in every band. */
static void pool_over_time(const Tensor *in, float out[2 * LAST_VALUES])
{
    static const double TINY = 1e-10;
    for (int channel = 0; channel < LAST_CHANNELS; channel++) {
        for (int band = 0; band < LAST_BANDS; band++) {
            double sum = 0.0, squares = 0.0;
            for (int frame = 0; frame < in->frames; frame++) {
                const double value =
                    in->values[(frame * LAST_BANDS + band) * LAST_CHANNELS + channel];
                sum += value;
                squares += value * value;
            }
            const double mean = sum / in->frames;
            const int index = channel * LAST_BANDS + band;
            out[index] = (float)mean;
            out[LAST_VALUES + index] =
                (float)sqrt(fmax(squares / in->frames - mean * mean, 0.0) + TINY);
        }
    }
}

static float dot(const float *a, const float *b, int count)
{
    double sum = 0.0;
    for (int i = 0; i < count; i++)
        sum += (double)a[i] * b[i];
    return (float)sum;
}

static float classify(const Classifier *classifier, const float embedding[EMBEDDING_SIZE])
{
    static const float EPSILON = 1e-3f;
    float score = classifier->output_bias;
    for (int unit = 0; unit < HIDDEN_SIZE; unit++) {
        float sum = classifier->bias[unit];
        for (int i = 0; i < EMBEDDING_SIZE; i++)
            sum += embedding[i] * classifier->kernel[i][unit];
        const float normalized = (sum - classifier->mean[unit]) /
                                     sqrtf(classifier->variance[unit] + EPSILON) *
                                     classifier->gamma[unit] +
                                 classifier->beta[unit];
        score += fmaxf(normalized, 0.0f) * classifier->output_kernel[unit];
    }
    return score;
}

float voicenet_score(VoiceNet *net, float features[FBANK_FRAMES][FBANK_BANDS])
{
    const Tensor input = {FBANK_FRAMES, FBANK_BANDS, 1, features[0]};
    Tensor current = {.values = net->activations[0]}, next = {.values = net->activations[1]};
    Tensor inner = {.values = net->activations[2]}, middle = {.values = net->activations[3]};
    Tensor shortcut = {.values = net->activations[4]};
    float *const patches = net->patches;
    convolve(&net->input, net->multiply, &input, 1, true, patches, &current);

    for (int stage = 0; stage < STAGE_COUNT; stage++) {
        for (int i = 0; i < BLOCK_COUNTS[stage]; i++) {
            const Block *block = &net->blocks[stage][i];
            const int stride = block_stride(stage, i);
            convolve(&block->narrow, net->multiply, &current, 1, true, patches, &inner);
            convolve(&block->spatial, net->multiply, &inner, stride, true, patches, &middle);
            convolve(&block->widen, net->multiply, &middle, 1, false, patches, &next);
            if (i == 0)
                convolve(&block->shortcut, net->multiply, &current, stride, false, patches,
                         &shortcut);
            add_and_rectify(&next, i == 0 ? &shortcut : &current);

            const Tensor previous = current;
            current = next;
            next = previous;
        }
    }

    pool_over_time(&current, net->pooled);
    float embedding[EMBEDDING_SIZE];
    for (int i = 0; i < EMBEDDING_SIZE; i++)
        embedding[i] =
            EMBEDDING_SCALE *
            (net->embedding_bias[i] + dot(net->embedding_weights[i], net->pooled, 2 * LAST_VALUES));
    return classify(&net->classifier, embedding);
}

/* ---- Loading ------------------------------------------------------------- */

/* Reads a convolution and merges the batch normalization that always follows it. */
static bool load_convolution(Convolution *conv, Bytes graph, const char *conv_name,
                             const char *norm_name, int inputs, int outputs, int kernel)
{
    static const float EPSILON = 1e-5f;
    *conv = (Convolution){.inputs = inputs, .outputs = outputs, .kernel = kernel};
    const size_t patch = patch_size(conv), count = (size_t)outputs;

    float *raw = malloc(count * patch * sizeof *raw); /* [output][input][band][frame] */
    float *norm = malloc(4 * count * sizeof *norm);
    conv->weights = calloc((size_t)group_count(conv) * LANES * patch, sizeof *conv->weights);
    conv->bias = malloc(count * sizeof *conv->bias);
    bool loaded = raw && norm && conv->weights && conv->bias;

    char name[64];
    snprintf(name, sizeof name, "%s.weight", conv_name);
    loaded = loaded && read_tensor(graph, name, raw, count * patch);
    static const char *const parts[] = {"weight", "bias", "running_mean", "running_var"};
    for (size_t i = 0; loaded && i < 4; i++) {
        snprintf(name, sizeof name, "%s.%s", norm_name, parts[i]);
        loaded = read_tensor(graph, name, norm + i * count, count);
    }

    for (int out = 0; loaded && out < outputs; out++) {
        const float *gamma = norm + out, *beta = gamma + count;
        const float *mean = beta + count, *variance = mean + count;
        const float scale = *gamma / sqrtf(*variance + EPSILON);
        conv->bias[out] = *beta - *mean * scale;

        float *group = conv->weights + (size_t)(out / LANES) * LANES * patch + out % LANES;
        for (int in = 0; in < inputs; in++)
            for (int band = 0; band < kernel; band++)
                for (int frame = 0; frame < kernel; frame++)
                    group[((frame * kernel + band) * inputs + in) * LANES] =
                        scale * raw[((out * inputs + in) * kernel + band) * kernel + frame];
    }
    free(raw);
    free(norm);
    return loaded;
}

static bool load_block(Block *block, Bytes graph, int stage, int index, int inputs, int width)
{
    const struct {
        Convolution *conv;
        const char *conv_name, *norm_name;
        int inputs, outputs, kernel;
    } parts[] = {
        {&block->narrow, "conv1", "bn1", inputs, width, 1},
        {&block->spatial, "conv2", "bn2", width, width, 3},
        {&block->widen, "conv3", "bn3", width, width * EXPANSION, 1},
        {&block->shortcut, "shortcut.0", "shortcut.1", inputs, width * EXPANSION, 1},
    };
    const int count = index == 0 ? 4 : 3;
    for (int i = 0; i < count; i++) {
        char conv_name[48], norm_name[48];
        snprintf(conv_name, sizeof conv_name, "layer%d.%d.%s", stage + 1, index,
                 parts[i].conv_name);
        snprintf(norm_name, sizeof norm_name, "layer%d.%d.%s", stage + 1, index,
                 parts[i].norm_name);
        if (!load_convolution(parts[i].conv, graph, conv_name, norm_name, parts[i].inputs,
                              parts[i].outputs, parts[i].kernel))
            return false;
    }
    return true;
}

static bool load_network(VoiceNet *net, const char *path)
{
    enum { MODEL_GRAPH = 7 };
    Bytes file = {NULL, 0};
    uint8_t *data = read_file(path, &file.size);
    if (!data)
        return false;
    file.data = data;
    const Bytes graph = find_field(file, MODEL_GRAPH);

    bool loaded = load_convolution(&net->input, graph, "conv1", "bn1", 1, FIRST_CHANNELS, 3) &&
                  read_tensor(graph, "embedding.weight", net->embedding_weights[0],
                              EMBEDDING_SIZE * 2 * LAST_VALUES) &&
                  read_tensor(graph, "embedding.bias", net->embedding_bias, EMBEDDING_SIZE);
    int channels = FIRST_CHANNELS;
    for (int stage = 0; loaded && stage < STAGE_COUNT; stage++) {
        const int width = FIRST_CHANNELS << stage;
        for (int i = 0; loaded && i < BLOCK_COUNTS[stage]; i++) {
            loaded = load_block(&net->blocks[stage][i], graph, stage, i, channels, width);
            channels = width * EXPANSION;
        }
    }
    free(data);
    return loaded;
}

/* The classifier comes in HDF5, a format far too complex to read for eight arrays.
 * They are stored uncompressed, so their position in this exact file is enough. */
static bool load_classifier(Classifier *classifier, const char *path)
{
    const struct {
        size_t offset, size;
        float *out;
    } arrays[] = {
        {22576, sizeof classifier->kernel, classifier->kernel[0]},
        {546864, sizeof classifier->bias, classifier->bias},
        {10288, sizeof classifier->gamma, classifier->gamma},
        {14384, sizeof classifier->beta, classifier->beta},
        {16432, sizeof classifier->mean, classifier->mean},
        {18480, sizeof classifier->variance, classifier->variance},
        {551848, sizeof classifier->output_kernel, classifier->output_kernel},
        {555944, sizeof classifier->output_bias, &classifier->output_bias},
    };
    size_t size = 0;
    uint8_t *data = read_file(path, &size);
    bool loaded = data != NULL;
    for (size_t i = 0; loaded && i < sizeof arrays / sizeof *arrays; i++) {
        loaded = arrays[i].offset + arrays[i].size <= size;
        if (loaded)
            memcpy(arrays[i].out, data + arrays[i].offset, arrays[i].size);
    }
    free(data);
    return loaded;
}

VoiceNet *voicenet_load(const char *onnx_path, const char *classifier_path)
{
    VoiceNet *net = calloc(1, sizeof *net);
    if (!net)
        return NULL;
    net->multiply = best_multiply();
    if (!load_network(net, onnx_path) || !load_classifier(&net->classifier, classifier_path)) {
        voicenet_free(net);
        return NULL;
    }
    return net;
}

static void free_convolution(Convolution *conv)
{
    free(conv->weights);
    free(conv->bias);
}

void voicenet_free(VoiceNet *net)
{
    if (!net)
        return;
    free_convolution(&net->input);
    for (int stage = 0; stage < STAGE_COUNT; stage++) {
        for (int i = 0; i < BLOCK_COUNTS[stage]; i++) {
            Block *block = &net->blocks[stage][i];
            free_convolution(&block->narrow);
            free_convolution(&block->spatial);
            free_convolution(&block->widen);
            free_convolution(&block->shortcut);
        }
    }
    free(net);
}
