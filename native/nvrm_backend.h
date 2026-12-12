#ifndef NVG_NVRM_BACKEND_H
#define NVG_NVRM_BACKEND_H
#include <stdint.h>
/* Host-only lifecycle; positive Linux errno. No ELF imports.
 * Exclusive ownership of the VFD registry while active. */
struct nvg_nvrm_stats {
    uint64_t opened,closed,caps_ok,open_failed,close_failed,caps_failed;
    uint64_t last_io_status;
};
_Static_assert(sizeof(struct nvg_nvrm_stats)==56,"NVRM diagnostics ABI");
int nvg_nvrm_start(void);
int nvg_nvrm_stop(void);
int nvg_nvrm_stats(struct nvg_nvrm_stats *);
int nvg_nvrm_start_registration_probe(void);
int nvg_nvrm_start_root_probe(void);
int nvg_nvrm_start_worker_roots(void);
int nvg_nvrm_start_hierarchy_probe(void);
int nvg_nvrm_start_mapping_probe(void);
int nvg_nvrm_start_dma_probe(void);
int nvg_nvrm_transport_service_count_v1(void); /* -1 query error, 0 absent, 1 expected, >1 ambiguous */
const char *nvg_nvrm_adapter_name(void);  /* "legacy-v0" or "xnvg-v1" (K1) */
#endif
