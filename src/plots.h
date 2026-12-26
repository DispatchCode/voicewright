/* SPDX-License-Identifier: GPL-2.0-only */
/* The two large plots: pitch over time, and a tabbed card below it. */
#ifndef PLOTS_H
#define PLOTS_H

#include "ui.h"

#include "raylib.h"

/* Dragging the edges of the target range changes view->target. */
void plots_draw_f0(Rectangle card, const UiView *view);

/* Tabbed: pitch-resonance map, formants over time, past sessions, or the voice model.
 * Returns the requested action. */
UiAction plots_draw_lower(Rectangle card, const UiView *view);

#endif
