#include <assert.h>
#include <math.h>
#include <fenv.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdio.h>
#include <time.h>
#if defined(__clang__)
#pragma STDC FENV_ACCESS ON
#endif
int *nvg_errno_location(void);
int nvg_fegetenv(void *),nvg_fesetenv(const void *);
void nvg_free(void *);
double nvg_sqrt(double);
float nvg_sqrtf(float);
double nvg_log1p(double);
double nvg_log(double);
double nvg_pow(double,double);
double nvg_exp(double);
double nvg_modf(double,double*);
double nvg_frexp(double,int*);
void nvg_sincos(double,double*,double*);
void nvg_sincosf(float,float*,float*);
int nvg_finite(double);
int nvg_feclearexcept(int);
int nvg_fetestexcept(int);
long nvg_strtol(const char*,char**,int);
unsigned long long nvg_strtoull(const char*,char**,int);
double nvg_strtod(const char*,char**);
float nvg_strtof(const char*,char**);
char *nvg_strdup(const char*);
int64_t nvg_time(int64_t*);
int main(void){
    int *e=nvg_errno_location();*e=77;errno=EBUSY;
    assert(nvg_sqrt(81)==9&&*e==77&&errno==EBUSY);
    assert(!nvg_feclearexcept(61));
    double bad=nvg_sqrt(-1);
    int err=*e,flags=nvg_fetestexcept(61);
    fprintf(stderr,"NUMERIC sqrt(-1): nan=%d guest_errno=%d flags=0x%x\n",!!isnan(bad),err,flags);
    assert(isnan(bad));assert(err==33);assert(flags&1);
    assert(errno==EBUSY);
    assert(!nvg_feclearexcept(61));*e=77;
    float badf=nvg_sqrtf(-1.0f);
    assert(isnan(badf)&&*e==33&&(nvg_fetestexcept(1)&1));
    assert(!nvg_feclearexcept(61));*e=77;
    double negzero=nvg_sqrt(-0.0);
    assert(negzero==0&&signbit(negzero)&&*e==77&&!nvg_fetestexcept(1));
    assert(isnan(nvg_sqrt(NAN))&&*e==77);
    assert(!nvg_feclearexcept(61));*e=77;
    double invalidlog=nvg_log1p(-2);
    assert(isnan(invalidlog)&&*e==33&&(nvg_fetestexcept(1)&1));
    assert(!nvg_feclearexcept(61));*e=77;
    double pole=nvg_log1p(-1);
    assert(isinf(pole)&&signbit(pole)&&*e==34&&(nvg_fetestexcept(4)&4));
    assert(!nvg_feclearexcept(61));*e=77;
    double z=nvg_log(0);err=*e;flags=nvg_fetestexcept(61);
    fprintf(stderr,"NUMERIC log(0): negative_inf=%d guest_errno=%d flags=0x%x\n",!!(isinf(z)&&signbit(z)),err,flags);
    assert(isinf(z)&&signbit(z));assert(err==34);assert(flags&4);
    assert(nvg_pow(2,10)==1024);
    *e=77;
    double huge=nvg_exp(10000);err=*e;flags=nvg_fetestexcept(61);
    fprintf(stderr,"NUMERIC exp(10000): inf=%d guest_errno=%d flags=0x%x\n",!!isinf(huge),err,flags);
    assert(isinf(huge));assert(err==34);assert(flags&8);
    assert(nvg_fetestexcept(4)&4); /* previous flag survives */
    double s,c,i;float sf,cf;
    nvg_sincos(0.5,&s,&c);assert(fabs(s*s+c*c-1)<1e-14);
    nvg_sincosf(0.5f,&sf,&cf);assert(fabsf(sf*sf+cf*cf-1)<1e-6f);
    int ex;assert(nvg_frexp(8,&ex)==0.5&&ex==4);
    assert(nvg_modf(2.5,&i)==0.5&&i==2);
    assert(nvg_finite(1)&&!nvg_finite(INFINITY)&&!nvg_finite(NAN));
    char *end;*e=77;
    assert(nvg_strtol("ff!",&end,16)==255&&*end=='!'&&*e==77);
    assert(nvg_strtol("1",NULL,37)==0&&*e==22);
    assert(nvg_strtoull("99999999999999999999999999",NULL,10)==UINT64_MAX&&*e==34);
    assert(nvg_strtod("1.25x",&end)==1.25&&*end=='x');
    assert(isinf(nvg_strtof("1e9999",NULL))&&*e==34);
    char *p=nvg_strdup("GPUComp");assert(p&&!strcmp(p,"GPUComp"));nvg_free(p);
    int64_t now=0;int64_t stamp=nvg_time(&now);assert(stamp==now&&now>0);
#if defined(__x86_64__)
    {   /* glibc fenv_t: 28-byte x87 env + MXCSR; round trip, FE_DFL_ENV */
        unsigned char env[32];int saved=fegetround();
        assert(!nvg_fegetenv(env));uint32_t mx;memcpy(&mx,env+28,4);assert((mx&0x6000)==0);
        fesetround(FE_UPWARD);assert(fegetround()==FE_UPWARD);
        assert(!nvg_fesetenv(env)&&fegetround()==FE_TONEAREST);
        fesetround(FE_DOWNWARD);feraiseexcept(FE_DIVBYZERO);
        assert(!nvg_fesetenv((const void*)-1)&&fegetround()==FE_TONEAREST&&!fetestexcept(FE_DIVBYZERO));
        fesetround(saved);
    }
#endif
    puts("NUMERIC_ABI_FIXTURE PASS: math, fenv, Linux errno, conversions and allocator ownership");
}
