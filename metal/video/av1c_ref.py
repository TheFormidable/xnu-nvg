# Prints the av1C box payload (hex) of the first AV1 track of an MP4, as FFmpeg's muxer wrote it. GPL-3.0-only.
import sys
d = open(sys.argv[1], 'rb').read()
i = d.find(b'av1C')
if i < 4:
    sys.exit('no av1C')
size = int.from_bytes(d[i - 4:i], 'big')
print('av1C ' + d[i + 4:i - 4 + size].hex())
