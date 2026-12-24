# NGX/DLSS en el invitado ELF: sonda y análisis estático (2026-12-04)

> **Histórico** (archivado el 24-dic-2026, antes en `native/ngx/ngx-analisis.md`). Refleja el diseño o las mediciones de su fecha; no describe el driver actual. Estado vigente: [README](../../../README.md) y [PENDIENTES](../../../docs/PENDIENTES.md).

Driver 620.70.06 (Linux x86-64), DLSS SDK **v310.9.16** (NVIDIA/DLSS, commit `9981c6350dc58c0ce21f024fd65e31e851c31689`).
Todo se ha hecho en la nube. No se ha parcheado ningún binario de NVIDIA y no se ha simulado la GPU. Las pruebas en la nube solo cargan las librerías reales hasta donde llegan sin GPU.

## 1. Sonda `libnvg_ngx_probe.so`

| Archivo | Contenido |
|---|---|
| `libnvg_ngx_probe.so` | sha256 `38ac02599a74742eb387ee498d7b45d4b17fd5c5c6d716b9c3fd6c1e6ef0aa85`, 356 KB, ELF x86-64, SONAME `libnvg_ngx_probe.so`, sin RPATH/RUNPATH |
| `nvg_ngx_probe.cpp`, `nvg_ngx_probe.h` | Fuente y API C |
| `build.sh` | Compilación reproducible |
| `nm-undefined.txt` | `nm -D --undefined-only --with-symbol-versions` |
| `prueba_init.c`, `prueba_extensiones.c` | Programas de prueba |

**Enlace**
- `libnvsdk_ngx.a` (Linux_x86_64 del SDK) se enlaza estáticamente, igual que `-static-libstdc++ -static-libgcc`.
- Se compiló con el toolchain conda-forge gcc 13.4 y el sysroot **glibc 2.17**, de modo que solo pide `GLIBC_2.2.5 / 2.3 / 2.3.2 / 2.14 (memcpy) / 2.17 (secure_getenv)`. Con el gcc de Ubuntu 24.04 pedía hasta 2.38 (`dlopen@2.34`, `__isoc23_strtol@2.38`, `_dl_find_object@2.35`, `arc4random@2.36`).
- La sonda no importa ningún símbolo `vk*`: toda la API Vulkan entra por los proc addr que se le pasan.

**DT_NEEDED:** `libdl.so.2`, `libpthread.so.0`, `libc.so.6`, `ld-linux-x86-64.so.2`.
- `ld-linux` aparece porque `libnvsdk_ngx.a` usa `thread_local` (`NGXProgressCallbackHelper::tls_OriginalCallback`, modelo GD), que necesita `__tls_get_addr@GLIBC_2.3`.
- Con `-shared` el linker no puede relajarlo, así que no se puede quitar sin recompilar la `.a`.
- `libnvidia-ngx.so` y el snippet también tienen `ld-linux-x86-64.so.2` en NEEDED, de modo que el cargador invitado tiene que resolverlo de todas formas.

**Exportaciones** (todas devuelven `NVSDK_NGX_Result`: 1 es éxito, `0xBAD000xx` es error):

