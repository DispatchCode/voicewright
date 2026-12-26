/* SPDX-License-Identifier: GPL-2.0-only */

#include "panel.h"

#include "draw.h"
#include "profile.h"

#include "raymath.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>

static const double HOLD_S = 0.4;      /* values fade after this much silence */
static const double LOOKBACK_S = 10.0; /* and disappear after this much */

/* ---- Side panel ---------------------------------------------------------- */

static const char *note_name(float frequency)
{
    static const char *const names[] = {"C",  "C#", "D",  "D#", "E",  "F",
                                        "F#", "G",  "G#", "A",  "A#", "B"};
    const int midi = (int)lroundf(69.0f + 12.0f * log2f(frequency / 440.0f));
    return TextFormat("%s%d", names[midi % 12], midi / 12 - 1);
}

/* Latest voiced measurement, or NULL; *recent tells whether it is still current. */
static const Measurement *last_voiced(const Session *session, bool *recent)
{
    *recent = false;
    for (size_t i = session->count; i > 0 && session_time_at(session->count - i) < LOOKBACK_S;
         i--) {
        if (session->items[i - 1].f0 > 0.0f) {
            *recent = session_time_at(session->count - i) < HOLD_S;
            return &session->items[i - 1];
        }
    }
    return NULL;
}

static const char *format_hz(float value)
{
    return value > 0.0f ? TextFormat("%.0f Hz", value) : EN_DASH;
}

/* The draw_* functions of the panel return the y where the next one starts. */
static float draw_row(Rectangle panel, float y, const char *label, const char *value, Color color)
{
    draw_text(FONT_SMALL, label, panel.x + px(16), y + px(2), COLOR_TEXT_DIM);
    draw_text_right(FONT_MEDIUM, value, panel.x + panel.width - px(16), y, color);
    return y + px(27);
}

static float draw_heading(Rectangle panel, float y, const char *title)
{
    DrawRectangleRec((Rectangle){panel.x + px(16), y + px(6), panel.width - px(32), 1}, COLOR_GRID);
    draw_text(FONT_SMALL, title, panel.x + px(16), y + px(18), COLOR_TEXT);
    return y + px(44);
}

static float draw_current_pitch(Rectangle panel, float y, const Measurement *current, bool recent,
                                const TargetRange *target)
{
    const float x = panel.x + px(16);
    if (!current) {
        draw_text(FONT_LARGE, EN_DASH, x, y, COLOR_TEXT_DIM);
        draw_text(FONT_SMALL, "Speak to start", x, y + px(60), COLOR_TEXT_DIM);
        return y + px(84);
    }

    const bool on_target = current->f0 >= target->low && current->f0 <= target->high;
    const char *status = on_target                   ? "on target"
                         : current->f0 < target->low ? "below target"
                                                     : "above target";
    const Color color = !recent ? COLOR_TEXT_DIM : on_target ? COLOR_F0 : COLOR_TEXT;

    const char *number = TextFormat("%.0f", current->f0);
    draw_text(FONT_LARGE, number, x, y, color);
    draw_text(FONT_MEDIUM, "Hz", x + text_width(FONT_LARGE, number) + px(6), y + px(28),
              COLOR_TEXT_DIM);
    draw_text(FONT_SMALL, TextFormat("%s, %s", note_name(current->f0), status), x, y + px(60),
              COLOR_TEXT_DIM);
    return y + px(84);
}

static float draw_level_meter(Rectangle panel, float y, const Session *session)
{
    static const float min_db = -60.0f;
    const float level = session->count ? session->items[session->count - 1].level_db : min_db;
    const Rectangle track = {panel.x + px(16), y, panel.width - px(32), px(6)};
    Rectangle fill = track;
    fill.width *= Clamp(1.0f - level / min_db, 0.0f, 1.0f);

    DrawRectangleRec(track, COLOR_GRID);
    DrawRectangleRec(fill, COLOR_TEXT_DIM);
    return y + px(14);
}

/* The value, followed by its difference from the reference if there is one, or by
 * an almost-equal sign when that is within normal variation. */
