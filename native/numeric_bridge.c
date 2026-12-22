/* Linux x86-64 numeric ABI. No locale-object, FILE, or device layout forwarding.
 * Host math results can differ from glibc by ULPs. Range/domain errno adaptation
 * is deliberately separate from the native floating-point exception state. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include <math.h>
#include <fenv.h>
#include <errno.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>
#if defined(__clang__)
#pragma STDC FENV_ACCESS ON
#endif
_Static_assert(sizeof(wchar_t)==4 && sizeof(long)==8 && sizeof(time_t)==8,"Linux LP64 numeric ABI required");
int *nvg_errno_location(void);
void *nvg_malloc(size_t);

struct scope { fenv_t env; int saved_errno, held; };
static void begin(struct scope *s){
    s->saved_errno=errno;
    s->held=feholdexcept(&s->env)==0;
    errno=0;
}
static void end(struct scope *s,int zero_result,int nan_input){
    int e=errno;
    int flags=s->held?fetestexcept(FE_INVALID|FE_DIVBYZERO|FE_OVERFLOW|FE_UNDERFLOW):0;
    if(e==EDOM || ((flags&FE_INVALID)&&!nan_input))*nvg_errno_location()=33;
    else if(e==ERANGE || (flags&(FE_DIVBYZERO|FE_OVERFLOW)) || ((flags&FE_UNDERFLOW)&&zero_result))*nvg_errno_location()=34;
    if(s->held)feupdateenv(&s->env);
    errno=s->saved_errno;
}
#define UNARY(T,N) T nvg_##N(T x){struct scope s;begin(&s);T v=N(x);end(&s,v==0,isnan(x));return v;}
#define BINARY(T,N) T nvg_##N(T x,T y){struct scope s;begin(&s);T v=N(x,y);end(&s,v==0,isnan(x)||isnan(y));return v;}
#define PLAIN(T,N) T nvg_##N(T x){return N(x);}
UNARY(double,acos)
UNARY(double,asin)
UNARY(double,atan)
UNARY(double,cos)
UNARY(double,cosh)
UNARY(double,erf)
UNARY(double,exp)
UNARY(double,exp2)
UNARY(double,sin)
UNARY(double,sinh)
UNARY(double,tan)
UNARY(double,tanh)
UNARY(float,acosf)
UNARY(float,cosf)
UNARY(float,expf)
UNARY(float,exp2f)
UNARY(float,expm1f)
UNARY(float,log1pf)
UNARY(float,sinf)
UNARY(float,tanf)
BINARY(double,atan2)
BINARY(double,fmod)
BINARY(double,pow)
BINARY(float,fmodf)
BINARY(float,powf)
PLAIN(double,ceil)
PLAIN(double,fabs)
PLAIN(double,floor)
PLAIN(double,logb)
PLAIN(double,round)
PLAIN(double,trunc)
PLAIN(float,ceilf)
PLAIN(float,fabsf)
PLAIN(float,floorf)
PLAIN(float,truncf)
/* Linux domain/pole errors must not depend on Darwin libm's errno policy
 * or the compiler's treatment of an implicit exception. The explicit
 * paths preserve the incoming host errno and existing FP flags. */
static void domain_error(void){
    int old=errno;
    *nvg_errno_location()=33;
    feraiseexcept(FE_INVALID);
    errno=old;
}
static void pole_error(void){
    int old=errno;
    *nvg_errno_location()=34;
    feraiseexcept(FE_DIVBYZERO);
    errno=old;
}
#define SQRT(T,N) T nvg_##N(T x){ \
    if(x<0){domain_error();return (T)NAN;} \
    struct scope s;begin(&s);T v=N(x);end(&s,v==0,isnan(x));return v; }
#define LOG(T,N) T nvg_##N(T x){ \
    if(x<0){domain_error();return (T)NAN;} \
    if(x==0){pole_error();return -(T)INFINITY;} \
    struct scope s;begin(&s);T v=N(x);end(&s,v==0,isnan(x));return v; }
SQRT(double,sqrt)
SQRT(float,sqrtf)
LOG(double,log)
LOG(double,log10)
LOG(double,log2)
LOG(float,logf)
LOG(float,log2f)
double nvg_log1p(double x){
    if(x< -1){domain_error();return NAN;}
    if(x== -1){pole_error();return -INFINITY;}
    struct scope s;begin(&s);double v=log1p(x);end(&s,v==0,isnan(x));return v;
}
int nvg_finite(double x){return isfinite(x)?1:0;}
double nvg_fmax(double x,double y){return fmax(x,y);}
double nvg_frexp(double x,int *e){return frexp(x,e);}
double nvg_modf(double x,double *i){return modf(x,i);}
double nvg_ldexp(double x,int e){struct scope s;begin(&s);double v=ldexp(x,e);end(&s,v==0,isnan(x));return v;}
void nvg_sincos(double x,double *s,double *c){double a=nvg_sin(x),b=nvg_cos(x);*s=a;*c=b;}
void nvg_sincosf(float x,float *s,float *c){float a=nvg_sinf(x),b=nvg_cosf(x);*s=a;*c=b;}
/* glibc x86 FE_* masks; do not assume an arbitrary host layout. */
static int host_flags(int f){
    int h=0;
    if(f&1)h|=FE_INVALID;
    if(f&4)h|=FE_DIVBYZERO;
    if(f&8)h|=FE_OVERFLOW;
    if(f&16)h|=FE_UNDERFLOW;
    if(f&32)h|=FE_INEXACT;
    return h;
}
int nvg_feclearexcept(int f){return feclearexcept(host_flags(f));}
int nvg_fetestexcept(int f){
    int h=fetestexcept(host_flags(f)),g=0;
    if(h&FE_INVALID)g|=1;
    if(h&FE_DIVBYZERO)g|=4;
    if(h&FE_OVERFLOW)g|=8;
    if(h&FE_UNDERFLOW)g|=16;
    if(h&FE_INEXACT)g|=32;
    return g;
}
/* fegetenv/fesetenv on glibc's x86-64 fenv_t: the 28-byte x87 environment (fnstenv layout) and MXCSR at
 * byte 28, 32 bytes in all; Darwin's fenv_t is a different 16-byte struct, so the x87/SSE state is moved
 * directly. FE_DFL_ENV is (const fenv_t *)-1 and FE_NOMASK_ENV (const fenv_t *)-2, as in glibc. */
