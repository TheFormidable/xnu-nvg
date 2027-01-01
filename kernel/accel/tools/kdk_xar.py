#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""kdk_xar.py PKG MEMBER OUT

Take one member (KDK.pkg/Payload) out of a flat package, which is a xar archive: a big-endian header (magic 'xar!',
header size, version, TOC stored size, TOC size), a zlib TOC in XML, then the heap the TOC's offsets count from.
7z cannot do it for the kits of macOS 13: it stops with "data after the end of archive" and leaves a cut payload.
The stored bytes are checked against the TOC's SHA-1 or SHA-256; a member with another encoding than none is refused
unless it is zlib ('application/x-gzip').
"""
import hashlib, struct, sys, zlib
import xml.etree.ElementTree as ET


def find(node, path):
    for f in node.findall('file'):
        if f.findtext('name') == path[0]:
            return f if len(path) == 1 else find(f, path[1:])
    return None


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    with open(sys.argv[1], 'rb') as src:
        magic, hsize, _, stored, _ = struct.unpack('>4sHHQQ', src.read(24))
        if magic != b'xar!':
            raise SystemExit('%s: not a xar archive' % sys.argv[1])
        src.seek(hsize)
        toc = ET.fromstring(zlib.decompress(src.read(stored))).find('toc')
        f = find(toc, sys.argv[2].split('/'))
        data = f.find('data') if f is not None else None
        if data is None:
            raise SystemExit('%s: no member %s' % (sys.argv[1], sys.argv[2]))
        enc = data.find('encoding').get('style')
        if enc not in ('application/octet-stream', 'application/x-gzip'):
            raise SystemExit('%s: unknown encoding %s' % (sys.argv[2], enc))
        ck = data.find('archived-checksum')
        h = hashlib.new(ck.get('style').lower().replace('-', ''))
        z = zlib.decompressobj() if enc == 'application/x-gzip' else None
        src.seek(hsize + stored + int(data.findtext('offset')))
        left = int(data.findtext('length'))
        with open(sys.argv[3], 'wb') as dst:
            while left:
                b = src.read(min(left, 1 << 20))
                if not b:
                    raise SystemExit('%s: cut short' % sys.argv[1])
                left -= len(b); h.update(b)
                dst.write(z.decompress(b) if z else b)
            if z:
                dst.write(z.flush())
        if h.hexdigest() != ck.text.strip().lower():
            raise SystemExit('%s: checksum mismatch' % sys.argv[2])


if __name__ == '__main__':
    main()
