// SPDX-License-Identifier: GPL-2.0-or-later
// For tests with D1_EBOOT (the executable of build 56578): pieces of the game's own code, at their own addresses, on made-up data.
#pragma once
#include "../src/d1.h"
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

#ifndef EB
#define EB 0x400000ull
#endif
static int load_page(FILE* f, u32 va) {
    static u64 done[64];
    static unsigned n;
    u64 addr = (EB + va) & ~0xFFFFull;
    for (unsigned i = 0; i < n; i++)
        if (done[i] == addr) return 1;
    if (mmap((void*)addr, 0x10000, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != (void*)addr) return 0;
    assert(n < 64);
    done[n++] = addr;
    if (addr - EB >= 0x18D0000) return 1;  // data: zero
    assert(!fseek(f, (long)(0x4000 + addr - EB), SEEK_SET) && fread((void*)addr, 1, 0x10000, f) == 0x10000);
    return 1;
}
// Runs a piece of a function with these registers: a jmp r14 stands behind it (1), or a jmp r13 where it may branch to (2).
// A piece that needs r14 itself gets it, and ends in a jmp r15.
typedef struct { u64 rsp_was, r12, r13, r15, rbp, rax, rsp, entry, r14; } Piece;
int run_piece(Piece* p);
__asm__(".text\n"
        "run_piece:\n"
        "  push %rbx; push %rbp; push %r12; push %r13; push %r14; push %r15; push %rsi; push %rdi\n"
        "  sub $160, %rsp\n"  // xmm6 to 15 are the caller's on Windows, and the game's code uses them
        "  movups %xmm6, 0(%rsp)\n"
        "  movups %xmm7, 16(%rsp)\n"
        "  movups %xmm8, 32(%rsp)\n"
        "  movups %xmm9, 48(%rsp)\n"
        "  movups %xmm10, 64(%rsp)\n"
        "  movups %xmm11, 80(%rsp)\n"
        "  movups %xmm12, 96(%rsp)\n"
        "  movups %xmm13, 112(%rsp)\n"
        "  movups %xmm14, 128(%rsp)\n"
        "  movups %xmm15, 144(%rsp)\n"
#ifdef _WIN32
        "  mov %rcx, %rbx\n"
#else
        "  mov %rdi, %rbx\n"
#endif
        "  mov %rsp, 0(%rbx)\n"
        "  mov 8(%rbx), %r12; mov 16(%rbx), %r13; mov 24(%rbx), %r15; mov 32(%rbx), %rbp; mov 40(%rbx), %rax\n"
        "  lea 1f(%rip), %r14\n"
        "  cmpq $0, 64(%rbx); jz 5f; mov %r14, %r15; mov 64(%rbx), %r14\n"
        "5:test %r13, %r13; jnz 3f; lea 2f(%rip), %r13\n"
        "3:mov 48(%rbx), %rsp\n"
        "  jmp *56(%rbx)\n"
        "1:mov $1, %eax; jmp 4f\n"
        "2:mov $2, %eax\n"
        "4:mov 0(%rbx), %rsp\n"
        "  movups 0(%rsp), %xmm6\n"
        "  movups 16(%rsp), %xmm7\n"
        "  movups 32(%rsp), %xmm8\n"
        "  movups 48(%rsp), %xmm9\n"
        "  movups 64(%rsp), %xmm10\n"
        "  movups 80(%rsp), %xmm11\n"
        "  movups 96(%rsp), %xmm12\n"
        "  movups 112(%rsp), %xmm13\n"
        "  movups 128(%rsp), %xmm14\n"
        "  movups 144(%rsp), %xmm15\n"
        "  add $160, %rsp\n"
        "  pop %rdi; pop %rsi; pop %r15; pop %r14; pop %r13; pop %r12; pop %rbp; pop %rbx\n"
        "  ret\n");
static const u8 k_jmp_r14[] = {0x41, 0xFF, 0xE6}, k_jmp_r13[] = {0x41, 0xFF, 0xE5}, k_jmp_r15[] = {0x41, 0xFF, 0xE7};
static void put_code(u32 va, const void* code, u32 n) {
    assert(!mprotect((void*)((EB + va) & ~0xFFFull), 0x2000, PROT_READ | PROT_WRITE | PROT_EXEC));
    memcpy((void*)(EB + va), code, n);
}
static _Alignas(32) u8 g_stack[0x4000];
// The 64 KiB around each of these. 0: something else is at one of the addresses in this process.
static int load_code(const char* path, const u32* va, unsigned n) {
    FILE* f = fopen(path, "rb");
    assert(f);
    int ok = 1;
    for (unsigned i = 0; ok && i < n; i++) ok = load_page(f, va[i]) && load_page(f, va[i] + 0x200);
    fclose(f);
    return ok;
}