static const char *format_compared(const char *format, float value, float reference, float margin)
{
    if (value <= 0.0f)
        return EN_DASH;
    const char *text = TextFormat(format, value);
    if (reference <= 0.0f)
        return text;

    const float change = value - reference;
    if (fabsf(change) < margin)
        return TextFormat("%s  \u2248 ref.", text);
    return TextFormat(margin < 1.0f ? "%s  %+.1f" : "%s  %+.0f", text, change);
}

static float draw_session(Rectangle panel, float y, const Session *session,
                          const Reference *reference)
{
    const Histogram *f0 = &session->f0;
    const char *range = TextFormat("%.0f" EN_DASH "%.0f", histogram_percentile(f0, 0.05f),
                                   histogram_percentile(f0, 0.95f));

    y = draw_heading(panel, y, "Session");
    y = draw_row(
        panel, y, "Median F0",
        format_compared("%.0f Hz", histogram_median(f0), reference->f0, REFERENCE_F0_MARGIN_HZ),
        COLOR_TEXT);
    y = draw_row(panel, y, "Range 5" EN_DASH "95%", f0->total ? range : EN_DASH, COLOR_TEXT);
    return draw_row(panel, y, "Resonance",
                    format_compared("%.1f cm", histogram_median(&session->tract_cm),
                                    reference->tract_cm, REFERENCE_TRACT_MARGIN_CM),
                    COLOR_TEXT);
}

static float draw_target_summary(Rectangle panel, float y, const Session *session,
                                 const TargetRange *target)
{
    const float share = histogram_fraction_between(&session->f0, target->low, target->high);

    y = draw_heading(panel, y, "F0 target");
    y = draw_row(panel, y, "Range", TextFormat("%.0f" EN_DASH "%.0f Hz", target->low, target->high),
                 COLOR_TEXT);
    return draw_row(panel, y, "Time in range",
                    session->f0.total ? TextFormat("%.0f%%", 100.0f * share) : EN_DASH, COLOR_F0);
}

static float draw_drift_summary(Rectangle panel, float y, const Drift *drift)
{
    static const char *const part_names[PART_COUNT] = {"start", "middle", "end"};
    const unsigned pitch = drift->count_by_kind[DRIFT_PITCH];
    const unsigned resonance = drift->count_by_kind[DRIFT_RESONANCE];
    PhrasePart part;
    float first, last;

    y = draw_heading(panel, y, "Drifts");
    y = draw_row(panel, y, "Pitch",
                 pitch && drift_weakest_part(drift, &part)
                     ? TextFormat("%u, mostly phrase %s", pitch, part_names[part])
                     : TextFormat("%u", pitch),
                 pitch ? COLOR_DRIFTS[DRIFT_PITCH] : COLOR_TEXT);
    y = draw_row(panel, y, "Resonance", TextFormat("%u", resonance),
                 resonance ? COLOR_DRIFTS[DRIFT_RESONANCE] : COLOR_TEXT);
    return draw_row(panel, y, "Below range, first" EN_DASH "last min",
                    drift_trend(drift, &first, &last)
                        ? TextFormat("%.0f" EN_DASH "%.0f%%", 100.0f * first, 100.0f * last)
                        : EN_DASH,
                    COLOR_TEXT);
}

/* Everything in the panel; returns the y where it ends. */
static float draw_content(Rectangle panel, float y, const UiView *view)
{
    bool recent;
    const Session *session = view->session;
    const Measurement *current = last_voiced(session, &recent);

    y = draw_current_pitch(panel, y + px(12), current, recent, view->target);
    y = draw_level_meter(panel, y, session);
    for (int k = 0; k < DSP_FORMANT_COUNT; k++)
        y = draw_row(panel, y, TextFormat("F%d", k + 1),
                     format_hz(current ? current->formants[k] : 0.0f),
                     recent ? COLOR_FORMANTS[k] : COLOR_TEXT_DIM);
    y = draw_session(panel, y, session, view->reference);
    y = draw_target_summary(panel, y, session, view->target);
    return draw_drift_summary(panel, y, view->drift) + px(6);
}

