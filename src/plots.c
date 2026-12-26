/* SPDX-License-Identifier: GPL-2.0-only */

#include "plots.h"

#include "draw.h"
#include "model_tab.h"
#include "profile.h"
#include "trend.h"

#include "raymath.h"

#include <math.h>
#include <stddef.h>

enum { AXIS_WIDTH = 48 };

static const double TIME_SPAN_S = 10.0;      /* time span shown by the plots */
static const float MAX_F0_JUMP = 1.2f;       /* larger ratios break the line */
static const float TARGET_MIN_WIDTH = 10.0f; /* Hz */

typedef enum { VIEW_MAP, VIEW_FORMANTS, VIEW_HISTORY, VIEW_MODEL, VIEW_COUNT } LowerView;
typedef enum { DRAG_NONE, DRAG_LOW, DRAG_HIGH } DragHandle;

/* ---- Axes and frames ----------------------------------------------------- */

typedef struct {
    float min, max; /* min is at the bottom, even when it is the larger value */
    bool logarithmic;
    const int *ticks;
    int tick_count;
} Axis;

typedef struct {
    Rectangle area;
    Axis axis; /* the vertical one */
} Plot;

/* From 0 (bottom or left edge) to 1, clamped. */
static float axis_position(const Axis *axis, float value)
{
    const float position = axis->logarithmic ? logf(value / axis->min) / logf(axis->max / axis->min)
                                             : (value - axis->min) / (axis->max - axis->min);
    return Clamp(position, 0.0f, 1.0f);
}

static float axis_value(const Axis *axis, float position)
{
    return axis->logarithmic ? axis->min * powf(axis->max / axis->min, position)
                             : axis->min + position * (axis->max - axis->min);
}

static float plot_y(const Plot *plot, float value)
{
    return plot->area.y + plot->area.height * (1.0f - axis_position(&plot->axis, value));
}

static float plot_value(const Plot *plot, float y)
{
    const float position = Clamp(1.0f - (y - plot->area.y) / plot->area.height, 0.0f, 1.0f);
    return axis_value(&plot->axis, position);
}

static bool plot_contains(const Plot *plot, float value)
{
    return value >= plot->axis.min && value <= plot->axis.max;
}

/* The present sits on the right edge; the past scrolls left. */
static float plot_x_at(const Plot *plot, double age_s)
{
    return plot->area.x + plot->area.width * (float)(1.0 - age_s / TIME_SPAN_S);
}

static float plot_x(const Plot *plot, const Session *session, size_t index)
{
    return plot_x_at(plot, session_time_at(session->count - 1 - index));
}

static size_t first_visible(const Session *session)
{
    const size_t visible = (size_t)(TIME_SPAN_S / session_time_at(1));
    return session->count > visible ? session->count - visible : 0;
}

/* Frame and grid; returns the plot with its usable area. */
static Plot begin_plot(Rectangle card, Axis axis, float bottom_margin)
{
    draw_card(card);

    const float top = px(40), bottom = px(bottom_margin), right = px(14);
    const Plot plot = {
        .area = {card.x + px(AXIS_WIDTH), card.y + top, card.width - px(AXIS_WIDTH) - right,
                 card.height - top - bottom},
        .axis = axis,
    };

    float last_label_y = INFINITY;
    for (int i = 0; i < axis.tick_count; i++) {
        const float y = roundf(plot_y(&plot, (float)axis.ticks[i]));
        DrawRectangleRec((Rectangle){plot.area.x, y, plot.area.width, 1}, COLOR_GRID);
        if (fabsf(last_label_y - y) < px(14)) /* no room in a low plot */
            continue;
        draw_text_right(FONT_SMALL, TextFormat("%d", axis.ticks[i]), plot.area.x - px(8), y - px(7),
                        COLOR_TEXT_DIM);
        last_label_y = y;
    }
    return plot;
}

static double elapsed_time(const Session *session)
{
    return session->count > 0 ? session_time_at(session->count - 1) : 0.0;
}

/* Vertical lines tied to the session time, so they scroll together with the voice:
 * a faint one every 0.2 seconds, a stronger one with its time every second. */
