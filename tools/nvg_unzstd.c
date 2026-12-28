/* SPDX-License-Identifier: GPL-3.0-only
 * nvg_unzstd: zstd stream decompressor, stdin to stdout. macOS ships no zstd and the installer must not need Homebrew or
 * Xcode to unpack NVIDIA's .run (tools/nvidia.sh). paquete.sh links it statically against libzstd (BSD-3-Clause). */
#include <stdio.h>
#include <zstd.h>
int main(void)
{
    static unsigned char in[1 << 17], out[1 << 17];
    ZSTD_DStream *s = ZSTD_createDStream();
    size_t r = 0, n;
    if (!s) return 2;
    while ((n = fread(in, 1, sizeof in, stdin)) > 0) {
        ZSTD_inBuffer i = { in, n, 0 };
        while (i.pos < i.size) {
            ZSTD_outBuffer o = { out, sizeof out, 0 };
            r = ZSTD_decompressStream(s, &o, &i);
            if (ZSTD_isError(r)) { fprintf(stderr, "nvg_unzstd: %s\n", ZSTD_getErrorName(r)); return 1; }
            if (fwrite(out, 1, o.pos, stdout) != o.pos) return 1;
        }
    }
    if (ferror(stdin) || r != 0) { fprintf(stderr, "nvg_unzstd: truncated input\n"); return 1; }
    return fflush(stdout) ? 1 : 0;
}
