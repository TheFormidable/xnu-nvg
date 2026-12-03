#!/usr/bin/env python3
"""GLVC container (gpucomp 620.70.06, SOLID mode 3) split/join.

Layout observed from GLVSerializeGLVC output and GLVDeserializeGLVC code:
  u32 version (=4) | u32 nEntryPoints | u32 nBindingRecords | u32 bitcodeLen | u32 mode (=3) | u32 tag
  YAML document (NUL terminated): dp / glvlo / cgopts / epi / valueBindings / TypeId*
  binary tables (entry-point and binding records)
  LLVM bitcode (bitcodeLen bytes, at the very end)
usage: glvc.py split <blob> <outprefix>      -> prefix.hdr, prefix.yaml, prefix.tables, prefix.bc
       glvc.py join <outprefix> <blob>        (recomputes bitcodeLen from prefix.bc)
       glvc.py info <blob>
"""
import struct, sys

def split(b):
    ver, n_ep, n_bind, bclen, mode, tag = struct.unpack_from('<6I', b, 0)
    if ver != 4: raise SystemExit(f'unsupported GLVC version {ver}')
    yend = b.index(b'\0', 24)
    bc = b[len(b) - bclen:]
    if bc[:4] != b'BC\xc0\xde': raise SystemExit('bitcode magic not at end')
    return dict(hdr=b[:24], yaml=b[24:yend], tables=b[yend:len(b) - bclen], bc=bc,
                info=dict(version=ver, entry_points=n_ep, binding_records=n_bind, bitcode_len=bclen, mode=mode, tag=tag))

def main():
    cmd = sys.argv[1]
    if cmd == 'info':
        print(split(open(sys.argv[2], 'rb').read())['info'])
    elif cmd == 'split':
        p = split(open(sys.argv[2], 'rb').read())
        for k in ('hdr', 'yaml', 'tables', 'bc'):
            open(f'{sys.argv[3]}.{k}', 'wb').write(p[k])
        print(p['info'])
    elif cmd == 'join':
        pre = sys.argv[2]
        hdr = bytearray(open(pre + '.hdr', 'rb').read()); bc = open(pre + '.bc', 'rb').read()
        struct.pack_into('<I', hdr, 12, len(bc))
        open(sys.argv[3], 'wb').write(bytes(hdr) + open(pre + '.yaml', 'rb').read() + open(pre + '.tables', 'rb').read() + bc)
    else:
        raise SystemExit(__doc__)

if __name__ == '__main__':
    main()
