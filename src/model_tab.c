/* SPDX-License-Identifier: GPL-2.0-only */

#include "model_tab.h"

#include "draw.h"

typedef struct {
    const char *label;
    UiAction action;
} Button;

static const char *status_text(const VoiceModel *model)
{
    switch (voice_model_state(model)) {
    case MODEL_DOWNLOADING:
        return TextFormat("Downloading: %.0f%% of %.0f MB", 100.0 * voice_model_progress(model),
                          voice_model_size_mb());
    case MODEL_CHECKING:   return "Checking the files...";
    case MODEL_DOWNLOADED: return "Downloaded, not installed";
    case MODEL_LOADING:    return "Loading...";
    case MODEL_INSTALLED:  return "Installed";
    default:               return "Not downloaded";
    }
}

/* Moves x past the buttons. */
static UiAction draw_buttons(const VoiceModel *model, float *x, float y)
{
    enum { MAX_BUTTONS = 2 };
    Button buttons[MAX_BUTTONS] = {{0}};
    switch (voice_model_state(model)) {
    case MODEL_ABSENT:
        buttons[0] =
            (Button){TextFormat("Download (%.0f MB)", voice_model_size_mb()), UI_MODEL_DOWNLOAD};
        break;
    case MODEL_DOWNLOADING: buttons[0] = (Button){"Cancel", UI_MODEL_CANCEL}; break;
    case MODEL_DOWNLOADED:
        buttons[0] = (Button){"Install", UI_MODEL_INSTALL};
        buttons[1] = (Button){"Delete the files", UI_MODEL_DELETE};
        break;
    case MODEL_INSTALLED: buttons[0] = (Button){"Uninstall", UI_MODEL_UNINSTALL}; break;
    default:              break;
    }

    UiAction action = UI_NONE;
    for (int i = 0; i < MAX_BUTTONS && buttons[i].label; i++) {
        const Rectangle bounds = {*x, y, text_width(FONT_SMALL, buttons[i].label) + px(24), px(30)};
        if (draw_button(bounds, buttons[i].label))
            action = buttons[i].action;
        DrawRectangleRoundedLines(bounds, 0.25f, 6, COLOR_GRID_STRONG);
        *x += bounds.width + px(8);
    }
    return action;
}

static void draw_progress(Rectangle track, double progress)
{
    DrawRectangleRec(track, COLOR_GRID);
    track.width *= (float)progress;
    DrawRectangleRec(track, COLOR_F0);
}

UiAction model_tab_draw(Rectangle card, const VoiceModel *model)
{
    static const char *const description[] = {
        "Optional. A neural network that hears the voice as a whole and says how",
        "feminine or masculine it sounds, on one scale. It adds a gauge below.",
        "It runs on this computer: only the download uses the network.",
        "Uninstalling keeps the files, so installing again needs no download.",
    };
    const float left = card.x + px(14);
    float x = left, y = card.y + px(42);

    draw_card(card);
    draw_text(FONT_MEDIUM, status_text(model), left, y, COLOR_TEXT);
    y += px(30);
    const UiAction action = draw_buttons(model, &x, y);
    x += px(6);
    if (voice_model_state(model) == MODEL_DOWNLOADING)
        draw_progress((Rectangle){x, y + px(12), px(300), px(6)}, voice_model_progress(model));
    draw_text(FONT_SMALL, voice_model_error(model), x, y + px(8), COLOR_DRIFTS[0]);

    y += px(46);
    for (int i = 0; i < COUNT_OF(description); i++, y += px(18))
        draw_text(FONT_SMALL, description[i], left, y, COLOR_TEXT_DIM);
    return action;
}
