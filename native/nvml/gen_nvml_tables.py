#!/usr/bin/env python3
"""Stage 149: the two NVML 620.70.06 data tables our NVML module must answer with, read from NVIDIA's own
libnvidia-ml.so.620.70.06 (sha256 pinned below) and written to native/nvml/nvml_tables.h. Nothing is typed by hand.

1. cDeviceGetChipInformation's (architecture, implementation) -> chipId table (op +0xc0 at VA 0xb5670): 0x4a entries
   of {u32 arch, u32 impl, u32 chip} (VA 0x1df3c0 in 620.70.06), searched linearly, a miss gives 0xFFFFFFFF.
2. The layout of the export table nvmlInternalGetExportTable hands out for 6c3efec4-8fc9-4e6c-a327-ee696e12f7c4
   (VA 0x2676c0, its uuid at VA 0x1cd560): slot 0 is its byte size, every other slot either holds a function
   (an R_X86_64_RELATIVE relocation) or is NULL. We keep the same size, the same NULL slots, and only slot
   0x808/8 (tsapiDeviceGetChipArchitectureID, VA 0xa5eb0) is implemented; every other function slot answers
   NVML_ERROR_NOT_SUPPORTED.
The RM architecture -> NVML architecture mapping (two steps: cDeviceGetChipInformation's switch, VA 0xb53de..0xb5659,
then tsapi nvmlDeviceGetArchitecture's 14-entry table at VA 0x1dd7c0) is checked here against the binary too.
Usage: gen_nvml_tables.py <libnvidia-ml.so.620.70.06 or .620.85.02> [out.h]"""
import hashlib, struct, sys
from pathlib import Path

# Where each pinned NVML keeps the tables (VAs read from that binary). 620.85.02 (20-dic): the same 74 chips, the same
# 14-entry architecture table, the same export table (0x9b8 bytes, the same 247 of 310 function slots) at other VAs,
# found by their contents and the relocations that point at them; the family switch holds the same immediates.
PINS = {
    '1b310cec5baddefef24c0d4b6cec982f1a58e2cc77454de7f7da9809bd9e9ad3': dict(
        version='620.70.06', chip=0x1df3c0, etbl=0x2676c0, uuid=0x1cd560, pairs=0x267680, arch=0x1dd7c0,
        rw_delta=0x1000, code=(0xb53de, 0xb5660), chip_arch_fn=0xa5eb0),
    '9338cf6d392c5c51e94e0fcccbeb2d61914029867c46b24347311a48093faf98': dict(
        version='620.85.02', chip=0x1ccda0, etbl=0x255700, uuid=0x1bb530, pairs=0x2556c0, arch=0x1cb240,
        rw_delta=None, code=(0xabb70, 0xabe00), chip_arch_fn=0x9d680),
}
CHIP_N, ETBL_SIZE = 0x4a, 0x9b8
CHIP_ARCH_SLOT = 0x808
# cDeviceGetChipInformation, VA 0xb53de..0xb5659: RM architecture -> internal family (dev+0x710)
FAMILY = {0x100: 5, 0xe0: 5, 0xf0: 5, 0x110: 6, 0x120: 6, 0x130: 7, 0x140: 8, 0x150: 8, 0x160: 9, 0x170: 0xa,
          0x190: 0xb, 0x180: 0xc, 0x1a0: 0xd, 0x1b0: 0xd, 0x1c0: 0x10, 0xe0000023: 0xe}

