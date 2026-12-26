/* SPDX-License-Identifier: GPL-2.0-only */

#include "ui.h"

#include "draw.h"
#include "panel.h"
#include "plots.h"

#include "raymath.h"

#include <math.h>

enum {
    MARGIN = 16,
    HEADER_HEIGHT = 40,
    FOOTER_HEIGHT = 20,
    GAP = 12,

    /* The least each section needs. */
    MIN_COLUMN_WIDTH = 570, /* plots and profile */
    MIN_PANEL_WIDTH = 240,
    MIN_PLOT_HEIGHT = 130,
    MIN_PROFILE_HEIGHT = 112,
    MAX_PROFILE_HEIGHT = 170, /* more would only make the gauges thicker */

    MIN_WINDOW_WIDTH = 900,
    MIN_WINDOW_HEIGHT = 660
};

/* ---- Header and footer --------------------------------------------------- */

/* Text size buttons, at the left of the given edge; returns the new edge. */
static float draw_zoom_buttons(Layout *layout, float right)
{
    static const char *const labels[] = {"A+", "A-"};
    for (int i = 0; i < COUNT_OF(labels); i++) {
        const float width = px(34);
        const Rectangle bounds = {right - width, px(MARGIN), width, px(HEADER_HEIGHT - 8)};
        if (draw_button(bounds, labels[i]))
            layout_zoom_by(layout, i == 0 ? 1 : -1);
        right -= width + px(4);
    }
    return right;
}

static UiAction draw_header(const UiView *view, float width)
{
    const float y = px(MARGIN), height = px(HEADER_HEIGHT - 8), gap = px(8);
    Rectangle bounds = {width - px(MARGIN), y, 0, height};
    UiAction action = UI_NONE;

    /* Buttons, from right to left. */
    const struct {
        const char *label;
        UiAction action;
        int key;
    } buttons[] = {
        {"Export CSV (E)", UI_EXPORT, KEY_E},
        {"Set reference (F)", UI_SET_REFERENCE, KEY_F},
        {"New session (R)", UI_NEW_SESSION, KEY_R},
        {view->paused ? "Resume (Space)" : "Pause (Space)", UI_TOGGLE_PAUSE, KEY_SPACE},
    };
    for (int i = 0; i < COUNT_OF(buttons); i++) {
        bounds.width = text_width(FONT_SMALL, buttons[i].label) + px(24);
        bounds.x -= bounds.width;
        if (draw_button(bounds, buttons[i].label) || IsKeyPressed(buttons[i].key))
            action = buttons[i].action;
        bounds.x -= gap;
    }

    /* Keep a long name from running under the buttons. */
    const float end = draw_zoom_buttons(view->layout, bounds.x) - gap;
    draw_begin_clip((Rectangle){px(MARGIN), y, end - px(MARGIN), height});
    draw_text(FONT_MEDIUM, view->source_name, px(MARGIN), y + px(6), COLOR_TEXT);
    draw_end_clip();
    return action;
}

static void draw_footer(const UiView *view, float height)
{
    const char *hint = "Drag the target range or the gaps between sections to change them. "
                       "Drop a WAV, MP3 or FLAC file to analyze it.";
    draw_text(FONT_SMALL, view->message[0] ? view->message : hint, px(MARGIN),
              height - px(MARGIN + 14), COLOR_TEXT_DIM);
}

/* ---- Sections ------------------------------------------------------------ */

typedef struct {
    Rectangle pitch, lower, profile, panel;
} Sections;

/* The minimum wins when the window is too small for both. */
static float limit(float value, float low, float high)
{
    return fmaxf(fminf(value, high), low);
}

/* Sizes that fit in the window, as close as possible to what the user asked for. */
static Layout fit_layout(const Layout *layout, float width, float body_height)
{
    Layout fitted = *layout;
    fitted.panel_width = limit(layout->panel_width, MIN_PANEL_WIDTH,
                               to_logical(width) - 2 * MARGIN - GAP - MIN_COLUMN_WIDTH);
    fitted.profile_height =
        limit(layout->profile_height, MIN_PROFILE_HEIGHT,
              fminf(MAX_PROFILE_HEIGHT, to_logical(body_height) - 2 * GAP - 2 * MIN_PLOT_HEIGHT));

    const float plots = to_logical(body_height) - 2 * GAP - fitted.profile_height;
    const float least = fminf(MIN_PLOT_HEIGHT / plots, 0.5f);
    fitted.pitch_share = limit(layout->pitch_share, least, 1.0f - least);
    return fitted;
}