static void draw_time_grid(const Plot *plot, const Session *session)
{
    enum { LINES_PER_SECOND = 5 };
    const Rectangle area = plot->area;
    const double now = elapsed_time(session);
    const int last = (int)(now * LINES_PER_SECOND);
    const int count = (int)TIME_SPAN_S * LINES_PER_SECOND;

    for (int line = last; line > last - count; line--) {
        const bool whole_second = line % LINES_PER_SECOND == 0;
        const float x = roundf(plot_x_at(plot, now - (double)line / LINES_PER_SECOND));
        DrawRectangleRec((Rectangle){x, area.y, 1, area.height},
                         whole_second ? COLOR_GRID_STRONG : Fade(COLOR_GRID, 0.6f));
        if (!whole_second || line < 0)
            continue;

        const int seconds = line / LINES_PER_SECOND;
        const char *label = TextFormat("%d:%02d", seconds / 60, seconds % 60);
        const float label_x = x - text_width(FONT_SMALL, label) / 2;
        if (label_x >= area.x)
            draw_text(FONT_SMALL, label, label_x, area.y + area.height + px(5), COLOR_TEXT_DIM);
    }
}

/* Length of the session so far. It stops during a pause. */
static void draw_clock(const Plot *plot, const Session *session)
{
    const int tenths = (int)(elapsed_time(session) * 10.0);
    draw_text_right(FONT_CLOCK,
                    TextFormat("%d:%02d.%d", tenths / 600, tenths / 10 % 60, tenths % 10),
                    plot->area.x + plot->area.width - px(8), plot->area.y + px(4), COLOR_TEXT_DIM);
}

/* The edges of the target range can be dragged with the mouse. */
static void update_target(const Plot *plot, TargetRange *target)
{
    static DragHandle drag = DRAG_NONE;

    const Vector2 mouse = GetMousePosition();
    const float low_distance = fabsf(mouse.y - plot_y(plot, target->low));
    const float high_distance = fabsf(mouse.y - plot_y(plot, target->high));
    const bool near_edge =
        CheckCollisionPointRec(mouse, plot->area) && fminf(low_distance, high_distance) < px(8);

    if (near_edge && IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
        drag = low_distance < high_distance ? DRAG_LOW : DRAG_HIGH;
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT))
        drag = DRAG_NONE;

    const float value = roundf(plot_value(plot, mouse.y));
    if (drag == DRAG_LOW)
        target->low = fminf(value, target->high - TARGET_MIN_WIDTH);
    else if (drag == DRAG_HIGH)
        target->high = fmaxf(value, target->low + TARGET_MIN_WIDTH);

    if (near_edge || drag != DRAG_NONE)
        draw_request_cursor(MOUSE_CURSOR_RESIZE_NS);
}

static void draw_target(const Plot *plot, const TargetRange *target)
{
    const float top = plot_y(plot, target->high);
    const float bottom = plot_y(plot, target->low);
    const float x = plot->area.x, width = plot->area.width;

    DrawRectangleRec((Rectangle){x, top, width, bottom - top}, COLOR_TARGET_FILL);
    DrawRectangleRec((Rectangle){x, top, width, px(1)}, COLOR_TARGET_EDGE);
    DrawRectangleRec((Rectangle){x, bottom, width, px(1)}, COLOR_TARGET_EDGE);
}

/* Marks at the bottom of the plot, one row for each kind of drift. */
static void draw_drift_marks(const Plot *plot, const Session *session, const Drift *drift)
{
    const size_t first = first_visible(session);
    const float thickness = px(4);
    for (size_t i = 0; i < drift->event_count; i++) {
        const DriftEvent *event = &drift->events[i];
        if (event->last < first)
            continue;
        const float x = plot_x(plot, session, event->first > first ? event->first : first);
        const float width = plot_x(plot, session, event->last) - x;
        const float row = event->kind == DRIFT_PITCH ? 1.0f : 2.5f;
        const float y = plot->area.y + plot->area.height - thickness * row;
        DrawRectangleRec((Rectangle){x, y, fmaxf(width, thickness), thickness},
                         COLOR_DRIFTS[event->kind]);
    }
}

