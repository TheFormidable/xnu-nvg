// SPDX-License-Identifier: GPL-3.0-only
// ukc: strings, formatting, printk/WARN/BUG/panic, ratelimit, jhash, sort, random, utsname (ukc/string.h,
// ukc/printk.h, ukc/bitops.h, ukc/module.h). Every routine has a ukc_ name or a Linux-only name, never one the XNU
// kernel exports (D-K23). Formatting is the kernel's own vsnprintf through nvxnu_kpi_vsnprintf.
#include "ukc_internal.h"

struct module ukc_this_module = { .name = "nvidia_uvm" };

/* ---- strings ------------------------------------------------------------------------------------------------- */
size_t ukc_strlen(const char *s) { const char *p = s; while (*p) p++; return (size_t)(p - s); }
size_t ukc_strnlen(const char *s, size_t max) { size_t n = 0; while (n < max && s[n]) n++; return n; }
int ukc_strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}
int ukc_strncmp(const char *a, const char *b, size_t n)
{
    for (; n; n--, a++, b++) {
        if (*a != *b) return (int)(unsigned char)*a - (int)(unsigned char)*b;
        if (!*a) return 0;
    }
    return 0;
}
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; }
int ukc_strcasecmp(const char *a, const char *b)
{
    int x, y;
    do { x = lower((unsigned char)*a++); y = lower((unsigned char)*b++); } while (x && x == y);
    return x - y;
}
char *ukc_strchr(const char *s, int c)
{
    for (;; s++) { if (*s == (char)c) return (char *)s; if (!*s) return NULL; }
}
char *ukc_strrchr(const char *s, int c)
{
    const char *r = NULL;
    for (;; s++) { if (*s == (char)c) r = s; if (!*s) return (char *)r; }
}
char *ukc_strstr(const char *h, const char *n)
{
    size_t ln = ukc_strlen(n);
    if (!ln) return (char *)h;
    for (; *h; h++) if (*h == *n && !ukc_strncmp(h, n, ln)) return (char *)h;
    return NULL;
}
void *ukc_memchr(const void *s, int c, size_t n)
{
    const unsigned char *p = s;
    for (; n; n--, p++) if (*p == (unsigned char)c) return (void *)p;
    return NULL;
}
char *ukc_strcpy(char *d, const char *s) { char *r = d; while ((*d++ = *s++) != 0) {} return r; }
char *ukc_strncpy(char *d, const char *s, size_t n)
{
    size_t i = 0;
    for (; i < n && s[i]; i++) d[i] = s[i];
    for (; i < n; i++) d[i] = 0;
    return d;
}
size_t ukc_strlcpy(char *d, const char *s, size_t size)
{
    size_t len = ukc_strlen(s);
    if (size) { size_t c = len >= size ? size - 1 : len; memcpy(d, s, c); d[c] = 0; }
    return len;
}
ssize_t ukc_strscpy(char *d, const char *s, size_t size)
{
    size_t i;
    if (size == 0 || size > (size_t)SSIZE_MAX) return -E2BIG;
    for (i = 0; i < size; i++) {
        d[i] = s[i];
        if (!s[i]) return (ssize_t)i;
    }
    d[size - 1] = 0;
    return -E2BIG;
}
char *ukc_strcat(char *d, const char *s) { ukc_strcpy(d + ukc_strlen(d), s); return d; }
char *ukc_strsep(char **s, const char *ct)
{
    char *b = *s, *e;
    if (!b) return NULL;
    for (e = b; *e; e++) if (ukc_strchr(ct, *e)) break;
    if (*e) { *e = 0; *s = e + 1; } else *s = NULL;
    return b;
}

/* ---- formatting -------------------------------------------------------------------------------------------------- */
int ukc_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
    return nvxnu_kpi_vsnprintf(buf, size, fmt, ap);
}
int ukc_snprintf(char *buf, size_t size, const char *fmt, ...)
{
    va_list ap; int n;
    va_start(ap, fmt); n = ukc_vsnprintf(buf, size, fmt, ap); va_end(ap);
    return n;
}
int ukc_sprintf(char *buf, const char *fmt, ...)
{
    va_list ap; int n;
    va_start(ap, fmt); n = ukc_vsnprintf(buf, INT_MAX, fmt, ap); va_end(ap);
    return n;
}
int ukc_vscnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
    int n;
    if (size == 0) return 0;
    n = ukc_vsnprintf(buf, size, fmt, ap);
    if (n < 0) return 0;
    return (size_t)n < size ? n : (int)(size - 1);
}
int ukc_scnprintf(char *buf, size_t size, const char *fmt, ...)
{
    va_list ap; int n;
    va_start(ap, fmt); n = ukc_vscnprintf(buf, size, fmt, ap); va_end(ap);
    return n;
}

