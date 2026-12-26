/* SPDX-License-Identifier: GPL-2.0-only */
/* What the voice model needs from the operating system and C does not offer. */
#ifndef PLATFORM_H
#define PLATFORM_H

#include <stdbool.h>
#include <stddef.h>

/* ---- Files --------------------------------------------------------------- */

/* Size in bytes, or -1 if there is no such file. */
long long platform_file_size(const char *path);
bool platform_make_folder(const char *path);   /* true also if it already exists */
bool platform_remove_folder(const char *path); /* only if empty */

/* ---- A function running in the background --------------------------------- */

typedef struct Task Task;

/* Returns NULL on failure. The context must not be touched until the task is over. */
Task *task_start(void (*function)(void *context), void *context);
bool task_is_over(Task *task);
void task_finish(Task *task); /* waits for the end, then frees it; accepts NULL */

/* ---- Another program ------------------------------------------------------ */

typedef struct Process Process;
typedef enum { PROCESS_RUNNING, PROCESS_SUCCEEDED, PROCESS_FAILED } ProcessState;

/* Runs the curl that comes with the system, without a window. The arguments end with
 * NULL and must not contain double quotes. Returns NULL if curl cannot be started. */
Process *process_start_curl(const char *const *arguments);
ProcessState process_state(Process *process);
void process_free(Process *process); /* stops it if still running; accepts NULL */

#endif
