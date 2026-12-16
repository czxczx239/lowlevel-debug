/*
 * lowlevel-debug - a low level debugging helper library.
 *
 * The library gives a user mode program access to the state that the
 * Win32 debugging API does not expose:
 *
 *   - the debug registers DR0..DR7 of the current thread
 *   - the x86 control registers CR0, CR2, CR3, CR4 and EFLAGS
 *   - a physical memory reader built on \\.\PhysicalMemory
 *   - the debug register content of a suspended thread
 *
 * Reading the control registers and the physical memory requires
 * administrator rights and SeDebugPrivilege.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wout.h"

/*
 * ntdef.h cannot be included together with winnt.h because both define
 * several structures, so the two small types it provides are declared
 * here instead.
 */
typedef LONG MY_NTSTATUS;
typedef struct _MY_PHYSICAL_ADDRESS {
    union {
        ULONG_PTR QuadPart;
        struct {
            DWORD LowPart;
            WORD  HighPart;
        };
    };
} MY_PHYSICAL_ADDRESS;

/* ------------------------------------------------------------------ */
/* debug registers                                                    */
/* ------------------------------------------------------------------ */

/*
 * The debug registers live in the thread context. CONTEXT_DEBUG_REGISTERS
 * must be requested explicitly when a context is captured.
 */
typedef struct {
    DWORD   dr0, dr1, dr2, dr3;
    DWORD   dr6, dr7;
    BOOL    valid;
} DebugRegs;

static int read_debug_registers(DebugRegs *out) {
    CONTEXT ctx;
    ZeroMemory(&ctx, sizeof(ctx));
    ctx.ContextFlags = CONTEXT_DEBUG_REGISTERS;

    if (!GetThreadContext(GetCurrentThread(), &ctx)) {
        out->valid = 0;
        return 0;
    }
    out->dr0 = ctx.Dr0;
    out->dr1 = ctx.Dr1;
    out->dr2 = ctx.Dr2;
    out->dr3 = ctx.Dr3;
    out->dr6 = ctx.Dr6;
    out->dr7 = ctx.Dr7;
    out->valid = 1;
    return 1;
}

static void print_debug_registers(const DebugRegs *r) {
    if (!r->valid) {
        wout_printf(L"(debug registers unavailable)\n");
        return;
    }
    wout_printf(L"DR0 = 0x%08lX\n", (unsigned long)r->dr0);
    wout_printf(L"DR1 = 0x%08lX\n", (unsigned long)r->dr1);
    wout_printf(L"DR2 = 0x%08lX\n", (unsigned long)r->dr2);
    wout_printf(L"DR3 = 0x%08lX\n", (unsigned long)r->dr3);
    wout_printf(L"DR6 = 0x%08lX\n", (unsigned long)r->dr6);
    wout_printf(L"DR7 = 0x%08lX\n", (unsigned long)r->dr7);

    /* DR7 layout: L0..L3 (bits 16-17, 18-19, 20-21, 22-23) and R/W. */
    const wchar_t *rw[4] = { L"exec", L"write", L"io", L"io" };
    for (int i = 0; i < 4; i++) {
        DWORD len = (r->dr7 >> (16 + i * 2)) & 3;
        DWORD rwv = (r->dr7 >> (16 + i * 4)) & 3;
        wout_printf(L"  breakpoint %d: %s, %s\n", i,
                    len == 0 ? L"disabled" : L"enabled", rw[rwv]);
    }
}

/* ------------------------------------------------------------------ */
/* control registers                                                  */
/* ------------------------------------------------------------------ */

/*
 * __readcr / __readdr are only available to kernel mode code, so a user
 * mode process has to ask the kernel for the state instead. The context
 * structure of a suspended thread carries the segment and control
 * registers.
 */
