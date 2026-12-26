/* SPDX-License-Identifier: GPL-2.0-only */

#include "history.h"

#include <stdio.h>
#include <string.h>

static const char HEADER[] = "date,voice_s,f0_hz,tract_cm\n";

static void append(History *history, const HistoryEntry *entry)
{
    if (history->count == HISTORY_SHOWN) {
        history->count--;
        memmove(history->entries, history->entries + 1,
                (size_t)history->count * sizeof *history->entries);
    }
    history->entries[history->count++] = *entry;
}

/* The comparisons also reject NaN. */
static bool parse_line(const char *line, HistoryEntry *entry)
{
    return sscanf(line, "%16[^,],%f,%f,%f", entry->date, &entry->voice_s, &entry->f0,
                  &entry->tract_cm) == 4 &&
           strlen(entry->date) == sizeof entry->date - 1 && entry->f0 >= DSP_F0_MIN &&
           entry->f0 <= DSP_F0_MAX && entry->tract_cm >= 10.0f && entry->tract_cm <= 25.0f;
}

/* Opens the file for appending, on a new line and with the header in place. */
static FILE *open_for_append(const char *path)
{
    FILE *file = fopen(path, "ab+");
    if (!file)
        return NULL;

    if (fseek(file, -1, SEEK_END) != 0) { /* empty */
        fseek(file, 0, SEEK_END);
        fputs(HEADER, file);
    } else { /* the last line may have lost its end to a text editor */
        const int last = fgetc(file);
        fseek(file, 0, SEEK_END);
        if (last != '\n')
            fputc('\n', file);
    }
    return file;
}

bool history_open(History *history, const char *path)
{
    history->count = 0;
    FILE *file = fopen(path, "r");
    if (file) {
        char line[256];
        HistoryEntry entry;
        while (fgets(line, sizeof line, file))
            if (parse_line(line, &entry))
                append(history, &entry);
        fclose(file);
    }

    file = open_for_append(path);
    return file && fclose(file) == 0;
}

bool history_summarize(HistoryEntry *entry, const Session *session, time_t now)
{
    if (session->tract_cm.total < SESSION_COMPARABLE_LENGTH)
        return false;
    strftime(entry->date, sizeof entry->date, "%Y-%m-%d %H:%M", localtime(&now));
    entry->voice_s = (float)session_time_at(session->f0.total);
    entry->f0 = histogram_median(&session->f0);
    entry->tract_cm = histogram_median(&session->tract_cm);
    return true;
}

bool history_add(History *history, const char *path, const HistoryEntry *entry)
{
    append(history, entry);

    FILE *file = open_for_append(path);
    if (!file)
        return false;
    const bool written = fprintf(file, "%s,%.0f,%.1f,%.2f\n", entry->date, entry->voice_s,
                                 entry->f0, entry->tract_cm) > 0;
    return fclose(file) == 0 && written;
}