static Rectangle body_bounds(float width, float height)
{
    const float margin = px(MARGIN), top = margin + px(HEADER_HEIGHT);
    return (Rectangle){margin, top, width - 2 * margin,
                       height - top - margin - px(FOOTER_HEIGHT) - px(GAP) / 2};
}

static Sections arrange(const Layout *fitted, Rectangle body)
{
    const float gap = px(GAP);
    const float panel_width = px(fitted->panel_width);
    const float column_width = body.width - gap - panel_width;
    const float profile_height = px(fitted->profile_height);
    const float plots_height = body.height - 2 * gap - profile_height;
    const float pitch_height = roundf(plots_height * fitted->pitch_share);
    const float lower_y = body.y + pitch_height + gap;
    const float profile_y = body.y + body.height - profile_height;
    return (Sections){
        .pitch = {body.x, body.y, column_width, pitch_height},
        .lower = {body.x, lower_y, column_width, plots_height - pitch_height},
        .profile = {body.x, profile_y, column_width, profile_height},
        .panel = {body.x + column_width + gap, body.y, panel_width, body.height},
    };
}

/* ---- Dividers between the sections --------------------------------------- */

typedef enum { DIVIDER_NONE, DIVIDER_PANEL, DIVIDER_PLOTS, DIVIDER_PROFILE } Divider;
typedef enum { DIVIDER_IDLE, DIVIDER_DRAGGED, DIVIDER_RESET } DividerEvent;

/* The gap between two sections. A double click asks for the default size. */
static DividerEvent update_divider(Divider id, Rectangle bounds)
{
    static const double DOUBLE_CLICK_S = 0.35;
    static Divider dragged = DIVIDER_NONE, last_clicked = DIVIDER_NONE;
    static double last_click_s = 0.0;

    const bool vertical = bounds.height > bounds.width;
    const bool hover =
        dragged == DIVIDER_NONE && CheckCollisionPointRec(GetMousePosition(), bounds);
    DividerEvent event = DIVIDER_IDLE;
    if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        if (last_clicked == id && GetTime() - last_click_s < DOUBLE_CLICK_S)
            event = DIVIDER_RESET;
        else
            dragged = id;
        last_clicked = id;
        last_click_s = GetTime();
    }
    if (dragged == id && !IsMouseButtonDown(MOUSE_BUTTON_LEFT))
        dragged = DIVIDER_NONE;

    const bool active = hover || dragged == id;
    if (active)
        draw_request_cursor(vertical ? MOUSE_CURSOR_RESIZE_EW : MOUSE_CURSOR_RESIZE_NS);

    /* A short grip, or the whole line when it can be dragged. */
    const float length = active ? fmaxf(bounds.width, bounds.height) : px(28);
    const float width = vertical ? px(2) : length, height = vertical ? length : px(2);
    DrawRectangleRec((Rectangle){bounds.x + (bounds.width - width) / 2,
                                 bounds.y + (bounds.height - height) / 2, width, height},
                     COLOR_GRID_STRONG);

    if (dragged == id && Vector2Length(GetMouseDelta()) > 0.0f)
        event = DIVIDER_DRAGGED;
    return event;
}

/* The changes are visible from the next frame. */
static void update_dividers(Layout *layout, Rectangle body, const Sections *sections)
{
    const float gap = px(GAP);
    const Rectangle pitch = sections->pitch, lower = sections->lower, panel = sections->panel;
    const Vector2 mouse = GetMousePosition();
    Layout wanted = *layout;

    switch (update_divider(DIVIDER_PANEL, (Rectangle){panel.x - gap, body.y, gap, body.height})) {
    case DIVIDER_DRAGGED:
        wanted.panel_width = to_logical(body.x + body.width - mouse.x - gap / 2);
        break;
    case DIVIDER_RESET: wanted.panel_width = LAYOUT_DEFAULT.panel_width; break;
    case DIVIDER_IDLE:  break;
    }
    switch (update_divider(DIVIDER_PLOTS, (Rectangle){lower.x, lower.y - gap, lower.width, gap})) {
    case DIVIDER_DRAGGED:
        wanted.pitch_share = (mouse.y - gap / 2 - body.y) / (pitch.height + lower.height);
        break;
    case DIVIDER_RESET: wanted.pitch_share = LAYOUT_DEFAULT.pitch_share; break;
    case DIVIDER_IDLE:  break;
    }
    switch (update_divider(DIVIDER_PROFILE,
                           (Rectangle){lower.x, lower.y + lower.height, lower.width, gap})) {
    case DIVIDER_DRAGGED:
        wanted.profile_height = to_logical(body.y + body.height - mouse.y - gap / 2);
        break;
    case DIVIDER_RESET: wanted.profile_height = LAYOUT_DEFAULT.profile_height; break;
    case DIVIDER_IDLE:  break;
    }

    /* A smaller window must not make the program forget the sizes that no longer fit, so
     * only what the user has just changed is replaced. */
    const Layout fitted = fit_layout(&wanted, body.width + 2 * body.x, body.height);
    if (wanted.panel_width != layout->panel_width)
        layout->panel_width = fitted.panel_width;
    if (wanted.pitch_share != layout->pitch_share)
        layout->pitch_share = fitted.pitch_share;
    if (wanted.profile_height != layout->profile_height)
        layout->profile_height = fitted.profile_height;
}