/* ---- kstrto*: Linux's rules (optional '+', base 0 detects 0x/0, one trailing newline, -EINVAL, -ERANGE) ---------- */
int ukc_kstrtoull(const char *s, unsigned int base, unsigned long long *res)
{
    unsigned long long v = 0;
    bool any = false;
    if (*s == '+') s++;
    if (base == 0) {
        if (s[0] == '0' && lower((unsigned char)s[1]) == 'x' &&
            ((s[2] >= '0' && s[2] <= '9') || (lower((unsigned char)s[2]) >= 'a' && lower((unsigned char)s[2]) <= 'f'))) {
            base = 16; s += 2;
        } else if (s[0] == '0') base = 8;
        else base = 10;
    } else if (base == 16 && s[0] == '0' && lower((unsigned char)s[1]) == 'x') s += 2;
    if (base < 2 || base > 16) return -EINVAL;
    for (; *s; s++) {
        int c = lower((unsigned char)*s);
        unsigned int d;
        if (c >= '0' && c <= '9') d = (unsigned int)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (unsigned int)(c - 'a' + 10);
        else break;
        if (d >= base) break;
        if (v > (ULLONG_MAX - d) / base) return -ERANGE;
        v = v * base + d;
        any = true;
    }
    if (*s == '\n') s++;
    if (*s || !any) return -EINVAL;
    *res = v;
    return 0;
}

int ukc_kstrtoll(const char *s, unsigned int base, long long *res)
{
    unsigned long long v;
    int r;
    if (*s == '-') {
        r = ukc_kstrtoull(s + 1, base, &v);
        if (r) return r;
        if (v > (unsigned long long)LLONG_MAX + 1) return -ERANGE;
        *res = v == (unsigned long long)LLONG_MAX + 1 ? LLONG_MIN : -(long long)v;
        return 0;
    }
    r = ukc_kstrtoull(s, base, &v);
    if (r) return r;
    if (v > (unsigned long long)LLONG_MAX) return -ERANGE;
    *res = (long long)v;
    return 0;
}

/* ---- printk and friends ---------------------------------------------------------------------------------------- */
#define PRINTK_BUF 512

int ukc_vprintk(const char *fmt, va_list ap)
{
    char buf[PRINTK_BUF];
    size_t off = 0;
    int n;
    if (fmt[0] == KERN_SOH[0] && fmt[1]) {     /* "\001N" -> "<N>" ; KERN_CONT continues without a level */
        if (fmt[1] != 'c') { buf[0] = '<'; buf[1] = fmt[1]; buf[2] = '>'; off = 3; }
        fmt += 2;
    }
    n = ukc_vsnprintf(buf + off, sizeof(buf) - off, fmt, ap);
    if (n < 0) return n;
    nvxnu_kpi_log(buf);
    return n;
}

int ukc_printk(const char *fmt, ...)
{
    va_list ap; int n;
    va_start(ap, fmt); n = ukc_vprintk(fmt, ap); va_end(ap);
    return n;
}

void ukc_dump_stack(void) { nvxnu_kpi_backtrace("ukc: dump_stack"); }

void ukc_warn(const char *file, int line, const char *cond)
{
    ukc_printk(KERN_WARNING "ukc: WARNING at %s:%d: %s\n", kbasename(file), line, cond);
    nvxnu_kpi_backtrace("ukc: WARN");
}

void ukc_warn_fmt(const char *file, int line, const char *fmt, ...)
{
    char buf[PRINTK_BUF];
    va_list ap;
    va_start(ap, fmt); ukc_vsnprintf(buf, sizeof(buf), fmt, ap); va_end(ap);
    ukc_printk(KERN_WARNING "ukc: WARNING at %s:%d: %s", kbasename(file), line, buf);
    nvxnu_kpi_backtrace("ukc: WARN");
}