/* With large text or a low window the content may not fit: the wheel scrolls it. */
void panel_draw(Rectangle panel, const UiView *view)
{
    static float hidden = 0.0f; /* above the top edge */

    draw_card(panel);
    const float top = panel.y - hidden;
    const float content_height = draw_content(panel, top, view) - top;

    if (CheckCollisionPointRec(GetMousePosition(), panel))
        hidden -= GetMouseWheelMove() * px(40);
    hidden = Clamp(hidden, 0.0f, fmaxf(content_height - panel.height, 0.0f));

    if (content_height > panel.height) {
        const float visible = panel.height / content_height;
        DrawRectangleRec((Rectangle){panel.x + panel.width - px(5), panel.y + hidden * visible,
                                     px(3), panel.height * visible},
                         COLOR_GRID_STRONG);
    }
}

/* ---- Acoustic profile ---------------------------------------------------- */

typedef struct {
    const char *title, *low_label, *high_label;
    char value[16];                   /* of the whole session */
    float session, recent;            /* positions on the scale, 0..1 */
    bool session_ready, recent_ready; /* false when there is not enough voice */
    bool has_averages;                /* and so an ambiguous zone */
} Gauge;

/* The scale goes well past the two averages: half of all voices are beyond them, and
 * must see their changes too. */
static float scale_position(float cue_position)
{
    static const float MARGIN = 0.75f;
    return Clamp((cue_position + MARGIN) / (1.0f + 2.0f * MARGIN), 0.0f, 1.0f);
}

static void draw_mark(Rectangle track, float position, float width, float overhang, Color color)
{
    DrawRectangleRec((Rectangle){track.x + position * (track.width - width), track.y - overhang,
                                 width, track.height + 2 * overhang},
                     color);
}

static void draw_gauge(Rectangle bounds, const Gauge *gauge)
{
    const float right = bounds.x + bounds.width;
    const Rectangle track = {bounds.x, bounds.y + px(26), bounds.width, bounds.height - px(48)};
    const float label_y = track.y + track.height + px(8);

    draw_text(FONT_SMALL, gauge->title, bounds.x, bounds.y, COLOR_TEXT_DIM);
    draw_text_right(FONT_SMALL, gauge->session_ready ? gauge->value : EN_DASH, right, bounds.y,
                    COLOR_TEXT);
    draw_text(FONT_SMALL, gauge->low_label, bounds.x, label_y, COLOR_TEXT_DIM);
    draw_text_right(FONT_SMALL, gauge->high_label, right, label_y, COLOR_TEXT_DIM);

    DrawRectangleRec(track, COLOR_GRID);
    if (gauge->has_averages) {
        const float from = scale_position(PROFILE_AMBIGUOUS_FROM) * track.width;
        const float to = scale_position(PROFILE_AMBIGUOUS_TO) * track.width;
        DrawRectangleRec((Rectangle){track.x + from, track.y, to - from, track.height},
                         COLOR_GRID_STRONG);
        draw_mark(track, scale_position(0.0f), px(1), px(3), COLOR_TEXT_DIM);
        draw_mark(track, scale_position(1.0f), px(1), px(3), COLOR_TEXT_DIM);
    }
    if (gauge->recent_ready)
        draw_mark(track, gauge->recent, px(8), px(4), COLOR_F0);
    if (gauge->session_ready)
        draw_mark(track, gauge->session, px(2), px(6), COLOR_TEXT);
}

static float weight_position(float weight_db)
{
    static const float HEAVY_DB = -8.0f, LIGHT_DB = 14.0f; /* ends of the scale */
    return Clamp((weight_db - HEAVY_DB) / (LIGHT_DB - HEAVY_DB), 0.0f, 1.0f);
}

enum { GAUGE_COUNT = 4 };

