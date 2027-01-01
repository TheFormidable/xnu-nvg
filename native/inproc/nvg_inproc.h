#ifndef NVG_INPROC_H
#define NVG_INPROC_H
#include <stddef.h>
#include <stdint.h>
int nvg_inproc_load(void);
int nvg_inproc_load_for(const char *soname);   /* the same, for a program that is going to open this library at once */
void *nvg_inproc_gipa(void);
uint32_t nvg_inproc_icd_version(void);
const char *nvg_inproc_error(void);
void *nvg_inproc_abi_symbol(const char *name);
void *nvg_inproc_export(const char *module, const char *symbol);
int nvg_inproc_identity(char *out, size_t cap);
int nvg_inproc_optional(char *out, size_t cap);
/* The vendor directory the runtime maps NVIDIA's modules from (NVG_DRIVER_DIR or the default), resolved; NULL before
 * the runtime loaded. NGX takes its snippet directory from here (metal/core/nvg_ngx.h). */
const char *nvg_inproc_driver_dir(void);
int nvg_inproc_owner(const void *address, const char **module, uint64_t *offset);
#endif
