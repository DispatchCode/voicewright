/* SPDX-License-Identifier: GPL-2.0-only */

#include "layout.h"

#include <math.h>
#include <stdio.h>

const Layout LAYOUT_DEFAULT = {
    .zoom = 1.0f, .panel_width = 270.0f, .profile_height = 112.0f, .pitch_share = 0.5f};

static const float MIN_ZOOM = 0.8f, MAX_ZOOM = 2.0f;

static bool is_within(float value, float low, float high)
{
    return value >= low && value <= high; /* also false for NaN */
}

/* Only rules out nonsense: what fits depends on the window. */
static bool is_valid(const Layout *layout)
{
    return is_within(layout->zoom, MIN_ZOOM - 0.01f, MAX_ZOOM + 0.01f) &&
           is_within(layout->panel_width, 100.0f, 5000.0f) &&
           is_within(layout->profile_height, 50.0f, 5000.0f) &&
           is_within(layout->pitch_share, 0.0f, 1.0f);
}

void layout_zoom_by(Layout *layout, int steps)
{
    /* Rounded, or the steps would drift away from 100%. */
    const float step = roundf(layout->zoom / LAYOUT_ZOOM_STEP) + (float)steps;
    layout->zoom = fminf(fmaxf(step * LAYOUT_ZOOM_STEP, MIN_ZOOM), MAX_ZOOM);
}

bool layout_load(Layout *layout, const char *path)
{
    FILE *file = fopen(path, "r");
    if (!file)
        return false;
    Layout loaded;
    const int fields =
        fscanf(file, "zoom %f panel_width %f profile_height %f pitch_share %f", &loaded.zoom,
               &loaded.panel_width, &loaded.profile_height, &loaded.pitch_share);
    fclose(file);

    if (fields != 4 || !is_valid(&loaded))
        return false;
    *layout = loaded;
    return true;
}

bool layout_save(const Layout *layout, const char *path)
{
    FILE *file = fopen(path, "w");
    if (!file)
        return false;
    const bool written =
        fprintf(file, "zoom %.1f\npanel_width %.0f\nprofile_height %.0f\npitch_share %.3f\n",
                layout->zoom, layout->panel_width, layout->profile_height, layout->pitch_share) > 0;
    return fclose(file) == 0 && written;
}