void plots_draw_f0(Rectangle card, const UiView *view)
{
    const Session *session = view->session;
    static const int ticks[] = {80, 100, 150, 200, 250, 300, 400, 500};
    const Axis axis = {80, 500, true, ticks, COUNT_OF(ticks)};
    const Plot plot = begin_plot(card, axis, 28);

    draw_time_grid(&plot, session);
    update_target(&plot, view->target);
    draw_target(&plot, view->target);

    for (size_t i = first_visible(session) + 1; i < session->count; i++) {
        const float previous = session->items[i - 1].f0, current = session->items[i].f0;
        if (!plot_contains(&plot, previous) || !plot_contains(&plot, current))
            continue;
        if (fmaxf(previous, current) > MAX_F0_JUMP * fminf(previous, current))
            continue;
        const Vector2 from = {plot_x(&plot, session, i - 1), plot_y(&plot, previous)};
        const Vector2 to = {plot_x(&plot, session, i), plot_y(&plot, current)};
        DrawLineEx(from, to, px(2.5f), COLOR_F0);
    }
    draw_drift_marks(&plot, session, view->drift);
    draw_clock(&plot, session);

    const float right = card.x + card.width - px(14), y = card.y + px(10);
    const float pitch_right = right - text_width(FONT_SMALL, "resonance large") - px(14);
    draw_text(FONT_SMALL, "Pitch, F0 (Hz)", card.x + px(14), y, COLOR_TEXT_DIM);
    draw_text_right(FONT_SMALL, "resonance large", right, y, COLOR_DRIFTS[DRIFT_RESONANCE]);
    draw_text_right(FONT_SMALL, "pitch low", pitch_right, y, COLOR_DRIFTS[DRIFT_PITCH]);
}

static void draw_formant_plot(Rectangle card, const Session *session)
{
    static const int ticks[] = {0, 1000, 2000, 3000, 4000};
    const Axis axis = {0, 4000, false, ticks, COUNT_OF(ticks)};
    const Plot plot = begin_plot(card, axis, 28);
    const float dot = px(3);

    draw_time_grid(&plot, session);
    for (size_t i = first_visible(session); i < session->count; i++) {
        const float x = plot_x(&plot, session, i);
        for (int k = 0; k < DSP_FORMANT_COUNT; k++) {
            const float value = session->items[i].formants[k];
            if (value > 0.0f && plot_contains(&plot, value))
                DrawRectangleRec((Rectangle){x - dot / 2, plot_y(&plot, value) - dot / 2, dot, dot},
                                 COLOR_FORMANTS[k]);
        }
    }

    float legend_x = card.x + card.width - px(14);
    for (int k = DSP_FORMANT_COUNT - 1; k >= 0; k--) {
        const char *label = TextFormat("F%d %.0f", k + 1, histogram_median(&session->formants[k]));
        draw_text_right(FONT_SMALL, label, legend_x, card.y + px(10), COLOR_FORMANTS[k]);
        legend_x -= text_width(FONT_SMALL, label) + px(14);
    }
}

/* ---- Pitch-resonance map ------------------------------------------------- */

typedef struct {
    float f0, tract_cm; /* f0 is 0 when there is not enough voice */
} VoicePoint;

/* Average of the last second: single values follow the phonemes, not the voice. */
static VoicePoint voice_point_at(const Session *session, size_t index)
{
    enum { WINDOW = 100, MIN_SAMPLES = 25 };
    const size_t first = index > WINDOW ? index - WINDOW : 0;
    float f0 = 0.0f, tract = 0.0f;
    int samples = 0;
    for (size_t i = first; i <= index; i++) {
        if (session->items[i].tract_cm > 0.0f) {
            f0 += session->items[i].f0;
            tract += session->items[i].tract_cm;
            samples++;
        }
    }
    if (samples < MIN_SAMPLES)
        return (VoicePoint){0.0f, 0.0f};
    return (VoicePoint){f0 / (float)samples, tract / (float)samples};
}

static const int MAP_F0_TICKS[] = {100, 150, 200, 250, 300};
static const Axis MAP_F0_AXIS = {90, 350, true, MAP_F0_TICKS, COUNT_OF(MAP_F0_TICKS)};

static float map_x(const Plot *plot, float f0)
{
    return plot->area.x + plot->area.width * axis_position(&MAP_F0_AXIS, f0);
}

typedef enum { LABEL_LEFT, LABEL_RIGHT } LabelSide;

static void draw_map_marker(const Plot *plot, const char *label, LabelSide side, float f0,
                            float tract, Color color)
{
    const float x = map_x(plot, f0), y = plot_y(plot, tract);
    DrawRing((Vector2){x, y}, px(4), px(6), 0, 360, 24, color);
    const float label_x =
        side == LABEL_RIGHT ? x + px(10) : x - px(10) - text_width(FONT_SMALL, label);
    draw_text(FONT_SMALL, label, label_x, y - px(7), color);
}

