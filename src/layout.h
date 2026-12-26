/* SPDX-License-Identifier: GPL-2.0-only */
/* How the user arranged the window. Sizes are in logical pixels: those of a normal screen
 * at 100% zoom. */
#ifndef LAYOUT_H
#define LAYOUT_H

#include <stdbool.h>

#define LAYOUT_ZOOM_STEP 0.1f

typedef struct {
    float zoom;           /* size of the text and of everything around it */
    float panel_width;    /* side panel */
    float profile_height; /* acoustic profile */
    float pitch_share;    /* part of the space left that goes to the pitch plot, 0..1 */
} Layout;

extern const Layout LAYOUT_DEFAULT;

/* Changes the zoom by whole steps, within its limits. */
void layout_zoom_by(Layout *layout, int steps);

/* False, leaving the layout untouched, if the file is missing or invalid. */
bool layout_load(Layout *layout, const char *path);
bool layout_save(const Layout *layout, const char *path);

#endif
