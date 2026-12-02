/* Linux/glibc default rand sequence: degree-31 additive generator.
 * Separate guest state, never modifies the host libc PRNG. Not cryptographic. */
#include <stdint.h>
#include <pthread.h>
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static uint32_t state[31];
static unsigned front,rear;
static int initialized;
static uint32_t step(void){
    uint32_t v=state[front]+state[rear];
    state[front]=v;
    if(++front==31)front=0;
    if(++rear==31)rear=0;
    return v>>1;
}
static void seed_state(unsigned seed){
    if(!seed)seed=1;
    state[0]=(uint32_t)seed;
    int64_t word=seed<=INT32_MAX?(int64_t)seed:(int64_t)seed-INT64_C(4294967296);
    for(unsigned i=1;i<31;i++){
        int64_t hi=word/127773,lo=word%127773;
        word=16807*lo-2836*hi;
        if(word<0)word+=2147483647;
        state[i]=(uint32_t)word;
    }
    front=3;rear=0;
    for(unsigned i=0;i<310;i++)(void)step();
    initialized=1;
}
void nvg_srand(unsigned seed){
    pthread_mutex_lock(&lock);seed_state(seed);pthread_mutex_unlock(&lock);
}
int nvg_rand(void){
    pthread_mutex_lock(&lock);
    if(!initialized)seed_state(1);
    int v=(int)step();pthread_mutex_unlock(&lock);return v;
}
