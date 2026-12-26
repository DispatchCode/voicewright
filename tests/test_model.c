/* SPDX-License-Identifier: GPL-2.0-only */
/* The parts of the voice model that can be checked without downloading it. */
#include "model/fbank.h"
#include "model/platform.h"
#include "model/sha256.h"
#include "model/voice_model.h"
#include "test_support.h"

#include <stdlib.h>
#include <string.h>

/* ---- Files --------------------------------------------------------------- */

static bool hash_matches(const char *content, size_t length, const char *hash)
{
    static const char NAME[] = "test_model_hash.tmp";
    FILE *file = fopen(NAME, "wb");
    if (!file)
        return false;
    fwrite(content, 1, length, file);
    fclose(file);
    const bool matches = sha256_file_matches(NAME, hash);
    remove(NAME);
    return matches;
}

/* Examples published with the standard. */
static void test_sha256(void)
{
    static const char two_blocks[] = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    check_near(
        "sha256, one block",
        hash_matches("abc", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"),
        1, 0);
    check_near("sha256, two blocks",
               hash_matches(two_blocks, sizeof two_blocks - 1,
                            "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"),
               1, 0);
    check_near(
        "sha256, changed content",
        hash_matches("abd", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"),
        0, 0);
}

/* A file of the right size but with the wrong content must never be used, and must stay
 * deletable. */
static void test_damaged_files(void)
{
    static const char *const names[] = {"final.onnx", "interspeech2023_all.hdf5"};
    static const long sizes[] = {60669003, 1642344};
    platform_make_folder("test_model_data");
    platform_make_folder("test_model_data/voice-model");
    for (int i = 0; i < 2; i++) {
        char path[80];
        snprintf(path, sizeof path, "test_model_data/voice-model/%s", names[i]);
        FILE *file = fopen(path, "wb");
        if (file) {
            fseek(file, sizes[i] - 1, SEEK_SET);
            fputc(0, file);
            fclose(file);
        }
    }

    VoiceModel *model = voice_model_open("test_model_data/");
    check_near("damaged model: found", voice_model_state(model), MODEL_LOADING, 0);
    while (voice_model_state(model) == MODEL_LOADING)
        voice_model_update(model);
    check_near("damaged model: not installed", voice_model_state(model), MODEL_DOWNLOADED, 0);
    check_near("damaged model: reported", voice_model_error(model)[0] != '\0', 1, 0);
    voice_model_uninstall(model); /* nothing to uninstall */
    voice_model_delete(model);
    check_near("damaged model: deleted", voice_model_state(model), MODEL_ABSENT, 0);
    voice_model_close(model);
    check_near("damaged model: nothing left behind", platform_remove_folder("test_model_data"), 1,
               0);
}

/* ---- Spectrogram --------------------------------------------------------- */

static void make_tone(float *samples, double hz, double amplitude)
{
    for (int i = 0; i < FBANK_SAMPLES; i++) /* silence for the first half */
        samples[i] = i < FBANK_SAMPLES / 2
                         ? 0.0f
                         : (float)(amplitude * sin(2.0 * PI * hz * i / FBANK_SAMPLE_RATE));
}

static int loudest_band(const float frame[FBANK_BANDS])
{
    int loudest = 0;
    for (int band = 1; band < FBANK_BANDS; band++)
        if (frame[band] > frame[loudest])
            loudest = band;
    return loudest;
}

static void test_spectrogram(void)
{
    static float samples[FBANK_SAMPLES], quiet[FBANK_FRAMES][FBANK_BANDS],
        loud[FBANK_FRAMES][FBANK_BANDS];
    /* 64 bands from 20 to 7600 Hz: 1000 Hz falls at 21.8, counting from 0. */
    make_tone(samples, 1000.0, 0.1);
    fbank_compute(samples, quiet);
    check_near("spectrogram: band of 1000 Hz", loudest_band(quiet[FBANK_FRAMES - 1]), 22, 0);
    make_tone(samples, 1000.0, 0.2);
    fbank_compute(samples, loud);
    /* Twice as loud is ln 4 more, of which the average takes away half. */
    check_near("spectrogram: change of level",
               loud[FBANK_FRAMES - 1][22] - quiet[FBANK_FRAMES - 1][22], log(4.0) / 2.0, 0.02);
}

int main(void)
{
    test_sha256();
    test_damaged_files();
    test_spectrogram();
    return check_report();
}
