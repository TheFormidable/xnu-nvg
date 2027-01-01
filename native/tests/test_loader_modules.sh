#!/usr/bin/env bash
# The loader's own steps, on any computer: outside macOS, over stand-ins of the few Darwin declarations it names.
set -eu
cd "$(dirname "$0")"
out=$(mktemp -d); trap 'rm -rf "$out"' EXIT
flags=(-std=gnu11 -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-variable -Wno-deprecated-declarations -O2 '-DNVG_DEFAULT_DRIVER_VERSION="0"' -pthread)
if [ "$(uname -s)" != Darwin ]; then
  mkdir -p "$out/mach" "$out/mach-o" "$out/CommonCrypto"
  cat > "$out/CommonCrypto/CommonDigest.h" <<'H'
#pragma once
#include <stdint.h>
#include <string.h>
typedef unsigned CC_LONG;
typedef struct { uint64_t h; } CC_SHA256_CTX;   /* any digest does: the test makes its sums with the loader's own function */
static inline int CC_SHA256_Init(CC_SHA256_CTX *c) { c->h = 0xcbf29ce484222325u; return 1; }
static inline int CC_SHA256_Update(CC_SHA256_CTX *c, const void *p, CC_LONG n) { const unsigned char *b = p; while (n--) c->h = (c->h ^ *b++) * 0x100000001b3u; return 1; }
static inline int CC_SHA256_Final(unsigned char *o, CC_SHA256_CTX *c) { for (int i = 0; i < 4; i++) memcpy(o + 8 * i, &c->h, 8); return 1; }
static inline unsigned char *CC_SHA256(const void *p, CC_LONG n, unsigned char *o) { CC_SHA256_CTX c; CC_SHA256_Init(&c); CC_SHA256_Update(&c, p, n); CC_SHA256_Final(o, &c); return o; }
H
  cat > "$out/mach/mach.h" <<'H'
#include <stdint.h>
typedef struct { uint64_t limit_bytes_remaining; } task_vm_info_data_t;
typedef unsigned mach_msg_type_number_t; typedef int *task_info_t;
#define TASK_VM_INFO 22
#define TASK_VM_INFO_COUNT 2u
#define TASK_VM_INFO_REV4_COUNT 2u
static inline int mach_task_self(void) { return 0; }
static inline int task_info(int t, int f, task_info_t i, mach_msg_type_number_t *c) { (void)t; (void)f; (void)i; (void)c; return 1; }
H
  cat > "$out/mach-o/loader.h" <<'H'
#include <stdint.h>
#include <sys/types.h>
#define MH_MAGIC_64 0xfeedfacfu
#define CPU_TYPE_X86_64 0x01000007
#define LC_SEGMENT_64 0x19u
#define LC_CODE_SIGNATURE 0x1du
struct mach_header_64 { uint32_t magic; int cputype, cpusubtype; uint32_t filetype, ncmds, sizeofcmds, flags, reserved; };
struct load_command { uint32_t cmd, cmdsize; };
struct segment_command_64 { uint32_t cmd, cmdsize; char segname[16]; uint64_t vmaddr, vmsize, fileoff, filesize; int maxprot, initprot; uint32_t nsects, flags; };
struct section_64 { char sectname[16], segname[16]; uint64_t addr, size; uint32_t offset, align, reloff, nreloc, flags, reserved1, reserved2, reserved3; };
struct linkedit_data_command { uint32_t cmd, cmdsize, dataoff, datasize; };
typedef struct { off_t fs_file_start; void *fs_blob_start; size_t fs_blob_size; } fsignatures_t;
#define F_ADDFILESIGS_RETURN 97
#define getprogname() program_invocation_short_name
#define _CS_DARWIN_USER_TEMP_DIR 65537
#define _CS_DARWIN_USER_CACHE_DIR 65538
H
  flags+=(-D_GNU_SOURCE "-I$out" -Wno-format-truncation)   # gcc only; the loader's own build is clang
fi
${CC:-cc} "${flags[@]}" test_loader_modules.c -ldl -o "$out/t"
"$out/t"
