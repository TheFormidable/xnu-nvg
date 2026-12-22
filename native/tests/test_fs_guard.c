#define _GNU_SOURCE
#include "../fs_guard.h"
#include <stdio.h>
#include <string.h>
#include <signal.h>
#if defined(__APPLE__)
#include <sys/ucontext.h>
#include <sys/mman.h>
#define R(uc, linux_name, apple_name) ((uc).uc_mcontext->__ss.apple_name)
#else
#include <ucontext.h>
#define R(uc, linux_name, apple_name) ((uc).uc_mcontext.gregs[linux_name])
#endif
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
/* executable bytes for the handler test live in a registered array (never run: only the context is advanced) */
static uint8_t code[32] = { 0x64,0x48,0x8b,0x04,0x25,0x28,0,0,0,  0x64,0x48,0x33,0x14,0x25,0x28,0,0,0, 0x90 };
int main(void) {
    uint64_t g[16], fl; const uint64_t C = 0x1122334455667700ull;
    /* mov %fs:0x28,%rax */
    memset(g, 0, sizeof g); fl = 0x246;
    CHECK(nvg_fsguard_step((const uint8_t *)"\x64\x48\x8b\x04\x25\x28\0\0\0\x90", C, g, &fl) == 9 && g[0] == C && fl == 0x246);
    /* mov %fs:0x28,%r12 (REX.WR) */
    memset(g, 0, sizeof g);
    CHECK(nvg_fsguard_step((const uint8_t *)"\x64\x4c\x8b\x24\x25\x28\0\0\0\x90", C, g, &fl) == 9 && g[12] == C && !g[4]);
    /* xor %fs:0x28,%rdx: equal gives ZF PF, clears CF OF */
    memset(g, 0, sizeof g); g[2] = C; fl = 0x8d5 | 0x200;
    CHECK(nvg_fsguard_step((const uint8_t *)"\x64\x48\x33\x14\x25\x28\0\0\0\x90", C, g, &fl) == 9 && g[2] == 0 && fl == (0x200 | 0x44));
    g[2] = C ^ 0x8000000000000001ull; fl = 0;
    CHECK(nvg_fsguard_step((const uint8_t *)"\x64\x48\x33\x14\x25\x28\0\0\0\x90", C, g, &fl) == 9 && g[2] == 0x8000000000000001ull && fl == 0x80);
    /* sub %fs:0x28,%rcx */
    g[1] = C; fl = 0;
    CHECK(nvg_fsguard_step((const uint8_t *)"\x64\x48\x2b\x0c\x25\x28\0\0\0\x90", C, g, &fl) == 9 && g[1] == 0 && fl == 0x44);
    g[1] = 0; fl = 0;
    CHECK(nvg_fsguard_step((const uint8_t *)"\x64\x48\x2b\x0c\x25\x28\0\0\0\x90", 1, g, &fl) == 9 && g[1] == ~0ull && fl == (0x1 | 0x4 | 0x10 | 0x80));
    g[1] = 0x8000000000000000ull; fl = 0;   /* signed overflow */
    CHECK(nvg_fsguard_step((const uint8_t *)"\x64\x48\x2b\x0c\x25\x28\0\0\0\x90", 1, g, &fl) == 9 && (fl & 0x800) && !(fl & 0x81));
    /* cmp leaves the register */
    g[3] = 5; fl = 0;
    CHECK(nvg_fsguard_step((const uint8_t *)"\x64\x48\x3b\x1c\x25\x28\0\0\0\x90", 5, g, &fl) == 9 && g[3] == 5 && (fl & 0x40));
    /* refused: other offset, 32-bit operand, base register, other segment, other opcode, store to the guard */
    CHECK(!nvg_fsguard_step((const uint8_t *)"\x64\x48\x8b\x04\x25\x30\0\0\0\x90", C, g, &fl));
    CHECK(!nvg_fsguard_step((const uint8_t *)"\x64\x40\x8b\x04\x25\x28\0\0\0\x90", C, g, &fl));
    CHECK(!nvg_fsguard_step((const uint8_t *)"\x64\x48\x8b\x40\x28\x90\x90\x90\x90\x90", C, g, &fl));
    CHECK(!nvg_fsguard_step((const uint8_t *)"\x65\x48\x8b\x04\x25\x28\0\0\0\x90", C, g, &fl));
    CHECK(!nvg_fsguard_step((const uint8_t *)"\x64\x48\x89\x04\x25\x28\0\0\0\x90", C, g, &fl));
    CHECK(!nvg_fsguard_step((const uint8_t *)"\x64\x49\x8b\x04\x25\x28\0\0\0\x90", C, g, &fl));
    /* fault entry with a real ucontext */
    ucontext_t uc; memset(&uc, 0, sizeof uc);
#if defined(__APPLE__)
    _STRUCT_MCONTEXT64 mc; memset(&mc, 0, sizeof mc); uc.uc_mcontext = &mc;
#endif
    R(uc, REG_RIP, __rip) = (uintptr_t)code; R(uc, REG_RAX, __rax) = 7;
    CHECK(nvg_fsguard_fault(0x28, &uc) != 0);                 /* not registered yet */
    CHECK(nvg_fsguard_register(0, 16) != 0);
    CHECK(nvg_fsguard_register((uintptr_t)code, sizeof code) == 0 && nvg_fsguard_register((uintptr_t)code, sizeof code) == 0);
    uint64_t c = nvg_fsguard_canary();
    CHECK(c && !(c & 0xff));
    CHECK(nvg_fsguard_fault(0x30, &uc) != 0);                 /* another address */
    CHECK(nvg_fsguard_fault(0x28, &uc) == 0 && (uint64_t)R(uc, REG_RAX, __rax) == c && (uintptr_t)R(uc, REG_RIP, __rip) == (uintptr_t)code + 9);
    R(uc, REG_RDX, __rdx) = c;
    CHECK(nvg_fsguard_fault(0x28, &uc) == 0 && R(uc, REG_RDX, __rdx) == 0 && (R(uc, REG_EFL, __rflags) & 0x40) &&
          (uintptr_t)R(uc, REG_RIP, __rip) == (uintptr_t)code + 18);
    CHECK(nvg_fsguard_fault(0x28, &uc) != 0);                 /* nop: not a guard access */
    R(uc, REG_RIP, __rip) = (uintptr_t)main;
    CHECK(nvg_fsguard_fault(0x28, &uc) != 0);                 /* outside the registered code */
    CHECK(nvg_fsguard_served() == 2);
#if defined(__APPLE__) && defined(__x86_64__)
    {   /* the real thing: Darwin has no FS base, so this prologue/epilogue pair faults at 0x28 and is carried out by the handler */
        static const uint8_t fn[] = { 0x64,0x48,0x8b,0x04,0x25,0x28,0,0,0,      /* mov %fs:0x28,%rax */
                                      0x48,0x89,0xc2,                            /* mov %rax,%rdx */
                                      0x64,0x48,0x33,0x14,0x25,0x28,0,0,0,      /* xor %fs:0x28,%rdx */
                                      0x75,0x01, 0xc3,                           /* jne +1; ret */
                                      0x31,0xc0, 0xc3 };                         /* xor %eax,%eax; ret */
        uint8_t *x = mmap(NULL, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON, -1, 0);
        if (x == MAP_FAILED) printf("FS_GUARD live SKIP (no writable executable page)\n");
        else {
            memcpy(x, fn, sizeof fn);
            CHECK(nvg_fsguard_register((uintptr_t)x, 4096) == 0);
            uint64_t got = ((uint64_t (*)(void))x)();
            CHECK(got == c && nvg_fsguard_served() == 4);
            printf("FS_GUARD live %s served=%lu\n", got == c ? "PASS" : "FAIL", nvg_fsguard_served());
        }
    }
#endif
    printf(fails ? "FS_GUARD FAIL %d\n" : "FS_GUARD PASS\n", fails);
    return fails != 0;
}