/* ---- Window -------------------------------------------------------------- */

static float display_scale(void)
{
#ifdef __APPLE__
    return 1.0f; /* macOS scales by itself */
#else
    return fmaxf(GetWindowScaleDPI().y, 1.0f);
#endif
}

/* The largest at which the narrowest window still fits on the screen. A lack of height is
 * less of a problem: the plots shrink and the side panel scrolls. */
static float largest_zoom(void)
{
    const float screen = 0.95f * (float)GetMonitorWidth(GetCurrentMonitor());
    const float zoom = screen / (MIN_WINDOW_WIDTH * display_scale());
    return fmaxf(floorf(zoom / LAYOUT_ZOOM_STEP) * LAYOUT_ZOOM_STEP, LAYOUT_DEFAULT.zoom);
}

/* The window grows with the text, as far as the screen allows. */
static void limit_window_size(void)
{
    const int monitor = GetCurrentMonitor();
    const int min_width = (int)fminf(px(MIN_WINDOW_WIDTH), 0.95f * (float)GetMonitorWidth(monitor));
    const int min_height =
        (int)fminf(px(MIN_WINDOW_HEIGHT), 0.85f * (float)GetMonitorHeight(monitor));
    const int width = GetScreenWidth(), height = GetScreenHeight();

    SetWindowMinSize(min_width, min_height);
    if (width < min_width || height < min_height)
        SetWindowSize(width > min_width ? width : min_width,
                      height > min_height ? height : min_height);
}

/* Characters instead of keys, because + and - move with the keyboard layout. */
static void update_zoom(Layout *layout)
{
    for (int c = GetCharPressed(); c != 0; c = GetCharPressed()) {
        if (c == '+' || c == '=')
            layout_zoom_by(layout, 1);
        else if (c == '-')
            layout_zoom_by(layout, -1);
        else if (c == '0')
            layout->zoom = LAYOUT_DEFAULT.zoom;
    }

    layout->zoom = fminf(layout->zoom, largest_zoom());

    static float applied = 0.0f;
    if (layout->zoom == applied)
        return;
    applied = layout->zoom;
    draw_set_zoom(layout->zoom);
    limit_window_size();
}

void ui_init(const Layout *layout)
{
    enum { WIDTH = 1120, HEIGHT = 760 };

    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT | FLAG_VSYNC_HINT);
    InitWindow(WIDTH, HEIGHT, "Voicewright");
    SetTargetFPS(60);
    SetExitKey(KEY_NULL); /* Esc must not throw the session away */

    const float scale = display_scale();
    draw_init(scale, layout->zoom);
    if (scale > 1.0f)
        SetWindowSize((int)(WIDTH * scale), (int)(HEIGHT * scale));
}

void ui_shutdown(void)
{
    draw_shutdown();
    CloseWindow();
}

UiAction ui_frame(const UiView *view)
{
    update_zoom(view->layout);
    const float width = (float)GetScreenWidth(), height = (float)GetScreenHeight();
    const Rectangle body = body_bounds(width, height);
    const Layout fitted = fit_layout(view->layout, width, body.height);
    const Sections sections = arrange(&fitted, body);

    BeginDrawing();
    ClearBackground(COLOR_BACKGROUND);
    const UiAction action = draw_header(view, width);

    draw_begin_clip(sections.pitch);
    plots_draw_f0(sections.pitch, view);
    draw_end_clip();
    draw_begin_clip(sections.lower);
    const UiAction lower_action = plots_draw_lower(sections.lower, view);
    draw_end_clip();
    draw_begin_clip(sections.profile);
    panel_draw_profile(sections.profile, view->session,
                       voice_model_state(view->model) == MODEL_INSTALLED);
    draw_end_clip();
    draw_begin_clip(sections.panel);
    panel_draw(sections.panel, view);
    draw_end_clip();

    update_dividers(view->layout, body, &sections);
    draw_footer(view, height);
    draw_apply_cursor();
    EndDrawing();
    return action != UI_NONE ? action : lower_action;
}