void ukc_bug(const char *file, int line)
{
    ukc_panic("ukc: BUG at %s:%d", kbasename(file), line);
}

void ukc_panic(const char *fmt, ...)
{
    char buf[PRINTK_BUF];
    va_list ap;
    va_start(ap, fmt); ukc_vsnprintf(buf, sizeof(buf), fmt, ap); va_end(ap);
    nvxnu_kpi_panic(buf);
}

void ukc_refcount_warn(const char *what)
{
    ukc_printk(KERN_WARNING "ukc: refcount_t: %s\n", what);
    nvxnu_kpi_backtrace("ukc: refcount_t");
}

/* at most burst messages per interval jiffies; a contended state answers "suppress", as Linux's trylock does */
int ___ratelimit(struct ratelimit_state *rs, const char *func)
{
    unsigned long now, f;
    int ret;
    if (!rs->interval) return 1;
    f = ukc_local_irq_save();
    if (__atomic_exchange_n(&rs->lock, 1, __ATOMIC_ACQUIRE)) { ukc_local_irq_restore(f); return 0; }
    now = jiffies;
    if (!rs->begin) rs->begin = now;
    if (time_after(now, rs->begin + (unsigned long)rs->interval)) {
        if (rs->missed) ukc_printk(KERN_WARNING "%s: %d callbacks suppressed\n", func, rs->missed);
        rs->begin = now;
        rs->printed = 0;
        rs->missed = 0;
    }
    if (rs->burst && rs->burst > rs->printed) { rs->printed++; ret = 1; }
    else { rs->missed++; ret = 0; }
    __atomic_store_n(&rs->lock, 0, __ATOMIC_RELEASE);
    ukc_local_irq_restore(f);
    return ret;
}

/* ---- jhash: Bob Jenkins' lookup3 (public domain), the function Linux's jhash.h documents ---------------------- */
#define JHASH_INITVAL 0xdeadbeefU
#define jmix(a, b, c) do { \
    a -= c; a ^= rol32(c, 4);  c += b; b -= a; b ^= rol32(a, 6);  a += c; c -= b; c ^= rol32(b, 8);  b += a; \
    a -= c; a ^= rol32(c, 16); c += b; b -= a; b ^= rol32(a, 19); a += c; c -= b; c ^= rol32(b, 4);  b += a; } while (0)
#define jfinal(a, b, c) do { \
    c ^= b; c -= rol32(b, 14); a ^= c; a -= rol32(c, 11); b ^= a; b -= rol32(a, 25); \
    c ^= b; c -= rol32(b, 16); a ^= c; a -= rol32(c, 4);  b ^= a; b -= rol32(a, 14); c ^= b; c -= rol32(b, 24); } while (0)

u32 jhash(const void *key, u32 length, u32 initval)
{
    const u8 *k = key;
    u32 a, b, c;
    a = b = c = JHASH_INITVAL + length + initval;
    while (length > 12) {
        a += k[0] | (u32)k[1] << 8 | (u32)k[2] << 16 | (u32)k[3] << 24;
        b += k[4] | (u32)k[5] << 8 | (u32)k[6] << 16 | (u32)k[7] << 24;
        c += k[8] | (u32)k[9] << 8 | (u32)k[10] << 16 | (u32)k[11] << 24;
        jmix(a, b, c);
        length -= 12; k += 12;
    }
    switch (length) {
    case 12: c += (u32)k[11] << 24; /* fallthrough */
    case 11: c += (u32)k[10] << 16; /* fallthrough */
    case 10: c += (u32)k[9] << 8;   /* fallthrough */
    case 9:  c += k[8];             /* fallthrough */
    case 8:  b += (u32)k[7] << 24;  /* fallthrough */
    case 7:  b += (u32)k[6] << 16;  /* fallthrough */
    case 6:  b += (u32)k[5] << 8;   /* fallthrough */
    case 5:  b += k[4];             /* fallthrough */
    case 4:  a += (u32)k[3] << 24;  /* fallthrough */
    case 3:  a += (u32)k[2] << 16;  /* fallthrough */
    case 2:  a += (u32)k[1] << 8;   /* fallthrough */
    case 1:  a += k[0];
             jfinal(a, b, c);
             /* fallthrough */
    case 0:  break;
    }
    return c;
}

