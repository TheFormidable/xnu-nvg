#ifndef NVG_TLS_RUNTIME_H
#define NVG_TLS_RUNTIME_H
#include <stddef.h>
#include <stdint.h>
/* Register templates before freeze; IDs are 1..128. Process lifetime registry.
 * All addresses returned are owned by the current thread. No vendor code is run. */
struct nvg_tls_index { uint64_t module; uint64_t offset; };
int nvg_tls_register(unsigned id, const void *data, size_t filesz, size_t memsz, size_t alignment);
int nvg_tls_freeze(void);
void *nvg_tls_get_addr(const struct nvg_tls_index *index);
#endif
