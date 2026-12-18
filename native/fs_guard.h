/* Stack-protector guard for guest code on a host without an FS base.
 *
 * Linux x86-64 code built with -fstack-protector reads its canary from the thread control block at %fs:0x28.
 * Darwin x86-64 gives user code no FS base, so that read faults at address 0x28. The vendor library is not touched:
 * the fault is taken, the one instruction is carried out with this process's canary, and execution resumes after it.
 * Only the exact forms a compiler emits for the guard are accepted, only inside ranges registered by the loader. */
#ifndef NVG_FS_GUARD_H
#define NVG_FS_GUARD_H
#include <stdint.h>
#include <stddef.h>
/* Pure decoder/executor. regs: rax rcx rdx rbx rsp rbp rsi rdi r8..r15. Returns the instruction length, 0 if the
 * bytes at ip (at least 10 readable) are not a guard access. */
unsigned nvg_fsguard_step(const uint8_t *ip, uint64_t canary, uint64_t regs[16], uint64_t *rflags);
/* Loader: code of a module that imports __stack_chk_fail. Installs the handler on first use. 0 or an errno. */
int nvg_fsguard_register(uintptr_t base, size_t size);
/* Fault entry (also the test seam): 0 when the fault was a guard access and the context was advanced. */
int nvg_fsguard_fault(uintptr_t addr, void *ucontext);
uint64_t nvg_fsguard_canary(void);
unsigned long nvg_fsguard_served(void);
#endif
