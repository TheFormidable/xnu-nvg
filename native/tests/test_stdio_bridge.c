#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <errno.h>
#include <assert.h>
#include <unistd.h>
int *nvg_errno_location(void);
void *nvg_stdio_slot(unsigned);
FILE *nvg_fopen64(const char*,const char*);
char *nvg_fgets(char*,int,FILE*);
FILE *nvg_fdopen(int,const char*);
int nvg_fclose(FILE*);
int nvg_fprintf(FILE*,const char*,...);
int nvg___isoc99_fscanf(FILE*,const char*,...);
int nvg___isoc99_sscanf(const char*,const char*,...);
int nvg_sscanf(const char*,const char*,...);
int nvg_snprintf(char*,size_t,const char*,...);
int nvg_vsnprintf(char*,size_t,const char*,va_list);
int nvg_fseeko64(FILE*,int64_t,int);
int64_t nvg_ftello64(FILE*);
int nvg_fflush(FILE*);
int nvg_fileno(FILE*);
size_t nvg_fread(void*,size_t,size_t,FILE*);
size_t nvg_fwrite(const void*,size_t,size_t,FILE*);
int nvg_feof(FILE*);
int nvg_ferror(FILE*);
static int format(char *p,size_t n,const char *f,...){
    va_list ap;va_start(ap,f);int v=nvg_vsnprintf(p,n,f,ap);va_end(ap);return v;
}
int main(void){
    assert(*(FILE**)nvg_stdio_slot(0)==stdin);
    assert(*(FILE**)nvg_stdio_slot(1)==stdout);
    assert(*(FILE**)nvg_stdio_slot(2)==stderr);
    assert(nvg_stdio_slot(3)==NULL);
    int *e=nvg_errno_location();*e=77;errno=EBUSY;
    char text[128];
    assert(format(text,sizeof(text),"%s:%d:%.2f:%llx","GPU",5050,1.25,0x123ULL)==17);
    assert(!strcmp(text,"GPU:5050:1.25:123")&&*e==77&&errno==EBUSY);
    assert(nvg_snprintf(text,4,"%s","abcdef")==6&&!strcmp(text,"abc"));
    assert(nvg_snprintf(NULL,0,"%d",123)==3);
    assert(nvg_snprintf(text,sizeof(text),"%m")==-1&&*e==22);
    int n=77;assert(nvg_snprintf(text,sizeof(text),"%n",&n)==-1&&n==77);
    int id=0;double x=0;
    assert(nvg___isoc99_sscanf("5050 1.25","%d %lf",&id,&x)==2&&id==5050&&x==1.25);
    assert(nvg_sscanf("word","%as",text)==-1&&*e==22);
    assert(nvg___isoc99_sscanf("word","%ms",&n)==-1);
    char path[]="/tmp/nvg-stdio-XXXXXX";int fd=mkstemp(path);assert(fd>=0);
    FILE *f=nvg_fdopen(fd,"w+");assert(f&&nvg_fileno(f)==fd);
    assert(nvg_fprintf(f,"%d %.2f\n",5050,1.25)==10);
    assert(!nvg_fflush(f)&&nvg_ftello64(f)==10);
    assert(!nvg_fseeko64(f,0,SEEK_SET));
    assert(nvg___isoc99_fscanf(f,"%d %lf",&id,&x)==2&&id==5050&&x==1.25);
    assert(!nvg_fseeko64(f,0,SEEK_SET));
    assert(nvg_fread(text,1,sizeof(text),f)==10&&nvg_feof(f)&&!nvg_ferror(f));
    assert(!nvg_fclose(f));
    f=nvg_fopen64(path,"ab");assert(f&&nvg_fwrite("!",1,1,f)==1&&!nvg_fclose(f));
    assert(!unlink(path));
    assert(!nvg_fopen64(path,"r")&&*e==2);
    assert(!nvg_fopen64(path,"re")&&*e==22);
    {FILE *t=nvg_fopen64(path,"rt");assert(t);assert(!fclose(t));}   /* glibc ignores "t" */
    {   /* /proc/meminfo: the host's memory in the Linux format (the driver sizes its system-memory heap from MemTotal) */
        FILE *mi=nvg_fopen64("/proc/meminfo","r");char line[160];unsigned long long total=0,avail=0;
        assert(mi);
        while(nvg_fgets(line,sizeof line,mi)){
            (void)sscanf(line,"MemTotal: %llu kB",&total);
            (void)sscanf(line,"MemAvailable: %llu kB",&avail);
        }
        assert(!nvg_fclose(mi)&&total>=(64u<<10)&&avail&&avail<=total);
    }
    puts("STDIO_ABI_FIXTURE PASS: native variadics, opaque streams, data slots, format refusal, file IO and errno");
}