| Función | Qué hace |
|---|---|
| `nvg_ngx_probe_init(VkInstance, VkPhysicalDevice, VkDevice, PFN_vkGetInstanceProcAddr, PFN_vkGetDeviceProcAddr, const char *app_data_dir, const char *snippet_dir)` | Llama a `NVSDK_NGX_VULKAN_Init_with_ProjectID` (ProjectID propio, engine CUSTOM "1.0"). `FeatureCommonInfo.PathListInfo` es `{snippet_dir}` y el log va por callback a stderr. `NVG_NGX_LOG` = 0/1/2 fija el nivel (OFF/ON/VERBOSE). |
| `nvg_ngx_probe_dlss_caps(int *available, int *needs_update, unsigned *min_driver)` | Lee `SuperSampling.*` de `GetCapabilityParameters`. Devuelve `min_driver = (major<<16)\|minor` y además imprime `FeatureInitResult`. |
| `nvg_ngx_probe_dlss_create(VkCommandBuffer)` | `NGX_VULKAN_CREATE_DLSS_EXT1` de 960x540 a 1920x1080, MaxPerf, `MVLowRes\|AutoExposure`. La app envía el cmd y espera. |
| `nvg_ngx_probe_dlss_eval(VkCommandBuffer)` | Crea sus propias imágenes device-local: color RGBA16F, MV RG16F y depth R32F a 960x540, y la salida RGBA16F a 1920x1080. Las pasa a GENERAL y las limpia con color (0.25, 0.5, 0.75, 1), MV 0, depth 0.5 y salida 0. Después graba `NGX_VULKAN_EVALUATE_DLSS_EXT` y la copia de la salida a un buffer host-visible. |
| `nvg_ngx_probe_dlss_eval_result(float rgba_center[4], unsigned *nonzero)` | Se llama después de enviar el eval y esperar. Devuelve el píxel central y cuántos píxeles no son nulos. |
| `nvg_ngx_probe_dlss_release()`, `nvg_ngx_probe_shutdown()` | `ReleaseFeature`, `DestroyParameters` y `Shutdown1`. |
| `nvg_ngx_probe_required_extensions(...)` | **Añadida.** Devuelve las extensiones que NGX exige. Se puede llamar antes de crear la instancia y no necesita GPU. |

**Prueba en la nube** (driver real, sin GPU):
- `nvg_ngx_probe_required_extensions`:
  - Instancia: `VK_KHR_get_physical_device_properties2`.
  - Dispositivo: **`VK_NVX_binary_import`, `VK_NVX_image_view_handle`, `VK_EXT_buffer_device_address`, `VK_KHR_push_descriptor`**.
  - Las devuelve el core real y no necesita GPU.
- `nvg_ngx_probe_init` → `0xBAD00001`. El loader carga `libnvidia-ngx.so.1` y luego el core falla con `Unable to load NVML library` seguido de `unsupported hw detected`, que es lo esperado sin NVML ni GPU.

## 2. Cómo llega NGX hasta el snippet

**Loader (.a)**
- Hace `dlopen("libnvidia-ngx.so.1")` por nombre, con búsqueda global (LD_LIBRARY_PATH o ld.so.cache) y sin rutas fijas.
- Escribe `<app_data_dir>/nvsdk_ngx.log`.
- Lee `/proc/self/exe` con readlink.

**Core `libnvidia-ngx.so.620.70.06`** (SONAME `libnvidia-ngx.so.1`, sha256 `68ac7184…8942`). Verificado por desensamblado:

1. **NVML es obligatorio.**
   - El core hace `dlopen("libnvidia-ml.so.1")` y resuelve `nvmlInitWithFlags(0)`, `nvmlShutdown`, `nvmlDeviceGetCount_v2`, `nvmlDeviceGetHandleByIndex_v2`, `nvmlDeviceGetArchitecture` y `nvmlInternalGetExportTable`.
   - La export table tiene UUID `6c3efec4-8fc9-4e6c-a327-ee696e12f7c4` (bytes `c4fe3e6cc98f6c4ea327ee696e12f7c4`; la tabla existe en `libnvidia-ml.so.620.70.06`, offset 0x1cd560). El core llama a su entrada `+0x808` con `(nvmlDevice, &int)`.
   - Acepta las arquitecturas NVML 5 a 10; Blackwell es 10 y entra.
   - Si falta NVML, Init devuelve `0xBAD00001`.
   - `NV_DIRECTAMODEL_SIMCLASS` solo sirve para el simulador: **no usarlo**.
2. **Configuración.**
   - Archivos que lee: `/usr/share/nvidia/nvidia-ngx-conf.json`, `$__NGX_CONF_FILE` (solo si uid==euid y gid==egid), y `$XDG_CONFIG_HOME/nvidia-ngx-conf.json` o, si no existe, `$HOME/.config/nvidia-ngx-conf.json`.
   - Claves: `file_format_version`, `ngx_models_path`, `allow_ngx_updater` y `ngx_update_api`.
   - Si no encuentra ninguno, se queda con los valores por defecto.
