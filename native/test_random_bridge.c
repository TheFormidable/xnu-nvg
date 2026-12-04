#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <pthread.h>
#include <stdlib.h>
int nvg_rand(void);
int nvg_rand_r(unsigned *);
void nvg_srand(unsigned);
static int values[4][1000];
static void *worker(void *p){
    unsigned i=*(unsigned*)p;
    for(unsigned j=0;j<1000;j++)values[i][j]=nvg_rand();
    return NULL;
}
static int cmp(const void *a,const void *b){
    int x=*(const int*)a,y=*(const int*)b;return (x>y)-(x<y);
}
int main(void){
    const int one[]={1804289383,846930886,1681692777,1714636915,1957747793};
    for(unsigned i=0;i<5;i++)assert(nvg_rand()==one[i]);
    nvg_srand(0);for(unsigned i=0;i<5;i++)assert(nvg_rand()==one[i]);
    nvg_srand(42);assert(nvg_rand()==71876166&&nvg_rand()==708592740);
#ifdef __linux__
    for(unsigned s=0;s<5;s++){
        unsigned seed=s==4?UINT32_MAX:s*123456789u;
        srand(seed);nvg_srand(seed);
        for(unsigned i=0;i<10000;i++)assert(nvg_rand()==rand());
    }
#endif
    int expected[4000],actual[4000];nvg_srand(17);
    for(unsigned i=0;i<4000;i++)expected[i]=nvg_rand();
    nvg_srand(17);pthread_t t[4];unsigned ids[4]={0,1,2,3};
    for(unsigned i=0;i<4;i++)assert(!pthread_create(&t[i],NULL,worker,&ids[i]));
    for(unsigned i=0;i<4;i++)assert(!pthread_join(t[i],NULL));
    for(unsigned i=0;i<4;i++)for(unsigned j=0;j<1000;j++)actual[i*1000+j]=values[i][j];
    qsort(expected,4000,sizeof(int),cmp);qsort(actual,4000,sizeof(int),cmp);
    for(unsigned i=0;i<4000;i++)assert(actual[i]==expected[i]);
    {   /* rand_r: glibc's three-step LCG, caller state only, 31-bit results */
        unsigned a=1,b=1;int x=nvg_rand_r(&a);assert(x==nvg_rand_r(&b)&&a==b&&x>=0);
        unsigned n=1;n=n*1103515245u+12345u;unsigned r=(n/65536u)%2048u;n=n*1103515245u+12345u;r=(r<<10)^((n/65536u)%1024u);
        n=n*1103515245u+12345u;r=(r<<10)^((n/65536u)%1024u);
        unsigned c=1;assert(nvg_rand_r(&c)==(int)r&&c==n);
        for(unsigned k=0;k<1000;k++)assert(nvg_rand_r(&c)>=0);
    }
    puts("RANDOM_ABI_FIXTURE PASS: glibc sequence, seed reset and 4000 concurrent calls");
}