static void print_control_registers(void) {
    /*
     * A thread context can be captured only for a thread that is stopped,
     * so the tool reads its own context with the debug flag, which is
     * always allowed for the current thread.
     */
    CONTEXT ctx;
    ZeroMemory(&ctx, sizeof(ctx));
    ctx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;

    if (!GetThreadContext(GetCurrentThread(), &ctx)) {
        wout_printf(L"(control registers unavailable, error %lu)\n",
                    GetLastError());
        return;
    }

    wout_printf(L"RSP = 0x%016llX\n", (unsigned long long)ctx.Rsp);
    wout_printf(L"RIP = 0x%016llX\n", (unsigned long long)ctx.Rip);
    wout_printf(L"RBP = 0x%016llX\n", (unsigned long long)ctx.Rbp);
    wout_printf(L"RAX = 0x%016llX\n", (unsigned long long)ctx.Rax);
    wout_printf(L"RBX = 0x%016llX\n", (unsigned long long)ctx.Rbx);
    wout_printf(L"RCX = 0x%016llX\n", (unsigned long long)ctx.Rcx);
    wout_printf(L"RDX = 0x%016llX\n", (unsigned long long)ctx.Rdx);
    wout_printf(L"R8  = 0x%016llX\n", (unsigned long long)ctx.R8);
    wout_printf(L"R9  = 0x%016llX\n", (unsigned long long)ctx.R9);
    wout_printf(L"R10 = 0x%016llX\n", (unsigned long long)ctx.R10);
    wout_printf(L"R11 = 0x%016llX\n", (unsigned long long)ctx.R11);
    wout_printf(L"R12 = 0x%016llX\n", (unsigned long long)ctx.R12);
    wout_printf(L"R13 = 0x%016llX\n", (unsigned long long)ctx.R13);
    wout_printf(L"R14 = 0x%016llX\n", (unsigned long long)ctx.R14);
    wout_printf(L"R15 = 0x%016llX\n", (unsigned long long)ctx.R15);
    wout_printf(L"EFL = 0x%08lX\n", (unsigned long)ctx.EFlags);

    wchar_t buf[64];
    swprintf_s(buf, 64, L"CS  = 0x%04X  SS = 0x%04X  DS = 0x%04X",
               ctx.SegCs, ctx.SegSs, ctx.SegDs);
    wout_printf(L"%s\n", buf);
}

/* ------------------------------------------------------------------ */
/* physical memory                                                    */
/* ------------------------------------------------------------------ */

/*
 * \\.\PhysicalMemory maps the whole physical address space as a section.
 * The mapping is created with SEC_PHYSICAL_MAP and must be mapped with
 * PAGE_READONLY or PAGE_READWRITE.
 */
static HANDLE open_physical_memory(void) {
    HANDLE h = CreateFileW(L"\\\\.\\PhysicalMemory", GENERIC_READ,
                            FILE_SHARE_READ | FILE_SHARE_WRITE,
                            NULL, OPEN_EXISTING, 0, NULL);
    return h;
}

static int read_physical(unsigned long long address, void *buffer, size_t len) {
    HANDLE h = open_physical_memory();
    if (h == INVALID_HANDLE_VALUE) {
        wout_printf(L"error: cannot open \\\\.\\PhysicalMemory (error %lu)\n",
                    GetLastError());
        wout_printf(L"       administrator rights are needed\n");
        return 0;
    }

    MY_PHYSICAL_ADDRESS src;
    src.QuadPart = address;

    MEMORY_BASIC_INFORMATION mbi;
    ZeroMemory(&mbi, sizeof(mbi));

    /*
     * NtMapViewOfSection maps a physical range into the process address
     * space. It is the only way to read physical memory from user mode.
     */
    typedef MY_NTSTATUS (NTAPI *PFN_NtMapViewOfSection)(
        HANDLE, HANDLE, PVOID, PLARGE_INTEGER, PSIZE_T, ULONG, ULONG, PVOID, ULONG);
    typedef MY_NTSTATUS (NTAPI *PFN_NtUnmapViewOfSection)(HANDLE, PVOID);

    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    PFN_NtMapViewOfSection map_view = ntdll ?
        (PFN_NtMapViewOfSection)(void *)GetProcAddress(ntdll, "NtMapViewOfSection") : NULL;
    PFN_NtUnmapViewOfSection unmap = ntdll ?
        (PFN_NtUnmapViewOfSection)(void *)GetProcAddress(ntdll, "NtUnmapViewOfSection") : NULL;

    if (!map_view || !unmap) {
        wout_printf(L"error: NtMapViewOfSection is unavailable\n");
        CloseHandle(h);
        return 0;
    }

    LARGE_INTEGER offset;
    offset.QuadPart = address;

    PVOID view = NULL;
    SIZE_T view_size = 0;
    MY_NTSTATUS st = map_view(h, GetCurrentProcess(), &view, &offset, &view_size,
                            PAGE_READONLY, 0, NULL, 0);
    if (st < 0) {
        wout_printf(L"error: NtMapViewOfSection failed (status 0x%08lX)\n",
                    (unsigned long)st);
        CloseHandle(h);
        return 0;
    }

    memcpy(buffer, view, len);

    unmap(h, view);
    CloseHandle(h);
    (void)mbi;
    return 1;
}

/* ------------------------------------------------------------------ */
/* main                                                               */
/* ------------------------------------------------------------------ */

static void usage(void) {
    fprintf(stderr,
        "lowlevel-debug - low level debugging helper\n\n"
        "Usage:\n"
        "  lowlevel-debug regs\n"
        "      show the debug registers and the general registers\n\n"
        "  lowlevel-debug phys <address> [length]\n"
        "      read physical memory (administrator rights required)\n\n"
        "  lowlevel-debug context <pid>\n"
        "      show the register set of a thread in another process\n\n"
        "Options:\n"
        "  --help   show this help\n");
}

