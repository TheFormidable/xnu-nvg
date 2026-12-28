/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc: linux/string.h, linux/ctype.h, sprintf family, kstrto*. memcpy/memset/memmove/memcmp are the kernel's (the
 * compiler may emit them itself, and XNU exports them); every other routine is ukc's own under a ukc_ name, so ukc
 * never defines a symbol the XNU kernel also defines (D-K23). nvidia-uvm uses no %p extensions (checked in U1), so
 * the format engine is the kernel's vsnprintf (nvxnu_kpi_vsnprintf). */
#ifndef UKC_STRING_H
#define UKC_STRING_H

void *memcpy(void *dst, const void *src, size_t n);
void *memmove(void *dst, const void *src, size_t n);
void *memset(void *dst, int c, size_t n);
int   memcmp(const void *a, const void *b, size_t n);

size_t ukc_strlen(const char *s);
size_t ukc_strnlen(const char *s, size_t max);
int    ukc_strcmp(const char *a, const char *b);
int    ukc_strncmp(const char *a, const char *b, size_t n);
int    ukc_strcasecmp(const char *a, const char *b);
char  *ukc_strchr(const char *s, int c);
char  *ukc_strrchr(const char *s, int c);
char  *ukc_strstr(const char *h, const char *n);
void  *ukc_memchr(const void *s, int c, size_t n);
char  *ukc_strcpy(char *d, const char *s);
char  *ukc_strncpy(char *d, const char *s, size_t n);
size_t ukc_strlcpy(char *d, const char *s, size_t size);
ssize_t ukc_strscpy(char *d, const char *s, size_t size);
char  *ukc_strcat(char *d, const char *s);
char  *ukc_strsep(char **s, const char *ct);
#define strlen   ukc_strlen
#define strnlen  ukc_strnlen
#define strcmp   ukc_strcmp
#define strncmp  ukc_strncmp
#define strcasecmp ukc_strcasecmp
#define strchr   ukc_strchr
#define strrchr  ukc_strrchr
#define strstr   ukc_strstr
#define memchr   ukc_memchr
#define strcpy   ukc_strcpy
#define strncpy  ukc_strncpy
#define strlcpy  ukc_strlcpy
#define strscpy  ukc_strscpy
#define strcat   ukc_strcat
#define strsep   ukc_strsep
static inline const char *kbasename(const char *path) { const char *t = ukc_strrchr(path, '/'); return t ? t + 1 : path; }
static inline void memzero_explicit(void *s, size_t n) { memset(s, 0, n); barrier(); }

int ukc_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap);
int ukc_snprintf(char *buf, size_t size, const char *fmt, ...) __printf(3, 4);
int ukc_sprintf(char *buf, const char *fmt, ...) __printf(2, 3);
int ukc_scnprintf(char *buf, size_t size, const char *fmt, ...) __printf(3, 4);
int ukc_vscnprintf(char *buf, size_t size, const char *fmt, va_list ap);
#define vsnprintf  ukc_vsnprintf
#define snprintf   ukc_snprintf
#define sprintf    ukc_sprintf
#define scnprintf  ukc_scnprintf
#define vscnprintf ukc_vscnprintf

int ukc_kstrtoull(const char *s, unsigned int base, unsigned long long *res);
int ukc_kstrtoll(const char *s, unsigned int base, long long *res);
#define kstrtoull ukc_kstrtoull
#define kstrtoll  ukc_kstrtoll
static inline int kstrtoul(const char *s, unsigned int b, unsigned long *r) { unsigned long long v; int e = kstrtoull(s, b, &v); if (!e) *r = v; return e; }
static inline int kstrtouint(const char *s, unsigned int b, unsigned int *r)
{ unsigned long long v; int e = kstrtoull(s, b, &v); if (!e) { if (v > UINT_MAX) return -ERANGE; *r = (unsigned int)v; } return e; }
static inline int kstrtoint(const char *s, unsigned int b, int *r)
{ long long v; int e = kstrtoll(s, b, &v); if (!e) { if (v > INT_MAX || v < INT_MIN) return -ERANGE; *r = (int)v; } return e; }

static inline int isdigit(int c)  { return c >= '0' && c <= '9'; }
static inline int isxdigit(int c) { return isdigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
static inline int islower(int c)  { return c >= 'a' && c <= 'z'; }
static inline int isupper(int c)  { return c >= 'A' && c <= 'Z'; }
static inline int isalpha(int c)  { return islower(c) || isupper(c); }
static inline int isalnum(int c)  { return isalpha(c) || isdigit(c); }
static inline int isspace(int c)  { return c == ' ' || (c >= '\t' && c <= '\r'); }
static inline int isprint(int c)  { return c >= 0x20 && c < 0x7f; }
static inline int tolower(int c)  { return isupper(c) ? c - 'A' + 'a' : c; }
static inline int toupper(int c)  { return islower(c) ? c - 'a' + 'A' : c; }

#endif
