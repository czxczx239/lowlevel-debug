/*
 * wout.h - wide-character console output helpers.
 *
 * Windows console programs that print user names, group names or paths can
 * hit two different problems:
 *
 *   1. When stdout is redirected to a file or a pipe, the CRT writes the
 *      bytes of a wide string using the current ANSI code page, which
 *      mangles any non-ASCII character.
 *   2. When stdout is a real console, WriteConsoleW renders wide strings
 *      correctly, but a redirected stream needs explicit UTF-8 bytes.
 *
 * This module picks the right path at run time:
 *
 *   - console  -> WriteConsoleW (correct rendering of non-ASCII text)
 *   - redirect -> write UTF-8 bytes to the file handle
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef WOUT_WOUT_H
#define WOUT_WOUT_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <wchar.h>

/* Resolve the output mode once, at start-up. */
static inline void wout_init(void) {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
}

static inline int wout_is_console(void) {
    DWORD mode;
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    if (h == INVALID_HANDLE_VALUE || h == NULL) return 0;
    return GetConsoleMode(h, &mode) ? 1 : 0;
}

/* Write a wide string to the console, honouring the redirection mode. */
static inline void wout_write(const wchar_t *s) {
    if (!s || !*s) return;
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    if (h == INVALID_HANDLE_VALUE || h == NULL) return;

    if (wout_is_console()) {
        DWORD written = 0;
        WriteConsoleW(h, s, (DWORD)wcslen(s), &written, NULL);
    } else {
        /* Redirected: emit UTF-8 bytes so the output stays readable. */
        int need = WideCharToMultiByte(CP_UTF8, 0, s, -1, NULL, 0, NULL, NULL);
        if (need <= 1) return;
        char *buf = (char *)HeapAlloc(GetProcessHeap(), 0, (SIZE_T)need);
        if (!buf) return;
        if (WideCharToMultiByte(CP_UTF8, 0, s, -1, buf, need, NULL, NULL) > 0) {
            DWORD written = 0;
            WriteFile(h, buf, (DWORD)(need - 1), &written, NULL);
        }
        HeapFree(GetProcessHeap(), 0, buf);
    }
}

/* printf-style wide output. */
static inline void wout_printf(const wchar_t *fmt, ...) {
    wchar_t stack_buf[512];
    va_list ap;

    va_start(ap, fmt);
    int n = vswprintf_s(stack_buf, 511, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n < 511) {
        stack_buf[n] = L'\0';
        wout_write(stack_buf);
        return;
    }
    /* Long output: allocate exactly what is needed. */
    wchar_t *heap = (wchar_t *)HeapAlloc(GetProcessHeap(), 0,
                                         (SIZE_T)(n + 1) * sizeof(wchar_t));
    if (!heap) return;
    va_start(ap, fmt);
    vswprintf_s(heap, (size_t)n + 1, fmt, ap);
    va_end(ap);
    wout_write(heap);
    HeapFree(GetProcessHeap(), 0, heap);
}

#endif /* WOUT_WOUT_H */
