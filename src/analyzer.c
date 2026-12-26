/* SPDX-License-Identifier: GPL-2.0-only */

#include "analyzer.h"

#include "resonance.h"

#include <math.h>
#include <stdbool.h>
#include <string.h>

/* Silence is judged against the recent loudness, so the analysis does not depend
 * on microphone gain, and against the background, so that a steady hum does not
 * pass for a voice in the pauses. Changes are per measurement, that is, per 10 ms. */
static const float SILENCE_BELOW_PEAK_DB = 28.0f;
static const float VOICE_ABOVE_BACKGROUND_DB = 6.0f;
static const float PEAK_DECAY_DB = 0.10f;
static const float BACKGROUND_RISE_DB = 0.01f;
static const float LOUDEST_BACKGROUND_DB = -35.0f;
static const float QUIETEST_DB = -85.0f;

/* ---- Median filter ------------------------------------------------------- */

static float median_push(MedianFilter *filter, float value)
{
    filter->values[filter->next] = value;
    filter->next = (filter->next + 1) % ANALYZER_SMOOTHING;
    if (filter->count < ANALYZER_SMOOTHING)
        filter->count++;

    /* Insertion sort: simplest and fastest for 5 elements. */
    float sorted[ANALYZER_SMOOTHING];
    for (int i = 0; i < filter->count; i++) {
        int slot = i;
        for (; slot > 0 && sorted[slot - 1] > filter->values[i]; slot--)
            sorted[slot] = sorted[slot - 1];
        sorted[slot] = filter->values[i];
    }
    return sorted[filter->count / 2];
}

/* ---- Analysis ------------------------------------------------------------ */

static void reset_smoothing(Analyzer *analyzer)
{
    memset(&analyzer->f0, 0, sizeof analyzer->f0);
    memset(analyzer->formants, 0, sizeof analyzer->formants);
}

static bool is_silence(Analyzer *analyzer, float level_db)
{
    analyzer->peak_db = fmaxf(level_db, analyzer->peak_db - PEAK_DECAY_DB);
    analyzer->background_db =
        fmaxf(fminf(level_db, analyzer->background_db + BACKGROUND_RISE_DB), QUIETEST_DB);

    return level_db < analyzer->peak_db - SILENCE_BELOW_PEAK_DB ||
           level_db < analyzer->background_db + VOICE_ABOVE_BACKGROUND_DB;
}

static Measurement measure_frame(Analyzer *analyzer)
{
    Measurement result = {.level_db = dsp_level_db(analyzer->frame)};
    const float f0 = is_silence(analyzer, result.level_db)
                         ? 0.0f
                         : dsp_pitch(analyzer->frame, analyzer->previous_f0);
    analyzer->previous_f0 = f0;

    if (f0 == 0.0f) {
        reset_smoothing(analyzer); /* do not mix separate words */
        return result;
    }

    float formants[DSP_FORMANT_COUNT];
    dsp_formants(analyzer->frame, formants);

    result.f0 = median_push(&analyzer->f0, f0);
    for (int i = 0; i < DSP_FORMANT_COUNT; i++)
        if (formants[i] > 0.0f)
            result.formants[i] = median_push(&analyzer->formants[i], formants[i]);
    result.tract_cm = resonance_tract(result.formants);
    result.has_weight =
        result.tract_cm > 0.0f && dsp_weight_is_measurable(result.f0, result.formants);
    if (result.has_weight)
        result.weight_db = dsp_weight(analyzer->frame, result.f0, result.formants);
    return result;
}

void analyzer_reset(Analyzer *analyzer)
{
    analyzer->filled = 0;
    analyzer->previous_f0 = 0.0f;
    analyzer->peak_db = QUIETEST_DB;
    analyzer->background_db = LOUDEST_BACKGROUND_DB;
    reset_smoothing(analyzer);
}

void analyzer_feed(Analyzer *analyzer, const float *samples, size_t count, Session *session)
{
    while (count > 0) {
        const size_t space = DSP_FRAME_SIZE - analyzer->filled;
        const size_t chunk = count < space ? count : space;
        memcpy(analyzer->frame + analyzer->filled, samples, chunk * sizeof *samples);
        analyzer->filled += chunk;
        samples += chunk;
        count -= chunk;

        if (analyzer->filled == DSP_FRAME_SIZE) {
            const Measurement measurement = measure_frame(analyzer);
            session_add(session, &measurement);

            analyzer->filled = DSP_FRAME_SIZE - DSP_HOP_SIZE;
            memmove(analyzer->frame, analyzer->frame + DSP_HOP_SIZE,
                    analyzer->filled * sizeof *analyzer->frame);
        }
    }
}
