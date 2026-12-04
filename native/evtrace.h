#ifndef NVG_EVTRACE_H
#define NVG_EVTRACE_H
#include <stdint.h>
/* Opt-in timing trace for the fence/event wait path (Stage 144 event
 * latency probe). Records only; never changes a result or a timeout. */
struct nvg_evtrace_rec {uint32_t kind;int32_t a,b,c,result,pad;uint64_t start_ns,elapsed_ns;};
_Static_assert(sizeof(struct nvg_evtrace_rec)==40,"evtrace record");
enum {NVG_EVTRACE_POLL=1,NVG_EVTRACE_EVENT_WAIT=2,NVG_EVTRACE_SLEEP=3};
uint64_t nvg_evtrace_now(void);
int nvg_evtrace_on(void);
void nvg_evtrace_record(uint32_t kind,int32_t a,int32_t b,int32_t c,int32_t result,uint64_t start_ns);
void nvg_evtrace_enable(int on);
uint64_t nvg_evtrace_read(struct nvg_evtrace_rec *out,uint64_t cap);
#endif