u32 jhash2(const u32 *k, u32 length, u32 initval)
{
    u32 a, b, c;
    a = b = c = JHASH_INITVAL + (length << 2) + initval;
    while (length > 3) { a += k[0]; b += k[1]; c += k[2]; jmix(a, b, c); length -= 3; k += 3; }
    switch (length) {
    case 3: c += k[2]; /* fallthrough */
    case 2: b += k[1]; /* fallthrough */
    case 1: a += k[0]; jfinal(a, b, c); /* fallthrough */
    case 0: break;
    }
    return c;
}

u32 jhash_3words(u32 a, u32 b, u32 c, u32 initval)
{
    a += JHASH_INITVAL + (3 << 2) + initval; b += JHASH_INITVAL + (3 << 2) + initval; c += JHASH_INITVAL + (3 << 2) + initval;
    jfinal(a, b, c);
    return c;
}
u32 jhash_2words(u32 a, u32 b, u32 initval)
{
    u32 c = JHASH_INITVAL + (2 << 2) + initval;
    a += c; b += c;
    jfinal(a, b, c);
    return c;
}
u32 jhash_1word(u32 a, u32 initval)
{
    u32 b = JHASH_INITVAL + (1 << 2) + initval, c = b;
    a += b;
    jfinal(a, b, c);
    return c;
}

/* ---- sort: heapsort (not stable, O(n log n), no allocation), as Linux's ---------------------------------------- */
static void swap_bytes(void *a, void *b, int size)
{
    u8 *x = a, *y = b;
    while (size--) { u8 t = *x; *x++ = *y; *y++ = t; }
}

struct sort_wrap { int (*cmp)(const void *, const void *); };
static int cmp_plain(const void *a, const void *b, const void *priv)
{ return ((const struct sort_wrap *)priv)->cmp(a, b); }

void sort_r(void *base, size_t num, size_t size, int (*cmp)(const void *, const void *, const void *),
            void (*swap_fn)(void *, void *, int), const void *priv)
{
    char *b = base;
    size_t i, n;
    if (num < 2 || !size) return;
    if (!swap_fn) swap_fn = swap_bytes;
    /* build the heap, then pop the largest to the end */
    for (i = num / 2; i-- > 0;) {
        size_t r = i;
        for (;;) {
            size_t c = 2 * r + 1;
            if (c >= num) break;
            if (c + 1 < num && cmp(b + c * size, b + (c + 1) * size, priv) < 0) c++;
            if (cmp(b + r * size, b + c * size, priv) >= 0) break;
            swap_fn(b + r * size, b + c * size, (int)size);
            r = c;
        }
    }
    for (n = num - 1; n > 0; n--) {
        size_t r = 0;
        swap_fn(b, b + n * size, (int)size);
        for (;;) {
            size_t c = 2 * r + 1;
            if (c >= n) break;
            if (c + 1 < n && cmp(b + c * size, b + (c + 1) * size, priv) < 0) c++;
            if (cmp(b + r * size, b + c * size, priv) >= 0) break;
            swap_fn(b + r * size, b + c * size, (int)size);
            r = c;
        }
    }
}

void sort(void *base, size_t num, size_t size, int (*cmp)(const void *, const void *),
          void (*swap_fn)(void *, void *, int))
{
    struct sort_wrap w = { cmp };
    sort_r(base, num, size, cmp_plain, swap_fn, &w);
}

/* ---- random and utsname -------------------------------------------------------------------------------------- */
void get_random_bytes(void *buf, size_t n)
{
    u8 *p = buf;
    while (n) {
        unsigned int c = n > 4096 ? 4096 : (unsigned int)n;
        if (nvxnu_kpi_random(p, c) != 0) panic("ukc: get_random_bytes: the kernel's random source is not ready");
        p += c; n -= c;
    }
}

struct new_utsname *ukc_utsname(void)
{
    static struct new_utsname u;
    static bool done;
    if (!done) {
        ukc_strscpy(u.sysname, "Darwin", sizeof(u.sysname));
        ukc_strscpy(u.release, nvxnu_kpi_os_version_string(), sizeof(u.release));
        ukc_strscpy(u.version, UTS_RELEASE, sizeof(u.version));
        ukc_strscpy(u.machine, "x86_64", sizeof(u.machine));
        done = true;
    }
    return &u;
}
