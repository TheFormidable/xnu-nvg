/* nvg_ngx_probe.h: API C de la sonda NGX/DLSS (DLSS SDK 310.9.16, Vulkan). Versión 2.
 *
 * La v2 es compatible hacia atrás con la v1: las funciones v1 conservan nombre, firma y comportamiento
 * (dlss_create sigue siendo 960x540 -> 1920x1080 MaxPerf, dlss_eval sigue usando el color plano
 * (0.25,0.5,0.75,1)). Todo lo nuevo son funciones añadidas.
 *
 * Convenciones:
 *  - Salvo que se indique otra cosa, las funciones devuelven el NVSDK_NGX_Result: 1 = éxito,
 *    0xBAD000xx = error (ver nvsdk_ngx_defs.h).
 *  - Las funciones *_create / *_eval graban en el VkCommandBuffer que pasa la app; la app lo envía y
 *    espera (fence) antes de llamar a la siguiente función que lea resultados (*_stats, *_eval_result)
 *    o que libere recursos (*_release, shutdown).
 *  - Ninguna función hace vkQueueSubmit: la sonda no conoce la cola.
 */
#ifndef NVG_NGX_PROBE_H
#define NVG_NGX_PROBE_H
#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES 1
#endif
#include <stdint.h>
#include <vulkan/vulkan.h>
#ifdef __cplusplus
extern "C" {
#endif

#define NVG_NGX_PROBE_API_VERSION 5

/* ------------------------------------------------------------------------------------------ v1 */
int nvg_ngx_probe_init(VkInstance instance, VkPhysicalDevice pd, VkDevice device,
                       PFN_vkGetInstanceProcAddr gipa, PFN_vkGetDeviceProcAddr gdpa,
                       const char *app_data_dir, const char *snippet_dir);
/* min_driver = (major << 16) | minor del driver mínimo que pide DLSS SR. */
int nvg_ngx_probe_dlss_caps(int *available, int *needs_update, unsigned *min_driver);
/* Graba la creación de DLSS SR 960x540 -> 1920x1080 (MaxPerf, MVLowRes|AutoExposure) en cmd. */
int nvg_ngx_probe_dlss_create(VkCommandBuffer cmd);
/* Color plano (0.25,0.5,0.75,1), MV 0, depth 0.5, InReset=1, salida RGBA16F; graba eval + copia de
   la salida a un buffer host-visible. Con la v2 usa las dimensiones del feature creado (create o create2). */
int nvg_ngx_probe_dlss_eval(VkCommandBuffer cmd);
/* Tras enviar y esperar el cmd del eval: lee la salida. Devuelve 0 si pudo leer. */
int nvg_ngx_probe_dlss_eval_result(float rgba_center[4], unsigned *nonzero_pixels);
int nvg_ngx_probe_dlss_release(void);
int nvg_ngx_probe_shutdown(void);
const char *nvg_ngx_probe_sdk_version(void);
int nvg_ngx_probe_required_extensions(unsigned *n_inst, const char ***inst_exts,
                                      unsigned *n_dev, const char ***dev_exts);

/* ------------------------------------------------------------------------------------------ v2 */

/* Devuelve NVG_NGX_PROBE_API_VERSION (2). No es un NVSDK_NGX_Result. */
int nvg_ngx_probe_api_version(void);

/* Reuso de recursos entre evals (modo sustain de rt_probe). Con on=1, un eval sin reset de SR, RR o FG cuyo eval
 * anterior del mismo feature se grabo bien reutiliza sus imagenes, su memoria y sus entradas: solo graba el evaluate y
 * el readback (FG ademas copia el backbuffer desde un staging ya subido para cur modulo 64). Con on=0 (por defecto)
 * cada eval lo crea todo de nuevo, como antes. Devuelve el valor anterior. Opcional: una sonda antigua no lo exporta.
 * NVG_NGX_PROFILE=1 (entorno) imprime una linea "PROFILE" por eval con los microsegundos de CPU de cada paso. */
int nvg_ngx_probe_set_reuse(int on);

/* Ids de feature NGX (NVSDK_NGX_Feature) que aceptan las funciones genéricas. */
#define NVG_NGX_FEATURE_SUPER_SAMPLING      1   /* DLSS SR / DLAA          (snippet dlss)  */
#define NVG_NGX_FEATURE_FRAME_GENERATION    11  /* DLSS FG / MFG           (snippet dlssg) */
#define NVG_NGX_FEATURE_RAY_RECONSTRUCTION  13  /* DLSS RR (DLSS-D)        (snippet dlssd) */

/* Valores de calidad (NVSDK_NGX_PerfQuality_Value). DLAA exige entrada = salida. */
#define NVG_NGX_PQ_MAX_PERF          0  /* Performance       */
#define NVG_NGX_PQ_BALANCED          1
#define NVG_NGX_PQ_MAX_QUALITY       2  /* Quality           */
#define NVG_NGX_PQ_ULTRA_PERFORMANCE 3
#define NVG_NGX_PQ_ULTRA_QUALITY     4
#define NVG_NGX_PQ_DLAA              5

/* Flags de creación (NVSDK_NGX_DLSS_Feature_Flags) que usa la sonda. Si falta MVLOWRES, la sonda crea los
   vectores de movimiento a resolución de salida, como exige DLSS. */
#define NVG_NGX_FLAG_IS_HDR          (1 << 0)
#define NVG_NGX_FLAG_MV_LOWRES       (1 << 1)
#define NVG_NGX_FLAG_MV_JITTERED     (1 << 2)
#define NVG_NGX_FLAG_DEPTH_INVERTED  (1 << 3)
#define NVG_NGX_FLAG_AUTO_EXPOSURE   (1 << 6)

/* Patrones de entrada que la sonda sube por staging (vkCmdCopyBufferToImage):
   FLAT:     (0.25, 0.5, 0.75, 1) en todo el color (igual que v1).
   GRADIENT_CHECKER: r = x/(w-1), g = y/(h-1), b = 0.8 si ((x>>4)+(y>>4)) es impar si no 0.2, a = 1
             (coordenadas en píxeles de la imagen de entrada). */
#define NVG_NGX_PATTERN_FLAT              0
#define NVG_NGX_PATTERN_GRADIENT_CHECKER  1

/* Estadísticas de una salida frente a una referencia calculada en CPU.
   SR/RR: referencia = interpolación bilineal (centros de píxel, borde clamp) del patrón de entrada ya
   cuantizado a half. FG: referencia = patrón desplazado a la posición intermedia (ver fg_eval).
   Los errores son |salida - referencia| sobre los canales RGB, en las unidades del formato (0..1). */
typedef struct nvg_ngx_probe_stats {
    uint32_t width, height;          /* dimensiones de la salida leída */
    uint32_t compared_pixels;        /* píxeles comparados (FG excluye un margen lateral) */
    uint32_t written_pixels;         /* píxeles de toda la salida con RGB != 0 */
    uint32_t nonfinite_pixels;       /* píxeles con algún canal NaN/Inf */
    float mean_abs_err;              /* media de |out-ref| sobre RGB y píxeles comparados */
    float max_abs_err;               /* máximo de |out-ref| sobre RGB */
    uint32_t max_err_x, max_err_y;   /* dónde está el máximo */
    float mean_abs_err_rgb[3];       /* media por canal */
    float out_mean[3], ref_mean[3];  /* medias de salida y referencia (detectan sesgos) */
    uint32_t sample_x[5], sample_y[5];        /* centro, (w/4,h/4), (3w/4,h/4), (w/4,3h/4), (3w/4,3h/4) */
    float sample_out[5][4], sample_ref[5][4]; /* RGBA de salida y de referencia en esas posiciones */
    float gpu_ms;                    /* tiempo de GPU del EvaluateFeature (timestamps), -1 si no hay */
    float ref_shift_px;              /* FG: desplazamiento de la referencia; SR/RR: 0 */
} nvg_ngx_probe_stats;

/* Familia de cola en la que la app enviará los cmd; sirve para saber si hay timestamps
   (timestampValidBits). Por defecto 0. Llamar después de init. Devuelve 0. */
int nvg_ngx_probe_set_queue_family(uint32_t family);

/* Requisitos de un feature ANTES de crear el dispositivo (no requiere init):
   - instance/pd pueden ser VK_NULL_HANDLE: entonces solo se consultan las extensiones de instancia.
   - supported_bits: NVSDK_NGX_Feature_Support_Result (0 = soportado). min_hw_arch: NV_GPU_ARCHITECTURE_ID.
   - min_os: buffer de 256 bytes (puede ser NULL).
   - Los arrays de VkExtensionProperties pertenecen a NGX.
   Devuelve el NVSDK_NGX_Result de la primera llamada que falle, o 1. */
int nvg_ngx_probe_feature_requirements(int feature, VkInstance instance, VkPhysicalDevice pd,
                                       const char *app_data_dir, const char *snippet_dir,
                                       int *supported_bits, unsigned *min_hw_arch, char *min_os);
int nvg_ngx_probe_feature_extensions(int feature, VkInstance instance, VkPhysicalDevice pd,
                                     const char *app_data_dir, const char *snippet_dir,
                                     unsigned *n_inst, const VkExtensionProperties **inst_exts,
                                     unsigned *n_dev, const VkExtensionProperties **dev_exts);

/* --- DLSS SR / DLAA --- */
/* Resolución de render óptima que propone el snippet para una salida y un modo (NGX_DLSS_GET_OPTIMAL_SETTINGS).
   Cualquier puntero de salida puede ser NULL. */
int nvg_ngx_probe_dlss_optimal(unsigned out_w, unsigned out_h, int perf_quality,
                               unsigned *in_w, unsigned *in_h,
                               unsigned *min_w, unsigned *min_h, unsigned *max_w, unsigned *max_h);
/* Crea DLSS SR con dimensiones, modo y flags dados. DLAA (perf_quality 5) exige in == out.
   Si ya hay un feature SR creado devuelve FAIL_FeatureAlreadyExists: llamar antes a dlss_release. */
int nvg_ngx_probe_dlss_create2(VkCommandBuffer cmd, unsigned in_w, unsigned in_h, unsigned out_w, unsigned out_h,
                               int perf_quality, int flags);
/* Sube el patrón al color (staging), MV 0, depth 0.5 (lineal), graba el eval con timestamps y la copia
   de la salida. reset: InReset de DLSS. */
int nvg_ngx_probe_dlss_eval2(VkCommandBuffer cmd, unsigned pattern, int reset);
/* Tras esperar el cmd de dlss_eval/dlss_eval2: estadísticas frente a la bilineal en CPU. Devuelve 0 si pudo leer. */
int nvg_ngx_probe_dlss_stats(nvg_ngx_probe_stats *out);
/* v4 (metal/docs/13 §6, H1 y H2): eval sobre una escena analítica muestreada con un desplazamiento de subpíxel.
   El color de entrada (RGBA16F) es la escena en ((x + 0.5 + sample_dx) / in_w, (y + 0.5 + sample_dy) / in_h):
     r = 0.5 + 0.4 sin(2π u out_w / 5), g = 0.5 + 0.4 sin(2π v out_h / 5),
     b = 0.8 si frac(24 u + 13.5 v) < 0.5 si no 0.2, todo por scale (scale > 1: contenido HDR); a = 1.
   InJitterOffset = (ngx_jx, ngx_jy) tal cual: el signo es lo que se mide. MV 0, depth 0.5.
   dlss_stats compara entonces con la escena en el centro de cada píxel de salida (sin bilineal), sin borde de 8 px. */
int nvg_ngx_probe_dlss_eval_jitter(VkCommandBuffer cmd, float sample_dx, float sample_dy, float ngx_jx, float ngx_jy,
                                   float scale, int reset);

/* --- Ray Reconstruction (DLSS-D) --- */
/* Caps de NVSDK_NGX_Feature_RayReconstruction (parámetros SuperSamplingDenoising.*). init_result puede ser NULL. */
int nvg_ngx_probe_rr_caps(int *available, int *needs_update, unsigned *min_driver, int *init_result);
/* NGX_VULKAN_CREATE_DLSSD_EXT1: denoise DLUnified, roughness sin empaquetar, depth lineal. DLAA exige in == out. */
int nvg_ngx_probe_rr_create(VkCommandBuffer cmd, unsigned in_w, unsigned in_h, unsigned out_w, unsigned out_h,
                            int perf_quality, int flags);
/* Guide buffers con valores conocidos (resolución de entrada):
   color = patrón; albedo difuso (0.5,0.5,0.5); albedo especular (0.04,0.04,0.04); normales (0,0,-1) RGBA16F;
   rugosidad 0.5 (R16F); depth lineal 10.0 (R32F); MV 0; distancia de impacto especular 10.0 (R16F);
   matrices world->view = identidad, view->clip = perspectiva 90 grados (fila mayor, near 0.1, far 1000). */
int nvg_ngx_probe_rr_eval(VkCommandBuffer cmd, unsigned pattern, int reset);
int nvg_ngx_probe_rr_stats(nvg_ngx_probe_stats *out);
int nvg_ngx_probe_rr_release(void);

/* --- Frame Generation / Multi Frame Generation (DLSS-G) --- */
/* Caps de NVSDK_NGX_Feature_FrameGeneration; multi_frame_count_max = DLSSG.MultiFrameCountMax
   (0 si NGX no lo publica; 1 = solo 2x; 3 = hasta 4x). Cualquier puntero puede ser NULL. */
int nvg_ngx_probe_fg_caps(int *available, int *needs_update, unsigned *min_driver, int *init_result,
                          unsigned *multi_frame_count_max);
/* Crea DLSS-G para un backbuffer w x h. backbuffer_format: VK_FORMAT_R8G8B8A8_UNORM o
   VK_FORMAT_R16G16B16A16_SFLOAT (los que la sonda sabe subir y leer). Depth y MV a la misma resolución. */
int nvg_ngx_probe_fg_create(VkCommandBuffer cmd, unsigned w, unsigned h, VkFormat backbuffer_format);
/* Un EvaluateFeature de DLSS-G (genera UN frame intermedio):
   - backbuffer = patrón periódico desplazado cur_shift_px en x:
       xm = (x - shift) mod 64; r = 0.1 + 0.8 * triángulo(xm/64); g = y/(h-1);
       b = 0.8 si (floor(xm/32) + (y>>5)) es impar si no 0.2; a = 1.
   - MV (RG16F, píxeles) = prev_shift_px - cur_shift_px en x, 0 en y (de actual a previo); depth 0.5 (R32F, no invertida).
   - multi_frame_count >= 1, 1 <= multi_frame_index <= multi_frame_count (MFG: llamar count veces).
   - Referencia de fg_stats: patrón desplazado prev + (cur - prev) * index / (count + 1); se excluye un margen
     lateral de |cur - prev| + 8 píxeles.
   - El primer eval debe llevar reset = 1 (no hay frame previo). */
int nvg_ngx_probe_fg_eval(VkCommandBuffer cmd, int prev_shift_px, int cur_shift_px,
                          unsigned multi_frame_count, unsigned multi_frame_index, int reset);
int nvg_ngx_probe_fg_stats(nvg_ngx_probe_stats *out);
int nvg_ngx_probe_fg_release(void);

/* ------------------------------------------------------------------------------------------ v3 */
/* Lo que usa NVGMetal para servir MetalFX con DLSS (metal/docs/13): features por handle (varios a la vez, uno por
 * escalador de la app) sobre las imágenes de la app, sin imágenes propias ni readback. Mismas reglas que v1/v2:
 * graban en el VkCommandBuffer del llamante, nunca envían. El llamante deja cada imagen en VK_IMAGE_LAYOUT_GENERAL y
 * pone las barreras antes y después (NGX lee en compute y escribe la salida en compute). Thread-safe: un mutex
 * propio serializa todas las llamadas de v3. */
typedef struct nvg_ngx_res {
    VkImage image; VkImageView view; VkFormat format; uint32_t width, height;  /* image == 0: ausente */
} nvg_ngx_res;
typedef struct nvg_ngx_create {
    uint32_t in_w, in_h, out_w, out_h;
    int perf_quality, flags;                       /* NVSDK_NGX_PerfQuality_Value, NVSDK_NGX_DLSS_Feature_Flags */
    int rr;                                        /* 1: Ray Reconstruction (DLSS-D); 0: SR/DLAA */
    int roughness_mode, depth_type, denoise_mode;  /* solo RR */
} nvg_ngx_create;
typedef struct nvg_ngx_eval {
    nvg_ngx_res color, depth, motion, output, exposure, bias;   /* exposure y bias opcionales */
    nvg_ngx_res normals, diffuse_albedo, specular_albedo, roughness, specular_hit_distance;   /* solo RR */
    float jitter_x, jitter_y, mv_scale_x, mv_scale_y, pre_exposure, exposure_scale;
    uint32_t subrect_w, subrect_h;
    int reset;
    float world_to_view[16], view_to_clip[16];     /* solo RR: fila mayor, v * M */
    float frame_time_ms;                           /* solo RR: 0 = no se pasa */
} nvg_ngx_eval;
/* Disponibilidad tras init: sr/rr = *_Available && FeatureInitResult de éxito. 0 o NVSDK_NGX_Result. */
int nvg_ngx_probe_mfx_available(int *sr, int *rr);
/* NGX_DLSS(D)_GET_OPTIMAL_SETTINGS para out_w x out_h y un PerfQuality; rr elige la tabla de DLSS-D. */
int nvg_ngx_probe_mfx_optimal(int rr, unsigned out_w, unsigned out_h, int perf_quality, unsigned *opt_w, unsigned *opt_h,
                              unsigned *min_w, unsigned *min_h, unsigned *max_w, unsigned *max_h);
int nvg_ngx_probe_mfx_create(VkCommandBuffer cmd, const nvg_ngx_create *c, void **feature);
int nvg_ngx_probe_mfx_evaluate(VkCommandBuffer cmd, void *feature, const nvg_ngx_eval *e);
/* Después de que la GPU termine con todo lo grabado para el feature. */
int nvg_ngx_probe_mfx_release(void *feature);

/* ------------------------------------------------------------------------------------------ v5 */
/* DLSS Frame Generation sobre las imagenes de la app. Se libera con nvg_ngx_probe_mfx_release. */
typedef struct nvg_ngx_fg_create { uint32_t w, h, in_w, in_h, format; int hdr, depth_inverted; } nvg_ngx_fg_create;
typedef struct nvg_ngx_fg_eval {
    nvg_ngx_res color, depth, motion, output, ui;                 /* ui opcional */
    float jitter_x, jitter_y, mv_scale_x, mv_scale_y;
    float view_to_clip[16], clip_to_view[16], clip_to_prev[16], prev_to_clip[16];   /* fila mayor, v * M */
    float cam_pos[3], cam_up[3], cam_right[3], cam_fwd[3];
    float near_z, far_z, fov_y, aspect;
    int reset, camera_motion_included, depth_inverted, hdr;
    uint32_t multi_count, multi_index;                            /* 1..count fotogramas generados por par */
    uint64_t frame_id;                                            /* +1 por fotograma real */
} nvg_ngx_fg_eval;
/* 1 si NGX ofrece DLSS-G; multi_max: fotogramas generados por par como maximo. */
int nvg_ngx_probe_mfx_fg_available(unsigned *multi_max);
int nvg_ngx_probe_mfx_fg_create(VkCommandBuffer cmd, const nvg_ngx_fg_create *c, void **feature);
int nvg_ngx_probe_mfx_fg_evaluate(VkCommandBuffer cmd, void *feature, const nvg_ngx_fg_eval *e);

#ifdef __cplusplus
}
#endif
#endif
