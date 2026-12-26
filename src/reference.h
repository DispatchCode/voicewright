/* SPDX-License-Identifier: GPL-2.0-only */
/* Personal reference: the user's own voice at a moment of their choice. */
#ifndef REFERENCE_H
#define REFERENCE_H

#include "session.h"

#include <stdbool.h>

/* Smaller changes may come from the text being read. These are the 95% margins
 * measured on different passages read by the same person, with about 8 seconds of
 * voice each. */
extern const float REFERENCE_F0_MARGIN_HZ;
extern const float REFERENCE_TRACT_MARGIN_CM;

/* All zeros when there is no reference. */
typedef struct {
    float f0;       /* Hz, median */
    float tract_cm; /* median */
} Reference;

/* False, leaving the reference untouched, if the session has too little voice. */
bool reference_from_session(Reference *reference, const Session *session);

/* False, leaving the reference untouched, if the file is missing or invalid. */
bool reference_load(Reference *reference, const char *path);
bool reference_save(const Reference *reference, const char *path);

#endif
