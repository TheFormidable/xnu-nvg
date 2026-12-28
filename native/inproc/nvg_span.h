/* Whether [off, off+len) lies inside a module's span. off + len is never formed: a manifest value near 2^64 would
 * wrap and pass. */
#ifndef NVG_SPAN_H
#define NVG_SPAN_H
#include <stdint.h>
static inline int nvg_in_span(uint64_t off, uint64_t len, uint64_t span) { return len <= span && off <= span - len; }
#endif
