#ifndef NVG_CALENDAR_ABI_H
#define NVG_CALENDAR_ABI_H
#include <stdint.h>
#include <stddef.h>
#include <wchar.h>
/* glibc x86-64 struct tm. Host pointers and padding are not copied wholesale. */
struct nvg_tm {
    int32_t sec,min,hour,mday,mon,year,wday,yday,isdst,padding;
    int64_t gmtoff;
    const char *zone;
};
_Static_assert(sizeof(struct nvg_tm)==56 && offsetof(struct nvg_tm,gmtoff)==40 &&
               offsetof(struct nvg_tm,zone)==48,"Linux tm");
struct nvg_tm *nvg_localtime(const int64_t *);
struct nvg_tm *nvg_localtime_r(const int64_t *,struct nvg_tm *);
struct nvg_tm *nvg_gmtime_r(const int64_t *,struct nvg_tm *);
int64_t nvg_mktime(struct nvg_tm *);
double nvg_difftime(int64_t,int64_t);
size_t nvg_strftime(char *,size_t,const char *,const struct nvg_tm *);
size_t nvg___strftime_l(char *,size_t,const char *,const struct nvg_tm *,void *);
size_t nvg___wcsftime_l(wchar_t *,size_t,const wchar_t *,const struct nvg_tm *,void *);
#endif
