/* UTF-8 paths on Windows. The C runtime's narrow file functions use the ANSI
 * code page, which cannot hold every user's folder names (a profile named
 * with accents or CJK characters). Everything here takes and returns UTF-8
 * and uses the wide Windows APIs. Elsewhere these map to the plain calls. */
#pragma once
#include <stdio.h>
#include <stddef.h>

FILE *sh_fopen(const char *utf8_path, const char *mode);
int sh_mkdir(const char *utf8_path);              /* 0, or -1 with errno (EEXIST) */
int sh_remove(const char *utf8_path);
/* Environment variable as UTF-8; returns 0 when unset or too long. */
int sh_getenv(const char *name, char *out, size_t out_len);
/* Replace argv with UTF-8 arguments from the wide command line (Windows). */
void sh_utf8_argv(int *argc, char ***argv);
/* Starts a program with UTF-8 arguments ("args" excludes the program name)
 * and does not wait. Returns 1 when it started. */
int sh_spawn(const char *utf8_exe, const char *utf8_args);
