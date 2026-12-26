/* SPDX-License-Identifier: GPL-2.0-only */
/* Past sessions: one line of numbers each, in a CSV file. No audio. */
#ifndef HISTORY_H
#define HISTORY_H

#include "session.h"

#include <stdbool.h>
#include <time.h>

#define HISTORY_SHOWN 60 /* older sessions stay in the file */

typedef struct {
    char date[17]; /* "2026-12-24 22:18", local time */
    float voice_s; /* seconds of actual voice */
    float f0;      /* medians */
    float tract_cm;
} HistoryEntry;

typedef struct {
    HistoryEntry entries[HISTORY_SHOWN]; /* oldest first */
    int count;
} History;

/* Reads the file, skipping damaged lines, and creates it if needed. Returns false
 * if it cannot be written; what could be read is available anyway. */
bool history_open(History *history, const char *path);

/* False if the session has too little voice to be compared with others. */
bool history_summarize(HistoryEntry *entry, const Session *session, time_t now);

/* Adds an entry to the history and to the end of the file, which is never
 * rewritten. False if the file could not be updated. */
bool history_add(History *history, const char *path, const HistoryEntry *entry);

#endif
