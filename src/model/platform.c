/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "platform.h"

#include <stdlib.h>

#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdio.h>
#include <string.h>

/* ---- Files --------------------------------------------------------------- */

long long platform_file_size(const char *path)
{
    /* A file being written shows its real size only when opened. */
    const HANDLE file = CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return -1;
    LARGE_INTEGER size;
    const bool known = GetFileSizeEx(file, &size);
    CloseHandle(file);
    return known ? size.QuadPart : -1;
}

bool platform_make_folder(const char *path)
{
    return CreateDirectoryA(path, NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
}

bool platform_remove_folder(const char *path)
{
    return RemoveDirectoryA(path);
}

/* ---- Task ---------------------------------------------------------------- */

struct Task {
    void (*function)(void *);
    void *context;
    HANDLE thread;
};

static DWORD WINAPI run_task(void *argument)
{
    const Task *task = argument;
    task->function(task->context);
    return 0;
}

Task *task_start(void (*function)(void *), void *context)
{
    Task *task = malloc(sizeof *task);
    if (!task)
        return NULL;
    task->function = function;
    task->context = context;
    task->thread = CreateThread(NULL, 0, run_task, task, 0, NULL);
    if (!task->thread) {
        free(task);
        return NULL;
    }
    return task;
}

bool task_is_over(Task *task)
{
    return WaitForSingleObject(task->thread, 0) == WAIT_OBJECT_0;
}

void task_finish(Task *task)
{
    if (!task)
        return;
    WaitForSingleObject(task->thread, INFINITE);
    CloseHandle(task->thread);
    free(task);
}

/* ---- Process ------------------------------------------------------------- */

struct Process {
    HANDLE handle;
};

static bool append(char *text, size_t size, const char *addition)
{
    const size_t length = strlen(text);
    if (length + strlen(addition) >= size)
        return false;
    strcpy(text + length, addition);
    return true;
}

Process *process_start_curl(const char *const *arguments)
{
    /* The full path, so that nothing else called curl.exe can take its place. */
    char program[MAX_PATH], command[8192] = "curl";
    const UINT length = GetSystemDirectoryA(program, sizeof program);
    if (length == 0 || length >= sizeof program || !append(program, sizeof program, "\\curl.exe"))
        return NULL;
    for (; *arguments; arguments++)
        if (!append(command, sizeof command, " \"") ||
            !append(command, sizeof command, *arguments) || !append(command, sizeof command, "\""))
            return NULL;

    Process *process = malloc(sizeof *process);
    if (!process)
        return NULL;
    STARTUPINFOA startup = {.cb = sizeof startup};
    PROCESS_INFORMATION started;
    if (!CreateProcessA(program, command, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &startup,
                        &started)) {
        free(process);
        return NULL;
    }
    CloseHandle(started.hThread);
    process->handle = started.hProcess;
    return process;
}

ProcessState process_state(Process *process)
{
    DWORD code;
    if (WaitForSingleObject(process->handle, 0) != WAIT_OBJECT_0)
        return PROCESS_RUNNING;
    return GetExitCodeProcess(process->handle, &code) && code == 0 ? PROCESS_SUCCEEDED
                                                                   : PROCESS_FAILED;
}

void process_free(Process *process)
{
    if (!process)
        return;
    if (process_state(process) == PROCESS_RUNNING) {
        TerminateProcess(process->handle, 1);
        WaitForSingleObject(process->handle, INFINITE); /* until its files are closed */
    }
    CloseHandle(process->handle);
    free(process);
}

#else

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdatomic.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

/* ---- Files --------------------------------------------------------------- */

long long platform_file_size(const char *path)
{
    struct stat info;
    return stat(path, &info) == 0 && S_ISREG(info.st_mode) ? (long long)info.st_size : -1;
}

bool platform_make_folder(const char *path)
{
    return mkdir(path, 0755) == 0 || errno == EEXIST;
}

bool platform_remove_folder(const char *path)
{
    return rmdir(path) == 0;
}

/* ---- Task ---------------------------------------------------------------- */

struct Task {
    void (*function)(void *);
    void *context;
    pthread_t thread;
    atomic_bool over;
};

static void *run_task(void *argument)
{
    Task *task = argument;
    task->function(task->context);
    atomic_store(&task->over, true);
    return NULL;
}

Task *task_start(void (*function)(void *), void *context)
{
    Task *task = malloc(sizeof *task);
    if (!task)
        return NULL;
    task->function = function;
    task->context = context;
    atomic_init(&task->over, false);
    if (pthread_create(&task->thread, NULL, run_task, task) != 0) {
        free(task);
        return NULL;
    }
    return task;
}

bool task_is_over(Task *task)
{
    return atomic_load(&task->over);
}

void task_finish(Task *task)
{
    if (!task)
        return;
    pthread_join(task->thread, NULL);
    free(task);
}

/* ---- Process ------------------------------------------------------------- */

struct Process {
    pid_t id;
    ProcessState state;
};

Process *process_start_curl(const char *const *arguments)
{
    enum { MAX_ARGUMENTS = 32 };
    char *list[MAX_ARGUMENTS] = {"curl"};
    for (int i = 1; *arguments; i++) {
        if (i == MAX_ARGUMENTS - 1)
            return NULL;
        list[i] = (char *)*arguments++; /* posix_spawn does not modify them */
    }

    Process *process = malloc(sizeof *process);
    if (!process)
        return NULL;
    process->state = PROCESS_RUNNING;
    if (posix_spawnp(&process->id, "curl", NULL, NULL, list, environ) != 0) {
        free(process);
        return NULL;
    }
    return process;
}

static void collect(Process *process, int options)
{
    int status;
    if (process->state != PROCESS_RUNNING)
        return;
    const pid_t ended = waitpid(process->id, &status, options);
    if (ended == process->id)
        process->state =
            WIFEXITED(status) && WEXITSTATUS(status) == 0 ? PROCESS_SUCCEEDED : PROCESS_FAILED;
    else if (ended < 0 && errno != EINTR)
        process->state = PROCESS_FAILED;
}

ProcessState process_state(Process *process)
{
    collect(process, WNOHANG);
    return process->state;
}

void process_free(Process *process)
{
    if (!process)
        return;
    if (process_state(process) == PROCESS_RUNNING) {
        kill(process->id, SIGTERM);
        while (process->state == PROCESS_RUNNING)
            collect(process, 0);
    }
    free(process);
}

#endif