3. **Carpeta de modelos y caché.**
   - `ngx_models_path` del JSON. Sin JSON usa un valor por defecto basado en `/usr/share/nvidia/ngx` más `models` (o `Staging/models`); no lo he trazado en ejecución.
   - La crea con `mkdir` recursivo (`NGXCreateModelsFolder`).
   - Dentro hay subcarpetas `app_%07llX`, `nvngx_config.txt`, `nvngx_deny_list.txt` y archivos `*_*.bin` con prefijo `Linux_amd64_`.
4. **Lock.** Usa `$XDG_RUNTIME_DIR/.nvidia-ngx-lock-…` (o `/tmp`) con el pid dentro. Para limpiar locks antiguos hace `kill(pid,0)` y `remove`.
5. **Logs.**
   - `<app_data_dir>/nvngx.log`, abierto con `open(O_WRONLY|O_CREAT, 0644)` y `ftruncate`. Si el archivo no es escribible prueba nombres alternativos.
   - Variables: `__NGX_LOG_LEVEL`, y `__NGX_LOG_PATH_OVERRIDE` (solo junto con `__NGX_ENABLE_OVERRIDE_LOG_PATH`).
6. **Búsqueda del snippet** (`NGXSecureLoadFeature`/`NGXLoadFromPath`). El orden sale de la secuencia de mensajes del código; no lo he seguido rama a rama.
   1. **Rutas de `PathListInfo`** de la app: hace `scandir` y filtra con `fnmatch("libnvidia-ngx-*.so*")` (y `*_*.bin`), con nombre `L"libnvidia-ngx-" + feature + L".so"`. Ordena con qsort, se queda con la **versión más reciente** y descarta lo que no sea un archivo regular.
   2. Override o caché del updater en la carpeta de modelos.
   3. Snippet de respaldo del driver; se desactiva con `__NGX_DISABLE_DRIVER_FALLBACK`.
   4. Builtin `libnvidia-ngx-builtin-<feature>.so*` junto al core: localiza su propia ruta con `dladdr` y, si falla, muestra «Failed to get NGX core path».
   - El driver 620.70.06 **solo trae `libnvidia-ngx-builtin-dlssd`** (RR). Para DLSS SR (`dlss`) hay que pasar `snippet_dir` con `libnvidia-ngx-dlss.so.310.9.16`.
   - **Comprobación de confianza:** sobre `realpath` y la carpeta padre, que tiene que ser un directorio. Solo endurece la comprobación si el proceso es setuid o setgid (dueño = euid/egid y sin escritura para otros). En un proceso normal no comprueba nada más.
7. **Carga firmada del snippet** (`NGXLoadLibrary` con el flag interno 0x80000 y RTLD_LAZY):
   1. `open(path, O_CLOEXEC)`.
   2. **`syscall(319 /*memfd_create*/, path, MFD_CLOEXEC|MFD_ALLOW_SEALING)`**. Si falla, usa **`mkstemp("/tmp/tmp.XXXXXX")` + `unlink`**.
   3. Copia en bloques de 1 MiB; tolera EINTR y EAGAIN con los valores de Linux, 4 y 11.
   4. `fcntl(F_ADD_SEALS=0x409, SHRINK|GROW)`, sin mirar el resultado.
   5. Verifica la sección ELF **`.nvsig`** con OpenSSL estático: cadena X509 hasta DigiCert Trusted G4 Code Signing. Almacenes de certificados: `/usr/share/nvidia/certs`, los bundles del sistema (`/etc/ssl/certs/ca-certificates.crt`, `/etc/pki/...`), `__NVIDIA_CERT_STORE` y `__SYSTEM_CERT_STORE`.
   6. **`dlopen("/proc/self/fd/%d")`**.
   - Hay 21 códigos de error, del 0 «Success» al 20 «Signature does not match». Si alguno falla, el snippet no se carga.
   - `__NV_SIGNED_LOAD_CHECK=none` salta la verificación y hace un `dlopen(path)` directo. Es una variable oficial, pero **quita una validación**, así que no la propongo como solución.
   - El snippet y `libnvidia-ngx-builtin-dlssd` llevan `.nvsig`; libcuda no.
