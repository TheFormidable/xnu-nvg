#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""kdk_pbzx.py PAYLOAD OUT.cpio

NVGA-A7: decode the Payload of a flat-package component (KDK.pkg/Payload in a Kernel Debug Kit) into a cpio archive.
A Payload is either gzip or Apple's pbzx: the magic 'pbzx', a big-endian 64-bit flags word, then chunks of
(64-bit uncompressed size, 64-bit stored size, data); a chunk is an xz stream when its data starts with the xz magic,
else it is stored as is. Only the standard library's lzma and gzip decoders run on the data.
"""
import gzip, lzma, shutil, struct, sys


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    with open(sys.argv[1], 'rb') as src, open(sys.argv[2], 'wb') as dst:
        head = src.read(4)
        if head[:2] == b'\x1f\x8b':
            src.seek(0)
            shutil.copyfileobj(gzip.GzipFile(fileobj=src), dst)
            return
        if head != b'pbzx':
            raise SystemExit('%s: neither pbzx nor gzip' % sys.argv[1])
        src.read(8)
        while True:
            h = src.read(16)
            if len(h) < 16:
                break
            _, size = struct.unpack('>QQ', h)
            blob = src.read(size)
            if len(blob) != size:
                raise SystemExit('%s: truncated chunk' % sys.argv[1])
            dst.write(lzma.decompress(blob) if blob[:6] == b'\xfd7zXZ\x00' else blob)


if __name__ == '__main__':
    main()
