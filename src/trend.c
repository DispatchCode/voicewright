/* SPDX-License-Identifier: GPL-2.0-only */

#include "trend.h"

#include "draw.h"

#include "raymath.h"

#include <math.h>

/* One quantity across the sessions. */
typedef struct {
    Rectangle area;
    const char *title;
    const char *format;
    float values[HISTORY_SHOWN];
    int count;
    float baseline, margin; /* changes within the margin are normal variation */
    bool inverted;          /* smaller values at the top */
    Color color;
} Strip;

static float session_x(Rectangle area, int index, int count)
{
    const float position = count > 1 ? (float)index / (float)(count - 1) : 0.5f;
    return area.x + area.width * position;
}

static int hovered_session(Rectangle area, int count)
{
    const Vector2 mouse = GetMousePosition();
    if (count == 0 || !CheckCollisionPointRec(mouse, area))
        return -1;
    const float position = (mouse.x - area.x) / area.width;
    return (int)roundf(position * (float)(count - 1));
}

static void draw_strip(const Strip *strip, int hovered)
{
    /* The range is never narrower than the margin, or noise would look like
     * progress. */
    float low = strip->baseline - 2 * strip->margin, high = strip->baseline + 2 * strip->margin;
    for (int i = 0; i < strip->count; i++) {
        low = fminf(low, strip->values[i]);
        high = fmaxf(high, strip->values[i]);
    }
    const Rectangle area = strip->area;
    const float bottom = strip->inverted ? high : low, top = strip->inverted ? low : high;
    const float left = area.x - px(16), width = area.width + px(32);
#define Y_OF(value) Remap(value, bottom, top, area.y + area.height, area.y)

    const float band_y =
        fminf(Y_OF(strip->baseline - strip->margin), Y_OF(strip->baseline + strip->margin));
    const float band_height = 2 * strip->margin / (high - low) * area.height;
    DrawRectangleRec((Rectangle){left, band_y, width, band_height}, Fade(strip->color, 0.15f));
    DrawRectangleRec((Rectangle){left, area.y, width, 1}, COLOR_GRID);
    DrawRectangleRec((Rectangle){left, area.y + area.height, width, 1}, COLOR_GRID);

    const float label_right = left - px(8);
    draw_text_right(FONT_SMALL, TextFormat(strip->format, top), label_right, area.y - px(7),
                    COLOR_TEXT_DIM);
    draw_text_right(FONT_SMALL, strip->title, label_right, area.y + area.height / 2 - px(7),
                    strip->color);
    draw_text_right(FONT_SMALL, TextFormat(strip->format, bottom), label_right,
                    area.y + area.height - px(7), COLOR_TEXT_DIM);

    Vector2 previous = {0};
    for (int i = 0; i < strip->count; i++) {
        const Vector2 point = {session_x(area, i, strip->count), Y_OF(strip->values[i])};
        if (i > 0)
            DrawLineEx(previous, point, px(1.5f), Fade(strip->color, 0.5f));
        DrawCircleV(point, px(i == hovered ? 6 : 3.5f), strip->color);
        previous = point;
    }
#undef Y_OF
}

void trend_draw(Rectangle card, const UiView *view)
{
    const History *history = view->history;
    const Reference *reference = view->reference;
    const float right = card.x + card.width - px(14), header_y = card.y + px(10);

    draw_card(card);
    if (history->count == 0) {
        draw_text(FONT_SMALL, "Microphone sessions with at least 8 seconds of voice appear here",
                  card.x + px(14), card.y + px(48), COLOR_TEXT);
        draw_text(FONT_SMALL, "when you start a new session (R) or close the program.",
                  card.x + px(14), card.y + px(70), COLOR_TEXT);
        return;
    }

    const HistoryEntry *first = &history->entries[0];
    const HistoryEntry *last = &history->entries[history->count - 1];
    const bool has_reference = reference->tract_cm > 0.0f;
    const float left = card.x + px(130), width = right - px(16) - left;
    const float height = (card.height - px(44 + 24 + 30)) / 2;

    Strip pitch = {
        .area = {left, card.y + px(44), width, height},
        .title = "Pitch, Hz",
        .format = "%.0f",
        .count = history->count,
        .baseline = has_reference ? reference->f0 : first->f0,
        .margin = REFERENCE_F0_MARGIN_HZ,
        .color = COLOR_F0,
    };
    Strip resonance = {
        .area = {left, card.y + px(44 + 24) + height, width, height},
        .title = "Resonance, cm",
        .format = "%.1f",
        .count = history->count,
        .baseline = has_reference ? reference->tract_cm : first->tract_cm,
        .margin = REFERENCE_TRACT_MARGIN_CM,
        .inverted = true,
        .color = COLOR_FORMANTS[1],
    };
    for (int i = 0; i < history->count; i++) {
        pitch.values[i] = history->entries[i].f0;
        resonance.values[i] = history->entries[i].tract_cm;
    }

    const int hovered = hovered_session((Rectangle){left, pitch.area.y, width, 2 * height + px(24)},
                                        history->count);
    draw_strip(&pitch, hovered);
    draw_strip(&resonance, hovered);

    const float date_y = card.y + card.height - px(20);
    draw_text(FONT_SMALL, TextFormat("%.10s", first->date), left, date_y, COLOR_TEXT_DIM);
    if (history->count > 1)
        draw_text_right(FONT_SMALL, TextFormat("%.10s", last->date), left + width, date_y,
                        COLOR_TEXT_DIM);

    if (hovered >= 0) {
        const HistoryEntry *entry = &history->entries[hovered];
        draw_text_right(FONT_SMALL,
                        TextFormat("%s   %.0f Hz   %.1f cm   %.0f s of voice", entry->date,
                                   entry->f0, entry->tract_cm, entry->voice_s),
                        right, header_y, COLOR_TEXT);
    } else {
        draw_text_right(FONT_SMALL,
                        has_reference ? "bands: normal variation around your reference"
                                      : "bands: normal variation around the first session",
                        right, header_y, COLOR_TEXT_DIM);
    }
}