8. **Updater** (`LaunchNGXUpdater`).
   - Hace `pipe` + `fcntl(FD_CLOEXEC)` + **`fork` + `execvp("nvidia-ngx-updater", … " -api update" " -gpuarch N")`**.
   - Si falla, solo lo registra: «Can only use files that have already been downloaded to the cache».
   - **`__NGX_DISABLE_UPDATER=1`** (exactamente "1") lo desactiva y el log dice «OTA disabled by environment». Tampoco lo lanza si la app no trae snippet y no hay override.
9. **Red.** El core **no abre red**. `socket`, `connect`, `getaddrinfo` y `gethostbyname` solo aparecen dentro de OpenSSL estático (una llamada a cada uno, en `0x1ec167` y `0x310a4c`), y no he encontrado ningún camino de NGX que los use. Las descargas las hace el proceso `nvidia-ngx-updater`.
10. **shm.** `shmget(114,1,0)` y `shmat` solo aparecen en la espera de semilla de `/dev/random` de OpenSSL, que se usa si falla `getrandom`. OpenSSL prueba primero **`syscall(318 getrandom)`**. Si falla, tolera el error.
11. **Otros.**
    - `syscall`: solo 319 (memfd), 318 (getrandom) y 202 (futex).
    - Imports con ABI antigua: `__xstat`/`__fxstat` (ver=1, `struct stat` de Linux), más `scandir`, `alphasort`, `fnmatch`, `realpath`, `dl_iterate_phdr` y `dladdr`.
    - `/proc/self/exe` se usa para detectar el nombre de la app; hay una lista `APP_NAME_*` con algunos juegos para overrides.

## 3. Snippet `libnvidia-ngx-dlss.so.310.9.16`

sha256 `30982c937afed85c96b8d313323de9a650a2eec6de1bb0f714b21750f4ce98f6`, con sección `.nvsig`.
- NEEDED: librt, libm, libc, ld-linux, libpthread y libdl, todas con `GLIBC_2.2.5/2.3`.
- Exporta `NVSDK_NGX_VULKAN_*`, `NVSDK_NGX_CUDA_*`, `NGX_SNIPPETS_GetRequiredDriverSupport` y `NVSDK_NGX_Get{ApplicationId,GPUArchitecture,SnippetVersion,APIVersion,DriverVersionEx}`.

**Qué hace**
- **Comprueba quién lo llama.** `Init_Ext` hace `dladdr(dirección de retorno)` y exige que `dli_fname` contenga **`"libnvidia-ngx.so"`**; si no, devuelve `0xBAD00002`. El `dladdr` del invitado tiene que devolver el nombre real del core.
- **Ruta Vulkan.**
  - Usa el `vkGetInstanceProcAddr`/`vkGetDeviceProcAddr` que le pasa el core desde la app. Solo si faltan hace `dlopen("libvulkan.so.1", RTLD_NOW)`.
  - Carga unas 60 funciones, entre ellas **`vkCreateCuModuleNVX`, `vkCreateCuFunctionNVX`, `vkCmdCuLaunchKernelNVX`, `vkDestroyCu{Module,Function}NVX`** (sí usa **VK_NVX_binary_import**), además de `vkGetImageViewHandleNVX`, `vkGetImageViewHandle64NVX`, `vkGetImageViewAddressNVX`, `vkCmdPushDescriptorSetKHR` y pipelines compute.
  - `vkGetBufferDeviceAddress{,KHR,EXT}` es obligatorio; si no lo encuentra, da error.
