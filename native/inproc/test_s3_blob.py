#!/usr/bin/env python3
"""Host test of nvg_s3_blob.c (no GPU): the blob it builds from the CPU-compiled NVuc of pb6 (z1.nvuc, absolute
section pointers as the compiler returns them) must decode, with any zstd decoder, to the same bytes as pb_blob.py
build, which made the z1.bin that ran 4096/4096 on the RTX 5050 (pb6): with x1's state as template, byte for byte;
with the built-in compute state, the same except the 12 unchecked hash bytes at state +0x2a8 (pb4). pb12's vertex and
fragment exports and pb31's mesh pipeline exports (air2nvvm's mt and mt2, with their fragment) rebuilt with the built-in
graphics state.
usage: test_s3_blob.py <s3_blob_tool>"""
import os
import subprocess
import sys
import tempfile

X = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
sys.path.insert(0, os.path.join(X, 'shader', 'nvvm_graphics', 'tools'))
B = os.path.join(X, 'shader', 'nvvm_graphics', 'pb', 'payload', 'blobs')


def main():
    tool = sys.argv[1]
    try:
        import pb_blob
    except ImportError as e:   # zstandard missing: the C-only checks still run
        pb_blob = None
        print(f'test_s3_blob: zstd cross-check skipped ({e})')
    t = tempfile.mkdtemp()
    run = lambda *a: subprocess.run([tool, *a], check=True)   # noqa: E731
    uc = os.path.join(B, 'z1.nvuc')
    run('build', uc, '64,1,1', f'{t}/synth.bin')
    run('inner', f'{t}/synth.bin', f'{t}/synth.raw')
    raw = open(f'{t}/synth.raw', 'rb').read()
    PAD = 4096   # NVG_S3_PAD
    assert raw[:8] == b'NVDANVVM' and len(raw) == 8 + 880 + 748 + PAD and raw[-PAD:] == bytes(PAD), len(raw)
    raw = raw[:-PAD]
    if pb_blob:
        ref = pb_blob.inflate(open(os.path.join(B, 'z1.bin'), 'rb').read())
        import zstandard
        dec = zstandard.ZstdDecompressor().decompress(open(f'{t}/synth.bin', 'rb').read()[4:])
        assert dec == raw + bytes(PAD), 'zstd decodes the raw-block frame differently'
        h = 8 + 880 + 0x2a8
        assert raw[:h] == ref[:h] and raw[h + 12:] == ref[h + 12:], 'built-in state differs from x1 beyond the hash'
        assert raw[h:h + 12] == bytes(12)
        _, _, st, _ = pb_blob.parts(pb_blob.inflate(open(os.path.join(B, 'x1.bin'), 'rb').read()))
        open(f'{t}/x1.state', 'wb').write(st)
        run('build', uc, '64,1,1', f'{t}/tpl.bin', f'{t}/x1.state')
        dec = zstandard.ZstdDecompressor().decompress(open(f'{t}/tpl.bin', 'rb').read()[4:])
        assert dec == ref + bytes(PAD), 'template blob differs from pb_blob.py build (z1.bin) and the padding'
        print('test_s3_blob: z1 rebuilt in C equals pb6 z1.bin (template) and differs only in the hash (built-in state)')
    # pb9's u2 (s1's NVuc, the built-in state with only the threadgroup bytes) is what build makes with tg=256
    if pb_blob:
        _, n1, _, _ = pb_blob.parts(pb_blob.inflate(open(os.path.join(B, 's1.bin'), 'rb').read()))
        open(f'{t}/s1.nvuc', 'wb').write(n1)
        run('build', f'{t}/s1.nvuc', '64,1,1', f'{t}/u2.bin', 'tg=256')
        run('inner', f'{t}/u2.bin', f'{t}/u2.raw')
        u2 = pb_blob.inflate(open(os.path.join(B, 'u2.bin'), 'rb').read())
        assert open(f'{t}/u2.raw', 'rb').read() == u2 + bytes(PAD), 'tg=256 differs from pb9 u2 (and the padding)'
        print('test_s3_blob: s1 with tg=256 equals pb9 u2 (4096/4096 on the RTX 5050)')
    # pb12's vertex and fragment exports, rebuilt from their NVuc with the built-in graphics state: the same bytes
    # but the hash, the tail words and the GLVC tail
    if pb_blob:
        for name, stage, slot in (('gfx-0', 2, 1), ('gfx-1', 1, 0), ('dmt-0', 2, 1), ('dmt-1', 9, 7), ('dmt2-0', 2, 1), ('dmt2-1', 9, 7), ('ctk-0', 10, 6),
                                  ('dprim-1', 9, 7)):   # pb36: per-primitive outputs, section kind 77
            i = name
            _, nv, st, _ = pb_blob.parts(pb_blob.inflate(open(os.path.join(B, f'{name}.bin'), 'rb').read()))
            assert open(os.path.join(B, f'{name}.key'), 'rb').read()[16:] == slot.to_bytes(4, 'little'), f'{name} key slot'
            assert int.from_bytes(nv[0x10:0x12], 'little') == stage
            open(f'{t}/g{i}.nvuc', 'wb').write(nv)
            run('gfx', f'{t}/g{i}.nvuc', f'{t}/g{i}.bin')
            run('inner', f'{t}/g{i}.bin', f'{t}/g{i}.raw')
            raw = open(f'{t}/g{i}.raw', 'rb').read()
            assert raw[-PAD:] == bytes(PAD)
            mine = raw[8 + len(nv):-PAD]
            want = bytearray(st[:748])
            for o in (0x2a8, 0x2ac, 0x2b0, 0x2d0, 0x2d8, 0x2e0):
                want[o:o + 4] = bytes(4)
            assert raw[8:8 + len(nv)] == nv and mine == bytes(want), f'{name} rebuilt differs'
            # a graphics NVuc is not a compute blob
            assert subprocess.run([tool, 'build', f'{t}/g{i}.nvuc', '64,1,1', f'{t}/x.bin'], stderr=subprocess.DEVNULL).returncode == 1
        print('test_s3_blob: pb12 vertex/fragment, pb31 mesh/fragment, pb35 task and pb36 per-primitive mesh exports rebuilt (graphics state equal but hash and tail)')
    # an NVuc of an unknown stage or format, or with a section kind no export carried, is refused
    b = bytearray(open(uc, 'rb').read())
    b[0x10] = 99   # no such stage (+0x12, the card's generation, is not checked: test_s3_state.c)
    open(f'{t}/f1.nvuc', 'wb').write(b)
    assert subprocess.run([tool, 'build', f'{t}/f1.nvuc', '64,1,1', f'{t}/x.bin'], stderr=subprocess.DEVNULL).returncode == 1
    b = bytearray(open(uc, 'rb').read())
    b[0x10] = 3
    open(f'{t}/vs.nvuc', 'wb').write(b)
    assert subprocess.run([tool, 'build', f'{t}/vs.nvuc', '64,1,1', f'{t}/x.bin'], stderr=subprocess.DEVNULL).returncode == 1
    b = bytearray(open(uc, 'rb').read())
    b[0x20:0x24] = (99).to_bytes(4, 'little')
    open(f'{t}/k99.nvuc', 'wb').write(b)
    assert subprocess.run([tool, 'build', f'{t}/k99.nvuc', '64,1,1', f'{t}/x.bin'], stderr=subprocess.DEVNULL).returncode == 1
    run('key', '11' * 16 + '22' * 16, f'{t}/k')
    assert open(f'{t}/k', 'rb').read() == b'\x11' * 16 + b'\x05\0\0\0'
    run('key', '11' * 16 + '22' * 16, f'{t}/k', 'fragment')   # pb12: the fragment binary's key ends in 1, the vertex's in 0
    assert open(f'{t}/k', 'rb').read() == b'\x11' * 16 + b'\x01\0\0\0'
    run('key', '11' * 16 + '22' * 16, f'{t}/k', 'mesh')       # pb31: a mesh binary's key ends in 7
    assert open(f'{t}/k', 'rb').read() == b'\x11' * 16 + b'\x07\0\0\0'
    run('key', '11' * 16 + '22' * 16, f'{t}/k', 'task')       # pb35: a task binary's key ends in 6
    assert open(f'{t}/k', 'rb').read() == b'\x11' * 16 + b'\x06\0\0\0'
    print('test_s3_blob PASS')


if __name__ == '__main__':
    main()