def main():
    src = Path(sys.argv[1]); out = Path(sys.argv[2]) if len(sys.argv) > 2 else Path(__file__).with_name('nvml_tables.h')
    d = src.read_bytes()
    SHA = hashlib.sha256(d).hexdigest()
    if SHA not in PINS: sys.exit(f'{src}: sha256 is not a pinned NVML ({", ".join(p["version"] for p in PINS.values())})')
    P = PINS[SHA]
    CHIP_VA, ETBL_VA, ETBL_UUID_VA, PAIRS_VA, ARCH_TABLE_VA = P['chip'], P['etbl'], P['uuid'], P['pairs'], P['arch']
    # file offset of a VA in the RW segment, from the program headers
    phoff = struct.unpack_from('<Q', d, 0x20)[0]; phe, phn = struct.unpack_from('<HH', d, 0x36)
    loads = [struct.unpack_from('<IIQQQQQQ', d, phoff + i * phe) for i in range(phn)]
    def va_off(va):
        for q in loads:
            if q[0] == 1 and q[3] <= va < q[3] + q[6]: return va - q[3] + q[2]
        sys.exit(f'VA 0x{va:x} in no segment')
    RW_DELTA = ETBL_VA - va_off(ETBL_VA)
    # immediates of the switch, so FAMILY cannot drift from the code it describes
    code = d[P['code'][0]:P['code'][1]]
    for arch in FAMILY:
        if arch in (0xe0, 0xf0): continue   # handled by "and $-0x11, arch; cmp $0xe0" at 0xb5540
        imm = struct.pack('<I', arch)
        if imm not in code: sys.exit(f'arch 0x{arch:x} not in cDeviceGetChipInformation')
    if bytes.fromhex('4183e5ef') not in code: sys.exit('andl $-0x11 (0xe0/0xf0 -> family 5) not in cDeviceGetChipInformation')
    arch_table = struct.unpack_from('<14I', d, va_off(ARCH_TABLE_VA))
    chips = [struct.unpack_from('<3I', d, va_off(CHIP_VA) + 12 * i) for i in range(CHIP_N)]
    # relocations
    shoff = struct.unpack_from('<Q', d, 0x28)[0]; shentsize, shnum = struct.unpack_from('<HH', d, 0x3a)
    rel = {}
    for i in range(shnum):
        s = struct.unpack_from('<IIQQQQIIQQ', d, shoff + i * shentsize)
        if s[1] == 4:   # SHT_RELA
            for j in range(s[5] // 24):
                off, info, add = struct.unpack_from('<QQq', d, s[4] + j * 24)
                rel[off] = (info & 0xffffffff, add)
    pairs = [rel.get(PAIRS_VA + 8 * k) for k in range(6)]
    if not pairs[0] or pairs[0][1] != ETBL_UUID_VA or not pairs[1] or pairs[1][1] != ETBL_VA: sys.exit('export table pair moved')
    uuid = d[va_off(ETBL_UUID_VA):va_off(ETBL_UUID_VA) + 16]
    if uuid.hex() != 'c4fe3e6cc98f6c4ea327ee696e12f7c4': sys.exit('export table uuid differs')
    if struct.unpack_from('<Q', d, ETBL_VA - RW_DELTA)[0] != ETBL_SIZE: sys.exit('export table size slot differs')
    slots = []
    for k in range(1, ETBL_SIZE // 8):
        r = rel.get(ETBL_VA + 8 * k)
        if r:
            if r[0] not in (1, 8): sys.exit(f'slot {k}: relocation type {r[0]}')   # R_X86_64_64 (a named tsapi) or RELATIVE
            slots.append(1)
        else:
            if struct.unpack_from('<Q', d, ETBL_VA + 8 * k - RW_DELTA)[0]: sys.exit(f'slot {k}: non-relocated value')
            slots.append(0)
    if rel.get(ETBL_VA + CHIP_ARCH_SLOT, (0, 0))[1] != P['chip_arch_fn']: sys.exit('slot 0x808 is not tsapiDeviceGetChipArchitectureID')
    L = [f'/* Generated by gen_nvml_tables.py from libnvidia-ml.so.{P["version"]}', f' * sha256 {SHA}. Do not edit. */',
         '#ifndef NVG_NVML_TABLES_H', '#define NVG_NVML_TABLES_H', '#include <stdint.h>',
         f'/* cDeviceGetChipInformation (architecture, implementation) -> chipId, VA 0x{CHIP_VA:x} */',
         f'#define NVG_NVML_CHIPS {CHIP_N}u',
         'static const struct { uint32_t arch, impl, chip; } nvg_nvml_chips[NVG_NVML_CHIPS] = {']
    for i in range(0, CHIP_N, 4):
        L.append('    ' + ' '.join(f'{{0x{a:x}u,0x{b:x}u,0x{c:x}u}},' for a, b, c in chips[i:i + 4]))
    L += ['};', '/* RM architecture -> internal family (cDeviceGetChipInformation); other values -> 0xFFFFFFFF */',
          f'#define NVG_NVML_FAMILIES {len(FAMILY)}u',
          'static const struct { uint32_t arch, family; } nvg_nvml_families[NVG_NVML_FAMILIES] = {']
    L.append('    ' + ' '.join(f'{{0x{a:x}u,0x{f:x}u}},' for a, f in FAMILY.items()))
    L += ['};', f'/* tsapi nvmlDeviceGetArchitecture: NVML architecture = table[family - 5] when family - 5 <= 13, VA 0x{ARCH_TABLE_VA:x} */',
          'static const uint32_t nvg_nvml_arch_by_family[14] = {' + ','.join(f'0x{x:x}u' for x in arch_table) + '};',
          f'/* nvmlInternalGetExportTable 6c3efec4-8fc9-4e6c-a327-ee696e12f7c4 (VA 0x{ETBL_VA:x}): slot 0 holds the size,',
          ' * slot k (k >= 1) holds a function in NVIDIA\'s table when bit k-1 is set, NULL otherwise. */',
          f'#define NVG_NVML_ETBL_BYTES 0x{ETBL_SIZE:x}u',
          f'#define NVG_NVML_ETBL_CHIP_ARCH_SLOT (0x{CHIP_ARCH_SLOT:x}u / 8u)',
          'static const uint8_t nvg_nvml_etbl_uuid[16] = {' + ','.join(f'0x{b:02x}' for b in uuid) + '};']
    bits = bytearray((len(slots) + 7) // 8)
    for k, v in enumerate(slots):
        if v: bits[k // 8] |= 1 << (k % 8)
    L.append(f'static const uint8_t nvg_nvml_etbl_present[{len(bits)}] = {{')
    for i in range(0, len(bits), 16): L.append('    ' + ','.join(f'0x{b:02x}' for b in bits[i:i + 16]) + ',')
    L += ['};', f'/* {sum(slots)} function slots, {len(slots) - sum(slots)} NULL slots */', '#endif', '']
    out.write_text('\n'.join(L))
    print(f'{out}: {CHIP_N} chips, {sum(slots)}/{len(slots)} export slots')

if __name__ == '__main__': main()
