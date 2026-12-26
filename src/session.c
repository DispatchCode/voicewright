/* SPDX-License-Identifier: GPL-2.0-only */

#include "session.h"

#include <stdlib.h>
#include <string.h>

static const float F0_BIN_HZ = 1.0f;
static const float FORMANT_BIN_HZ = 10.0f;
static const float WEIGHT_MIN_DB = -30.0f, WEIGHT_BIN_DB = 0.1f;
static const float SCORE_MIN = -15.0f, SCORE_BIN = 0.05f;

/* ---- Histogram ----------------------------------------------------------- */

static int histogram_bin(const Histogram *histogram, float value)
{
    const int bin = (int)((value - histogram->origin) / histogram->bin_width);
    if (bin < 0)
        return 0;
    return bin < HISTOGRAM_BINS ? bin : HISTOGRAM_BINS - 1;
}

void histogram_reset(Histogram *histogram, float origin, float bin_width)
{
    memset(histogram, 0, sizeof *histogram);
    histogram->origin = origin;
    histogram->bin_width = bin_width;
}

void histogram_add(Histogram *histogram, float value)
{
    histogram->bins[histogram_bin(histogram, value)]++;
    histogram->total++;
}

float histogram_percentile(const Histogram *histogram, float fraction)
{
    if (histogram->total == 0)
        return 0.0f;

    const float wanted = fraction * (float)histogram->total;
    unsigned seen = 0;
    int bin = 0;
    for (; bin < HISTOGRAM_BINS - 1; bin++) {
        seen += histogram->bins[bin];
        if ((float)seen >= wanted && seen > 0)
            break;
    }
    return histogram->origin + ((float)bin + 0.5f) * histogram->bin_width;
}

float histogram_median(const Histogram *histogram)
{
    return histogram_percentile(histogram, 0.5f);
}

float histogram_fraction_between(const Histogram *histogram, float low, float high)
{
    if (histogram->total == 0)
        return 0.0f;

    unsigned inside = 0;
    const int last = histogram_bin(histogram, high);
    for (int bin = histogram_bin(histogram, low); bin <= last; bin++)
        inside += histogram->bins[bin];
    return (float)inside / (float)histogram->total;
}

/* ---- Session ------------------------------------------------------------- */

void session_init(Session *session)
{
    session->items = NULL;
    session->capacity = 0;
    session_clear(session);
}

void session_free(Session *session)
{
    free(session->items);
    session_init(session);
}

static void reset_voice_histograms(Histogram *f0, Histogram *tract_cm, Histogram *weight_db)
{
    histogram_reset(f0, 0.0f, F0_BIN_HZ);
    histogram_reset(tract_cm, 0.0f, TRACT_BIN_CM);
    histogram_reset(weight_db, WEIGHT_MIN_DB, WEIGHT_BIN_DB);
}

void session_clear(Session *session)
{
    session->count = 0;
    reset_voice_histograms(&session->f0, &session->tract_cm, &session->weight_db);
    for (int i = 0; i < DSP_FORMANT_COUNT; i++)
        histogram_reset(&session->formants[i], 0.0f, FORMANT_BIN_HZ);
    histogram_reset(&session->model_score, SCORE_MIN, SCORE_BIN);
}

static bool session_reserve_one(Session *session)
{
    if (session->count < session->capacity)
        return true;

    const size_t capacity = session->capacity ? session->capacity * 2 : 4096;
    Measurement *items = realloc(session->items, capacity * sizeof *items);
    if (!items)
        return false;
    session->items = items;
    session->capacity = capacity;
    return true;
}

bool session_add(Session *session, const Measurement *measurement)
{
    if (!session_reserve_one(session))
        return false;
    session->items[session->count++] = *measurement;

    if (measurement->f0 <= 0.0f)
        return true;
    histogram_add(&session->f0, measurement->f0);
    if (measurement->tract_cm > 0.0f)
        histogram_add(&session->tract_cm, measurement->tract_cm);
    if (measurement->has_weight)
        histogram_add(&session->weight_db, measurement->weight_db);
    for (int i = 0; i < DSP_FORMANT_COUNT; i++)
        if (measurement->formants[i] > 0.0f)
            histogram_add(&session->formants[i], measurement->formants[i]);
    return true;
}

RecentVoice session_recent(const Session *session)
{
    enum { WINDOW = 400, ENOUGH = 100 }; /* measurements: 4 seconds and 1 second */
    Histogram f0, tract_cm, weight_db;
    reset_voice_histograms(&f0, &tract_cm, &weight_db);
    for (size_t i = session->count; i > 0 && tract_cm.total < WINDOW; i--) {
        const Measurement *m = &session->items[i - 1];
        if (m->tract_cm <= 0.0f)
            continue;
        histogram_add(&f0, m->f0);
        histogram_add(&tract_cm, m->tract_cm);
        if (m->has_weight)
            histogram_add(&weight_db, m->weight_db);
    }

    if (tract_cm.total < ENOUGH)
        return (RecentVoice){0};
    return (RecentVoice){.f0 = histogram_median(&f0),
                         .tract_cm = histogram_median(&tract_cm),
                         .weight_db = histogram_median(&weight_db),
                         .has_weight = weight_db.total >= ENOUGH / 2};
}

void session_add_score(Session *session, float score)
{
    session->recent_scores[session->model_score.total % SESSION_RECENT_SCORES] = score;
    histogram_add(&session->model_score, score);
}

float session_recent_score(const Session *session)
{
    if (session->model_score.total < SESSION_RECENT_SCORES)
        return 0.0f;
    float sum = 0.0f;
    for (int i = 0; i < SESSION_RECENT_SCORES; i++)
        sum += session->recent_scores[i];
    return sum / SESSION_RECENT_SCORES;
}

float session_recent_voice(const Session *session, size_t count)
{
    if (count == 0 || count > session->count)
        return 0.0f;
    size_t voiced = 0;
    for (size_t i = session->count - count; i < session->count; i++)
        voiced += session->items[i].f0 > 0.0f;
    return (float)voiced / (float)count;
}

double session_time_at(size_t index)
{
    return (double)index * DSP_HOP_SIZE / DSP_SAMPLE_RATE;
}

void session_write_csv(const Session *session, FILE *out)
{
    fputs("time_s,level_db,f0_hz,f1_hz,f2_hz,f3_hz,tract_cm,weight_db\n", out);
    for (size_t i = 0; i < session->count; i++) {
        const Measurement *m = &session->items[i];
        fprintf(out, "%.2f,%.1f,%.1f,%.0f,%.0f,%.0f,%.2f,", session_time_at(i), m->level_db, m->f0,
                m->formants[0], m->formants[1], m->formants[2], m->tract_cm);
        if (m->has_weight) /* otherwise empty: 0 is a valid weight */
            fprintf(out, "%.1f", m->weight_db);
        fputc('\n', out);
    }
}
