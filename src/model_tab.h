/* SPDX-License-Identifier: GPL-2.0-only */
/* The tab where the optional voice model is downloaded, installed and removed. */
#ifndef MODEL_TAB_H
#define MODEL_TAB_H

#include "ui.h"

#include "raylib.h"

/* Returns the requested action. */
UiAction model_tab_draw(Rectangle card, const VoiceModel *model);

#endif
