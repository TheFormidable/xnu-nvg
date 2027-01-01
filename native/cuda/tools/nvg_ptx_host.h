/* SPDX-License-Identifier: GPL-3.0-only
 * clang writes for the card every constant of the program that other files can see; nvcc, only what the card uses. One that
 * holds functions of the processor, such as an engine's table of what it does with each card, has no form in PTX, and NVIDIA's
 * compiler stops there («Cannot take address of function»). Those the card's code never names are blanked in the text on its
 * way to that compiler and to the program. */
#include <stdlib.h>
#include <string.h>
static int ptx_letter(char c) { return c == '_' || c == '$' || (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
static size_t ptx_times(const char *s, const char *end, const char *w, size_t n)   /* how many times that word is in [s, end), whole */
{
    size_t k = 0;
    for (const char *p = s; (p = memchr(p, *w, (size_t)(end - p))) && (size_t)(end - p) >= n; p++)
        k += !memcmp(p, w, n) && (p == s || !ptx_letter(p[-1])) && (p + n == end || !ptx_letter(p[n]));
    return k;
}
static void ptx_drop_host_tables(char *ptx, size_t len)
{
    static const char decl[] = ".extern .func"; const size_t dn = sizeof decl - 1;
    char *const end = ptx + len, *l, *e; struct { const char *s; size_t n; } *f = NULL; size_t nf = 0;
    for (l = ptx; l < end; l = e + 1) {   /* the functions it names and does not have, with what they return, if they do, before the name */
        if (!(e = memchr(l, '\n', (size_t)(end - l)))) e = end;
        if ((size_t)(e - l) <= dn || memcmp(l, decl, dn)) continue;
        const char *w = l + dn, *z; while (w < e && *w == ' ') w++;
        if (w < e && *w == '(') { w = memchr(w, ')', (size_t)(e - w)); for (w = w ? w + 1 : e; w < e && *w == ' '; w++) ; }
        for (z = w; z < e && ptx_letter(*z); z++) ;
        void *g = z > w ? realloc(f, (nf + 1) * sizeof *f) : NULL;
        if (g) { f = g; f[nf].s = w; f[nf++].n = (size_t)(z - w); }
    }
    for (l = ptx; nf && l < end; l = e + 1) {   /* .visible .const .align 8 .u64 NAME[2] = {FUNCTION, 8}; always in one line */
        if (!(e = memchr(l, '\n', (size_t)(end - l)))) e = end;
        if (*l != '.' || e[-1] != ';') continue;
        const char *q = l, *w, *z; while (q + 3 < e && memcmp(q, " = ", 3)) q++;
        size_t host = 0; for (size_t i = 0; i < nf; i++) host += ptx_times(q, e, f[i].s, f[i].n);
        if (!host) continue;
        z = q; if (z > l && z[-1] == ']') while (z > l && *--z != '[') ;
        for (w = z; w > l && ptx_letter(w[-1]); w--) ;
        if (z > w && ptx_times(ptx, end, w, (size_t)(z - w)) == 1) memset(l, ' ', (size_t)(e - l));
    }
    free(f);
}
