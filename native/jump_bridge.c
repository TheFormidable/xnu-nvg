/* Only the isolated worker, same thread, matching save/restore pair.
 * Guest allocation is Linux x86-64 jmp_buf (200 bytes, 8-byte alignment).
 * Its contents are opaque to guest callers. No mixed glibc/native save
 * pairs, saved signal masks, or cleanup-handler unwinding are supported.
 * Tail transfers are essential: a C wrapper would save a dead frame. */
#include <setjmp.h>
_Static_assert(sizeof(jmp_buf)<=200 && _Alignof(jmp_buf)<=8,"host jmp_buf must fit guest storage");
#if !defined(__x86_64__)
#error Intel x86-64 required
#endif
#ifdef __APPLE__
__asm__(".text\n.globl _nvg_worker_setjmp\n.p2align 4\n_nvg_worker_setjmp:\n jmp __setjmp\n"
        ".globl _nvg_worker_longjmp\n.p2align 4\n_nvg_worker_longjmp:\n jmp __longjmp\n");
#else
__asm__(".text\n.globl nvg_worker_setjmp\n.type nvg_worker_setjmp,@function\n.p2align 4\nnvg_worker_setjmp:\n jmp _setjmp@PLT\n"
        ".globl nvg_worker_longjmp\n.type nvg_worker_longjmp,@function\n.p2align 4\nnvg_worker_longjmp:\n jmp _longjmp@PLT\n"
        ".section .note.GNU-stack,\"\",@progbits\n.text\n");
#endif