#if defined(__x86_64__)
int nvg_fegetenv(void *env){
    unsigned char *e=env;
    __asm__ volatile("fnstenv %0\n\tfldenv %0":"+m"(*(unsigned char(*)[28])e));   /* fnstenv masks; reload */
    uint32_t mx;__asm__ volatile("stmxcsr %0":"=m"(mx));memcpy(e+28,&mx,4);
    return 0;
}
int nvg_fesetenv(const void *env){
    unsigned char t[28];uint16_t cw,sw;uint32_t mx;
    __asm__ volatile("fnstenv %0":"=m"(t));
    memcpy(&cw,t,2);memcpy(&sw,t+4,2);
    if(env==(const void*)-1||env==(const void*)-2){
        cw=(uint16_t)((cw|0x3d)&~0xc00)|0x300;sw&=(uint16_t)~0x3d;memset(t+12,0,16);mx=0x1f80;
        if(env==(const void*)-2){cw&=(uint16_t)~0x3d;mx=0;}
    }else{
        const unsigned char *e=env;uint16_t ecw,esw;memcpy(&ecw,e,2);memcpy(&esw,e+4,2);
        cw=(uint16_t)((cw&~0xf3f)|(ecw&0xf3f));sw=(uint16_t)((sw&~0x3f)|(esw&0x3f));
        memcpy(t+12,e+12,16);memcpy(&mx,e+28,4);
    }
    memcpy(t,&cw,2);memcpy(t+4,&sw,2);
    __asm__ volatile("fldenv %0\n\tldmxcsr %1"::"m"(t),"m"(mx));
    return 0;
}
#endif
static void convert_error(int e){
    if(e==ERANGE)*nvg_errno_location()=34;
    else if(e==EINVAL)*nvg_errno_location()=22;
    else if(e==EDOM)*nvg_errno_location()=33;
}
#define INTCONV(T,N) T nvg_##N(const char *s,char **endp,int base){ \
    if(base!=0&&(base<2||base>36)){*nvg_errno_location()=22;return 0;} \
    int old=errno;errno=0;T v=N(s,endp,base);convert_error(errno);errno=old;return v; }
#define FPCONV(T,N) T nvg_##N(const char *s,char **endp){ \
    int old=errno;errno=0;T v=N(s,endp);convert_error(errno);errno=old;return v; }
INTCONV(long,strtol)
INTCONV(unsigned long,strtoul)
INTCONV(long long,strtoll)
INTCONV(unsigned long long,strtoull)
FPCONV(double,strtod)
FPCONV(float,strtof)
FPCONV(long double,strtold)
char *nvg_strdup(const char *s){
    size_t n=strlen(s);
    if(n>=PTRDIFF_MAX){*nvg_errno_location()=12;return NULL;}
    char *p=nvg_malloc(n+1);if(p)memcpy(p,s,n+1);return p;
}
int64_t nvg_time(int64_t *out){
    int old=errno;errno=0;time_t v=time(NULL);int e=errno;errno=old;
    if(v==(time_t)-1&&e)*nvg_errno_location()=e==EOVERFLOW?75:5;
    if(out)*out=(int64_t)v;
    return (int64_t)v;
}

/* Stage 149 (DLSS snippet): libm fminf/roundf, exact IEEE operations with no errno or rounding-mode dependence */
float nvg_fminf(float a,float b){return fminf(a,b);}
float nvg_fmaxf(float a,float b){return fmaxf(a,b);}
float nvg_roundf(float a){return roundf(a);}
/* libgcc's 128-bit unsigned division (cuBLAS): the host compiler's own, same ABI (two 128-bit integers by value) */
unsigned __int128 nvg___udivti3(unsigned __int128 a,unsigned __int128 b){return a/b;}
float nvg_fmaf(float a,float b,float c){return fmaf(a,b,c);}   /* cuBLAS */
/* cuRAND, cuSOLVER, NPP and libstdc++ */
double nvg_fmin(double a,double b){return fmin(a,b);}
float nvg_frexpf(float x,int *e){return frexpf(x,e);}
long double nvg_frexpl(long double x,int *e){return frexpl(x,e);}
int nvg___isnan(double x){return isnan(x)?1:0;}
/* glibc x86 rounding modes (the x87 control word's bits); Darwin x86-64 uses the same values */
int nvg_fegetround(void){int m=fegetround();return m==FE_DOWNWARD?0x400:m==FE_UPWARD?0x800:m==FE_TOWARDZERO?0xc00:0;}
int nvg_fesetround(int m){
    if(m&~0xc00)return 1;
    return fesetround(m==0x400?FE_DOWNWARD:m==0x800?FE_UPWARD:m==0xc00?FE_TOWARDZERO:FE_TONEAREST);
}
