/* nvg_ngx_probe.h: API C de la sonda NGX/DLSS (DLSS SDK 310.9.16, Vulkan). */
#ifndef NVG_NGX_PROBE_H
#define NVG_NGX_PROBE_H
#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES 1
#endif
#include <vulkan/vulkan.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Devuelven el NVSDK_NGX_Result: 1 = éxito, 0xBAD000xx = error (ver nvsdk_ngx_defs.h). */
int nvg_ngx_probe_init(VkInstance instance, VkPhysicalDevice pd, VkDevice device,
                       PFN_vkGetInstanceProcAddr gipa, PFN_vkGetDeviceProcAddr gdpa,
                       const char *app_data_dir, const char *snippet_dir);
/* min_driver = (major << 16) | minor del driver mínimo que pide DLSS SR. */
int nvg_ngx_probe_dlss_caps(int *available, int *needs_update, unsigned *min_driver);
/* Graba la creación de DLSS SR 960x540 -> 1920x1080 (MaxPerf, MVLowRes|AutoExposure) en cmd.
   La app debe enviar cmd y esperar antes de evaluar. */
int nvg_ngx_probe_dlss_create(VkCommandBuffer cmd);
/* Crea imágenes propias (color RGBA16F, MV RG16F, depth R32F 960x540; salida RGBA16F 1920x1080),
   las limpia a valores conocidos, graba el eval y una copia de la salida a un buffer host-visible. */
int nvg_ngx_probe_dlss_eval(VkCommandBuffer cmd);
/* Tras enviar y esperar el cmd del eval: lee la salida. Devuelve 0 si pudo leer. */
int nvg_ngx_probe_dlss_eval_result(float rgba_center[4], unsigned *nonzero_pixels);
int nvg_ngx_probe_dlss_release(void);
int nvg_ngx_probe_shutdown(void);
const char *nvg_ngx_probe_sdk_version(void);
/* Extensiones de instancia y de dispositivo que NGX necesita; llamar antes de crear la instancia
   y el dispositivo (las cadenas pertenecen a NGX). */
int nvg_ngx_probe_required_extensions(unsigned *n_inst, const char ***inst_exts,
                                      unsigned *n_dev, const char ***dev_exts);

#ifdef __cplusplus
}
#endif
#endif