static void fill_gauges(Gauge gauges[GAUGE_COUNT], const Session *session, const Profile *profile)
{
    enum { MIN_WEIGHT_MEASUREMENTS = 200 };
    const RecentVoice recent = session_recent(session);
    const float recent_score = session_recent_score(session);
    const float weight = histogram_median(&session->weight_db);
    const bool has_recent = recent.tract_cm > 0.0f;

    gauges[0] = (Gauge){.title = "Pitch",
                        .low_label = "low",
                        .high_label = "high",
                        .session = scale_position(profile->pitch.position),
                        .recent = scale_position(profile_pitch(recent.f0).position),
                        .session_ready = profile->ready,
                        .recent_ready = has_recent,
                        .has_averages = true};
    gauges[1] = (Gauge){.title = "Resonance",
                        .low_label = "large",
                        .high_label = "small",
                        .session = scale_position(profile->resonance.position),
                        .recent = scale_position(profile_resonance(recent.tract_cm).position),
                        .session_ready = profile->ready,
                        .recent_ready = has_recent,
                        .has_averages = true};
    gauges[2] = (Gauge){.title = "Weight",
                        .low_label = "heavy",
                        .high_label = "light",
                        .session = weight_position(weight),
                        .recent = weight_position(recent.weight_db),
                        .session_ready = session->weight_db.total >= MIN_WEIGHT_MEASUREMENTS,
                        .recent_ready = recent.has_weight};
    gauges[3] = (Gauge){.title = "Voice model",
                        .low_label = "masculine",
                        .high_label = "feminine",
                        .session = scale_position(profile->model.position),
                        .recent = scale_position(profile_model(recent_score).position),
                        .session_ready = profile->model_ready,
                        .recent_ready = profile->model_ready,
                        .has_averages = true};
    snprintf(gauges[0].value, sizeof gauges[0].value, "%.0f Hz", profile->pitch.value);
    snprintf(gauges[1].value, sizeof gauges[1].value, "%.1f cm", profile->resonance.value);
    snprintf(gauges[2].value, sizeof gauges[2].value, "%.1f dB", weight);
    snprintf(gauges[3].value, sizeof gauges[3].value, "%+.1f", profile->model.value);
}

static void draw_profile_header(Rectangle card, const Profile *profile)
{
    static const char TITLE[] = "Acoustic profile";
    static const char LEGEND[] = "block: last 4 s of voice, line: session";
    const float x = card.x + px(14), y = card.y + px(10), right = card.x + card.width - px(14);
    const bool agree = profile->pitch.zone == profile->resonance.zone;
    const char *summary = profile->ready
                              ? TextFormat("pitch %s, resonance %s", zone_name(profile->pitch.zone),
                                           zone_name(profile->resonance.zone))
                              : "At least 8 seconds of voice needed";

    draw_text(FONT_SMALL, TITLE, x, y, COLOR_TEXT);
    draw_text_right(FONT_SMALL, summary, right, y,
                    profile->ready && agree ? COLOR_F0 : COLOR_TEXT_DIM);

    const float legend_x = x + text_width(FONT_SMALL, TITLE) + px(16);
    const float legend_end = legend_x + text_width(FONT_SMALL, LEGEND) + px(16);
    if (legend_end < right - text_width(FONT_SMALL, summary))
        draw_text(FONT_SMALL, LEGEND, legend_x, y, COLOR_TEXT_DIM);
}

void panel_draw_profile(Rectangle card, const Session *session, bool with_model)
{
    const Profile profile = profile_compute(session);
    Gauge gauges[GAUGE_COUNT];
    fill_gauges(gauges, session, &profile);

    const int shown = with_model ? GAUGE_COUNT : GAUGE_COUNT - 1;
    const float padding = px(14), gap = px(28);
    const float width = (card.width - 2 * padding - (float)(shown - 1) * gap) / (float)shown;

    draw_card(card);
    draw_profile_header(card, &profile);
    for (int i = 0; i < shown; i++) {
        const Rectangle bounds = {card.x + padding + (float)i * (width + gap), card.y + px(42),
                                  width, card.height - px(58)};
        draw_gauge(bounds, &gauges[i]);
    }
}
