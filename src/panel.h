/* SPDX-License-Identifier: GPL-2.0-only */
/* Numbers: the side panel and the acoustic profile card. */
#ifndef PANEL_H
#define PANEL_H

#include "ui.h"

#include "raylib.h"

void panel_draw(Rectangle panel, const UiView *view);
void panel_draw_profile(Rectangle card, const Session *session, bool with_model);

#endif
