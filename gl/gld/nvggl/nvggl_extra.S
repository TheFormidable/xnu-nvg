// SPDX-License-Identifier: GPL-3.0-only
// Stubs for the GL entry points OpenGL.framework does not export (nvggl_extra.h): each keeps the argument registers, calls
// nvggl_extra_enter (NVIDIA's context of the current CGL context, as every exported call gets) and jumps to NVIDIA's
// function in nvggl_extra_fp[i]; stack arguments are untouched. Stub i is at nvggl_extra_stubs + 16 * i.
#ifdef __APPLE__
#define SYM(x) _##x
#define HIDDEN(x) .private_extern SYM(x)
#else
#define SYM(x) x
#define HIDDEN(x) .hidden x
#endif
    .text
    .p2align 4
    .globl SYM(nvggl_extra_stubs)
    HIDDEN(nvggl_extra_stubs)
SYM(nvggl_extra_stubs):
    .set slot, 0
    .rept 2048
    .p2align 4
    movl $slot, %r11d
    jmp Lcommon
    .set slot, slot + 1
    .endr
    .p2align 4
Lcommon:
    pushq %rbp
    movq %rsp, %rbp
    pushq %rdi
    pushq %rsi
    pushq %rdx
    pushq %rcx
    pushq %r8
    pushq %r9
    pushq %rax
    pushq %r11
    subq $128, %rsp
    movdqa %xmm0, 0(%rsp)
    movdqa %xmm1, 16(%rsp)
    movdqa %xmm2, 32(%rsp)
    movdqa %xmm3, 48(%rsp)
    movdqa %xmm4, 64(%rsp)
    movdqa %xmm5, 80(%rsp)
    movdqa %xmm6, 96(%rsp)
    movdqa %xmm7, 112(%rsp)
    call SYM(nvggl_extra_enter)
    movdqa 0(%rsp), %xmm0
    movdqa 16(%rsp), %xmm1
    movdqa 32(%rsp), %xmm2
    movdqa 48(%rsp), %xmm3
    movdqa 64(%rsp), %xmm4
    movdqa 80(%rsp), %xmm5
    movdqa 96(%rsp), %xmm6
    movdqa 112(%rsp), %xmm7
    addq $128, %rsp
    popq %r11
    popq %rax
    popq %r9
    popq %r8
    popq %rcx
    popq %rdx
    popq %rsi
    popq %rdi
    popq %rbp
    leaq SYM(nvggl_extra_fp)(%rip), %r10
    jmpq *(%r10,%r11,8)
#ifndef __APPLE__
    .section .note.GNU-stack,"",@progbits
#endif