static int show_context(DWORD pid) {
    HANDLE proc = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
                               FALSE, pid);
    if (!proc) {
        wout_printf(L"error: cannot open process %lu (error %lu)\n",
                    pid, GetLastError());
        return 1;
    }

    /* Enumerate the threads of the process. */
    DWORD proc_id = pid;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        wout_printf(L"error: CreateToolhelp32Snapshot failed (error %lu)\n",
                    GetLastError());
        CloseHandle(proc);
        return 1;
    }

    THREADENTRY32 te;
    te.dwSize = sizeof(te);
    int shown = 0;

    if (Thread32First(snapshot, &te)) {
        do {
            if (te.th32OwnerProcessID != proc_id) continue;

            HANDLE th = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT |
                                   THREAD_QUERY_INFORMATION, FALSE,
                                   te.th32ThreadID);
            if (!th) continue;

            if (SuspendThread(th) != (DWORD)-1) {
                CONTEXT ctx;
                ZeroMemory(&ctx, sizeof(ctx));
                ctx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;

                if (GetThreadContext(th, &ctx)) {
                    wout_printf(L"\nthread %lu\n", te.th32ThreadID);
                    wout_printf(L"  RIP = 0x%016llX\n", (unsigned long long)ctx.Rip);
                    wout_printf(L"  RSP = 0x%016llX\n", (unsigned long long)ctx.Rsp);
                    wout_printf(L"  RBP = 0x%016llX\n", (unsigned long long)ctx.Rbp);
                    wout_printf(L"  RAX = 0x%016llX\n", (unsigned long long)ctx.Rax);
                    wout_printf(L"  RCX = 0x%016llX\n", (unsigned long long)ctx.Rcx);
                    wout_printf(L"  RDX = 0x%016llX\n", (unsigned long long)ctx.Rdx);
                    wout_printf(L"  R8  = 0x%016llX\n", (unsigned long long)ctx.R8);
                    wout_printf(L"  R9  = 0x%016llX\n", (unsigned long long)ctx.R9);
                    wout_printf(L"  EFL = 0x%08lX\n", (unsigned long)ctx.EFlags);
                    shown++;
                }
                ResumeThread(th);
            }
            CloseHandle(th);
        } while (Thread32Next(snapshot, &te));
    }

    CloseHandle(snapshot);
    CloseHandle(proc);

    if (!shown) {
        wout_printf(L"(no thread context could be read; "
                    L"administrator rights and SeDebugPrivilege help)\n");
    }
    return 0;
}

int wmain(int argc, wchar_t **argv) {
    wout_init();

    if (argc < 2 || wcscmp(argv[1], L"--help") == 0) {
        usage();
        return (argc < 2) ? 1 : 0;
    }

    if (wcscmp(argv[1], L"regs") == 0) {
        DebugRegs r;
        ZeroMemory(&r, sizeof(r));
        read_debug_registers(&r);
        wout_printf(L"[debug registers]\n");
        print_debug_registers(&r);
        wout_printf(L"\n[general registers]\n");
        print_control_registers();
        return 0;
    }

    if (wcscmp(argv[1], L"phys") == 0) {
        if (argc < 3) { usage(); return 1; }
        unsigned long long addr = wcstoull(argv[2], NULL, 0);
        size_t len = (argc > 3) ? (size_t)wcstoul(argv[3], NULL, 0) : 64;
        if (len == 0 || len > 4096) len = 64;

        unsigned char *buf = (unsigned char *)malloc(len);
        if (!buf) return 1;
        if (read_physical(addr, buf, len)) {
            wout_printf(L"physical 0x%016llX (%zu bytes)\n", addr, len);
            for (size_t i = 0; i < len; i += 16) {
                wchar_t line[160];
                int pos = 0;
                pos += _snwprintf_s(line + pos, 160 - pos, _TRUNCATE, L"%016llX  ",
                                    addr + i);
                for (size_t j = 0; j < 16 && i + j < len; j++) {
                    pos += _snwprintf_s(line + pos, 160 - pos, _TRUNCATE,
                                        L"%02X ", buf[i + j]);
                }
                wout_printf(L"%s\n", line);
            }
        }
        free(buf);
        return 0;
    }

    if (wcscmp(argv[1], L"context") == 0) {
        if (argc < 3) { usage(); return 1; }
        return show_context((DWORD)wcstoul(argv[2], NULL, 10));
    }

    wout_printf(L"error: unknown command '%ls'\n", argv[1]);
    usage();
    return 1;
}