/* Vertical grid lines and the target range. */
static void draw_map_background(const Plot *plot, const TargetRange *target)
{
    const Rectangle area = plot->area;
    const float band_x = map_x(plot, target->low);
    const float band_width = map_x(plot, target->high) - band_x;
    DrawRectangleRec((Rectangle){band_x, area.y, band_width, area.height}, COLOR_TARGET_FILL);

    for (int i = 0; i < MAP_F0_AXIS.tick_count; i++) {
        const char *label = TextFormat("%d", MAP_F0_AXIS.ticks[i]);
        const float x = roundf(map_x(plot, (float)MAP_F0_AXIS.ticks[i]));
        DrawRectangleRec((Rectangle){x, area.y, 1, area.height}, COLOR_GRID);
        draw_text(FONT_SMALL, label, x - text_width(FONT_SMALL, label) / 2,
                  area.y + area.height + px(5), COLOR_TEXT_DIM);
    }
}

static void draw_map_trail(const Plot *plot, const Session *session)
{
    enum { TRAIL_LENGTH = 400, TRAIL_STEP = 4 }; /* 4 seconds, one dot every 40 ms */

    /* Multiples of TRAIL_STEP, so dots already drawn do not jitter. */
    const size_t oldest = session->count > TRAIL_LENGTH ? session->count - TRAIL_LENGTH : 0;
    for (size_t i = oldest - oldest % TRAIL_STEP; i < session->count; i += TRAIL_STEP) {
        const VoicePoint point = voice_point_at(session, i);
        if (point.f0 <= 0.0f)
            continue;
        const float freshness = 1.0f - (float)(session->count - i) / (TRAIL_LENGTH + TRAIL_STEP);
        DrawCircleV((Vector2){map_x(plot, point.f0), plot_y(plot, point.tract_cm)},
                    px(2.0f + 4.0f * freshness), Fade(COLOR_F0, 0.1f + 0.8f * freshness));
    }
}

static void draw_map(Rectangle card, const UiView *view)
{
    const Reference *reference = view->reference;
    static const int tract_ticks[] = {13, 15, 17, 19};
    const Axis axis = {19.5f, 12.5f, false, tract_ticks, COUNT_OF(tract_ticks)};
    const Plot plot = begin_plot(card, axis, 28);

    draw_map_background(&plot, view->target);
    draw_map_trail(&plot, view->session);
    draw_map_marker(&plot, "average man", LABEL_LEFT, PROFILE_MALE_F0_HZ, PROFILE_MALE_TRACT_CM,
                    COLOR_TEXT_DIM);
    draw_map_marker(&plot, "average woman", LABEL_LEFT, PROFILE_FEMALE_F0_HZ,
                    PROFILE_FEMALE_TRACT_CM, COLOR_TEXT_DIM);
    if (reference->tract_cm > 0.0f)
        draw_map_marker(&plot, "reference", LABEL_RIGHT, reference->f0, reference->tract_cm,
                        COLOR_TEXT);

    draw_text_right(FONT_SMALL, "up: smaller voice (cm)   right: higher pitch (Hz)",
                    card.x + card.width - px(14), card.y + px(10), COLOR_TEXT_DIM);
}

/* Tabs at the top of the lower card; the Tab key moves to the next one. */
static LowerView draw_tabs(Rectangle card, LowerView current)
{
    static const char *const names[VIEW_COUNT] = {"Map", "Formants (Hz)", "History", "Voice model"};
    float x = card.x + px(8);
    for (int view = 0; view < VIEW_COUNT; view++) {
        const float width = text_width(FONT_SMALL, names[view]);
        const Rectangle bounds = {x, card.y + px(6), width + px(12), px(22)};
        const bool hover = CheckCollisionPointRec(GetMousePosition(), bounds);
        const bool selected = view == (int)current;
        if (selected || hover)
            DrawRectangleRounded(bounds, 0.3f, 6, COLOR_SURFACE_HOVER);
        draw_text(FONT_SMALL, names[view], x + px(6), card.y + px(10),
                  selected ? COLOR_TEXT : COLOR_TEXT_DIM);
        if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
            current = (LowerView)view;
        x += bounds.width + px(4);
    }
    if (IsKeyPressed(KEY_TAB))
        current = (LowerView)((current + 1) % VIEW_COUNT);
    return current;
}

UiAction plots_draw_lower(Rectangle card, const UiView *view)
{
    static LowerView current = VIEW_MAP;
    UiAction action = UI_NONE;

    switch (current) {
    case VIEW_FORMANTS: draw_formant_plot(card, view->session); break;
    case VIEW_HISTORY:  trend_draw(card, view); break;
    case VIEW_MODEL:    action = model_tab_draw(card, view->model); break;
    default:            draw_map(card, view); break;
    }
    current = draw_tabs(card, current);
    return action;
}
