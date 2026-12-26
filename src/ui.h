/* SPDX-License-Identifier: GPL-2.0-only */
/* Graphical interface: draws the state and reports what the user asks for. */
#ifndef UI_H
#define UI_H

#include "drift.h"
#include "history.h"
#include "layout.h"
#include "model/voice_model.h"
#include "reference.h"
#include "session.h"

#include <stdbool.h>

typedef enum {
    UI_NONE,
    UI_TOGGLE_PAUSE,
    UI_NEW_SESSION,
    UI_EXPORT,
    UI_SET_REFERENCE,
    UI_MODEL_DOWNLOAD,
    UI_MODEL_CANCEL,
    UI_MODEL_INSTALL,
    UI_MODEL_UNINSTALL,
    UI_MODEL_DELETE
} UiAction;

typedef struct {
    float low, high; /* Hz */
} TargetRange;

/* Everything the UI shows but does not own. */
typedef struct {
    const Session *session;
    const Drift *drift;
    const Reference *reference;
    const History *history;
    const VoiceModel *model;
    TargetRange *target; /* the user can drag its edges */
    Layout *layout;      /* the user can resize the sections and the text */
    const char *source_name;
    const char *message; /* result of the last operation, or "" */
    bool paused;
} UiView;

void ui_init(const Layout *layout);
void ui_shutdown(void);

/* Draws one frame and returns the requested action. */
UiAction ui_frame(const UiView *view);

#endif
