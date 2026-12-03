#!/usr/bin/env python3
"""Select the adapter for a set of NVIDIA libraries, or refuse. Never assumes offsets carry over.

usage: check.py <lib dir> [--probe]
Verifies SHA-256 of every library in the manifest; with --probe (Linux x86-64 only) also checks,
by calling the unmodified libraries, the GLV UUID, the GLSPIRVC key and its slot offsets.
Exit 0 = exact adapter match, 1 = no adapter (unknown build: do not use the NVVM path).
"""
import ctypes, hashlib, json, sys
from pathlib import Path

def sha(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for c in iter(lambda: f.read(1 << 20), b''): h.update(c)
    return h.hexdigest()

def main():
    d = Path(sys.argv[1]); probe = '--probe' in sys.argv
    for man in sorted(Path(__file__).parent.glob('*.json')):
        m = json.loads(man.read_text())
        bad = [n for n, h in m['libs_sha256'].items() if not (d / n).exists() or sha(d / n) != h]
        if bad:
            print(f'{man.name}: no ({", ".join(bad)})'); continue
        if probe:
            glv = ctypes.CDLL(str(d / ('libnvidia-glvkspirv.so.' + m['driver'])))
            look = getattr(glv, m['glv_lookup_symbol']); look.restype = ctypes.c_void_p; look.argtypes = [ctypes.c_char_p]
            buf = ctypes.create_string_buffer(16); ctypes.CFUNCTYPE(None, ctypes.c_void_p)(look(b'GLVGetUUID'))(buf)
            assert buf.raw.hex() == m['glv_uuid'], 'GLV UUID mismatch'
            gc = ctypes.CDLL(str(d / ('libnvidia-gpucomp.so.' + m['driver'])))
            f = gc.nvGetCompilerInterface; f.restype = ctypes.c_int
            f.argtypes = [ctypes.c_uint64, ctypes.POINTER(ctypes.c_uint64 * 2), ctypes.POINTER(ctypes.c_void_p)]
            spec = m['gpucomp_interfaces']['GLSPIRVC']; out = ctypes.c_void_p()
            key = (ctypes.c_uint64 * 2)(*[int(k, 16) for k in spec['key']])
            assert f(int.from_bytes(b'GLSPIRVC', 'big'), ctypes.byref(key), ctypes.byref(out)) == 0, 'GLSPIRVC key refused'
            class DlInfo(ctypes.Structure):
                _fields_ = [('fname', ctypes.c_char_p), ('fbase', ctypes.c_void_p), ('sname', ctypes.c_char_p), ('saddr', ctypes.c_void_p)]
            info = DlInfo(); ctypes.CDLL(None).dladdr(ctypes.cast(f, ctypes.c_void_p), ctypes.byref(info))
            slots = (ctypes.c_void_p * len(spec['slot_offsets'])).from_address(out.value)
            got = [hex(s - info.fbase) for s in slots]
            assert got == spec['slot_offsets'], f'slot offsets differ: {got}'
        print(f'{man.name}: match'); return 0
    print('no adapter for these libraries: NVVM path disabled'); return 1

if __name__ == '__main__':
    sys.exit(main())