- **Kernels que lleva dentro.**
  - Cubins ELF visibles para sm_75, sm_80, sm_86 y sm_89 (662 en total), **ninguno para sm_90, sm_100 ni sm_120**.
  - PTX en texto: 161 kernels `.target sm_89` (PTX ISA 8.7) y 6 `.target sm_80` (PTX ISA 7.8).
  - Deducción, sin trazar: en la RTX 5050 el snippet pasará el **PTX** a `vkCreateCuModuleNVX` y el ICD propietario tendrá que compilarlo con JIT para sm_120.
- **Ruta CUDA** (solo `NVSDK_NGX_CUDA_Init_Ext`/`Init_Ext1`; el string `libcuda.so.1` se usa una sola vez):
  - `dlopen("libcuda.so.1")` y `dlsym("cuGetProcAddress")`.
  - Luego llama a `cuGetProcAddress(nombre, &pfn, 12080, 0)` con cuArrayCreate/Destroy/GetDescriptor, cuCtxGetDevice/SetCurrent/Synchronize, cuDestroyExternalMemory, cuDeviceGetAttribute/GetLuid/GetUuid, cuFuncSetAttribute, cuGetErrorString, cuLaunchKernel, cuMemAlloc/AllocHost/Free/FreeHost, cuMemcpy2D, cuMemcpyHtoDAsync, cuMemsetD32Async, cuMipmappedArrayDestroy, cuModuleGetFunction/LoadData/Unload, cuSurfObject{Create,Destroy,GetResourceDesc} y cuTexObject{Create,Destroy,GetResourceDesc}.
  - **La ruta Vulkan no carga libcuda.**
- **NVML en el snippet.** `SetGPUArch` solo carga `libnvidia-ml.so.1` (`nvmlInit`, `nvmlShutdown`, `nvmlDeviceGetCount`, `GetHandleByIndex`, `GetUUID` y `GetArchitecture`) si el core no le pasa la arquitectura. Lo normal es que se la pase.
- **Variables de entorno:** `__NGX_LOG_LEVEL`, `__NGX_LOG_PATH_OVERRIDE`, `__NGX_ENABLE_OVERRIDE_LOG_PATH`, `__NGX_SHOW_INDICATOR` y `__NGX_CUBIN_DISABLE_RESOURCE_CACHE`.
- **Sin** red, fork, exec ni shm. `syscall` solo usa 202 (futex) y 228 (clock_gettime). Solo escribe su propio log, que rota con el patrón `%ls_%02d.%ls`, y lee `/proc/self/exe`.

## 4. Lo que el lado Mac necesita, por orden

1. **NVML 620.70.06 funcionando en el invitado**: export table `6c3efec4-…`, entrada `+0x808`, y arquitectura 10. Sin NVML, Init se queda en `0xBAD00001`. Es el primer bloqueo.
2. `memfd_create` (syscall 319, que libcuda también usa), o bien `mkstemp` en `/tmp`, más **`dlopen("/proc/self/fd/N")`** en elfhost. `dladdr` tiene que devolver la ruta real del core (con «libnvidia-ngx.so» y su directorio).
3. Verificación de firma intacta. Hay que dar a OpenSSL `getrandom` (318) y un almacén de certificados visible (`/usr/share/nvidia/certs` o el bundle del sistema). Comprobar en `nvngx.log` si la cadena se valida.
4. Crear el VkDevice con `VK_NVX_binary_import`, `VK_NVX_image_view_handle`, `VK_EXT_buffer_device_address` y `VK_KHR_push_descriptor`, y la instancia con `VK_KHR_get_physical_device_properties2`. El ICD propietario tiene que aceptar PTX sm_89 en `vkCreateCuModuleNVX` (JIT a sm_120).
5. `__NGX_DISABLE_UPDATER=1` para evitar `fork`/`execvp`. Su fallo se tolera, pero conviene no depender de ello.
6. `snippet_dir` debe apuntar a la carpeta con `libnvidia-ngx-dlss.so.310.9.16` (del SDK, `lib/Linux_x86_64/rel/`) y `app_data_dir` debe ser escribible.
