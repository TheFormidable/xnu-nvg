/* Caja negra de nvgfb_cursor_scale.h: solo sus dos funciones y lo que devuelven. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "nvgfb_cursor_scale.h"

int main(void)
{
    assert(nvgfb_cursor_len(64, 3840, 5120) == 48 && nvgfb_cursor_len(10, 1920, 1920) == 10);
    assert(nvgfb_cursor_len(1, 1, 1000) == 1 && nvgfb_cursor_len(3, 1, 2) == 2);   /* never 0; halves go up */
    assert(nvgfb_cursor_len(0, 2, 3) == 0 && nvgfb_cursor_len(7, 0, 3) == 7 && nvgfb_cursor_len(7, 3, 0) == 7);

    unsigned in[4] = { 0xff102030u, 0x00ffffffu, 0xff102030u, 0x00ffffffu }, out[4];
    assert(nvgfb_cursor_resample(out, 1, 1, in, 2, 2) && out[0] == 0x80102030u);  /* clear pixels do not tint */
    assert(nvgfb_cursor_resample(out, 2, 2, in, 2, 2) && out[0] == 0xff102030u && out[1] == 0 && out[3] == 0);
    unsigned two[2] = { 0xff000000u, 0xffff0201u }, one;
    assert(nvgfb_cursor_resample(&one, 1, 1, two, 2, 1) && one == 0xff800101u);   /* rounded to nearest */
    unsigned px = 0x80404040u, big[9];
    assert(nvgfb_cursor_resample(big, 3, 3, &px, 1, 1) && big[0] == px && big[8] == px);
    unsigned three[3] = { 0xff000000u, 0xff000000u, 0xff0000ffu }, t2[2];
    assert(nvgfb_cursor_resample(t2, 2, 1, three, 3, 1) && t2[0] == 0xff000000u && t2[1] == 0xff0000aau);   /* by area */
    unsigned faint = 0x01ffffffu, f4[4] = { faint, 0, 0, 0 };
    assert(nvgfb_cursor_resample(&one, 1, 1, f4, 2, 2) && one == 0);              /* alpha rounding to 0 clears */

    assert(!nvgfb_cursor_resample(0, 1, 1, in, 2, 2) && !nvgfb_cursor_resample(out, 1, 1, 0, 2, 2));
    assert(!nvgfb_cursor_resample(out, 0, 1, in, 2, 2) && !nvgfb_cursor_resample(out, 1, 1, in, 2, 0));
    assert(!nvgfb_cursor_resample(out, 257, 1, in, 2, 2) && !nvgfb_cursor_resample(out, 1, 1, in, 257, 1));
    puts("PASS test_cursor_scale");
    return 0;
}
