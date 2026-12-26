/* SPDX-License-Identifier: GPL-2.0-only */
/* Shared look and drawing helpers of the interface. */
#ifndef DRAW_H
#define DRAW_H

#include "drift.h"
#include "dsp.h"

#include "raylib.h"

#include <stdbool.h>

#define COUNT_OF(array) ((int)(sizeof(array) / sizeof *(array)))

#define EN_DASH "\u2013" /* also stands for "no value yet" */

extern const Color COLOR_BACKGROUND, COLOR_SURFACE, COLOR_SURFACE_HOVER, COLOR_GRID,
    COLOR_GRID_STRONG;
extern const Color COLOR_TEXT, COLOR_TEXT_DIM;
extern const Color COLOR_F0, COLOR_TARGET_FILL, COLOR_TARGET_EDGE;
extern const Color COLOR_FORMANTS[DSP_FORMANT_COUNT];
extern const Color COLOR_DRIFTS[DRIFT_KIND_COUNT];

typedef enum { FONT_SMALL, FONT_MEDIUM, FONT_CLOCK, FONT_LARGE, FONT_COUNT } FontSize;

/* To be called once the window exists. */
void draw_init(float display_scale, float zoom);

/* Must not be called while drawing. */
void draw_set_zoom(float zoom);
void draw_shutdown(void);

/* Converts logical pixels to screen pixels. Every size in the UI goes through it. */
float px(float logical);
float to_logical(float pixels);

float text_width(FontSize size, const char *text);
void draw_text(FontSize size, const char *text, float x, float y, Color color);
void draw_text_right(FontSize size, const char *text, float right, float y, Color color);

/* Returns true when clicked. */
bool draw_button(Rectangle bounds, const char *label);

void draw_card(Rectangle bounds);

/* Between the two, nothing is drawn outside the bounds. */
void draw_begin_clip(Rectangle bounds);
void draw_end_clip(void);

/* Asks for a mouse cursor for this frame; without requests it is the usual arrow. */
void draw_request_cursor(MouseCursor cursor);
void draw_apply_cursor(void);

#endif
