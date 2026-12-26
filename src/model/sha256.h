/* SPDX-License-Identifier: GPL-2.0-only */
/* Tells whether a file is exactly the expected one. */
#ifndef SHA256_H
#define SHA256_H

#include <stdbool.h>

/* The hash is 64 lowercase hexadecimal digits. */
bool sha256_file_matches(const char *path, const char *hash);

#endif
