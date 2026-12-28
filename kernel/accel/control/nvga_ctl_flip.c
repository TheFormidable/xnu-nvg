/* SPDX-License-Identifier: GPL-3.0-only
 *
 * nvga_ctl flip [frames] [BGRA|RGhA|rgb10a2:XXXX] (A5, 2508c38b:docs/historico/diseno/NVGA-A5-pantalla.md §9; formats P8): IOSurfaces on screen through NVGAccelerator's display side
 * and NVGFramebuffer's flips, without WindowServer's transactions and without Metal. Included by nvga_ctl.c (one
 * translation unit, as control/build_kext.sh builds it); uses its helpers and those of nvga_ctl_cpulock.c. Root (it
 * takes the screen from WindowServer for a few seconds); needs NVGFramebuffer driving the display and NVGAccelerator
 * (nvga=1 nvgaccel=1 nvgfb=1). Every check is the kernel's, the RM's or NVGFramebuffer's own answer, read back from
 * NVGA_SEL_PRESENT_STATS and the ioreg property "nvga-present".
 *
 *   1. NVGA's display side armed ({"nvga-present": true}; disarmed again at the end if this run armed it): NVGFramebuffer's
 *      device bound, the driven head and its mode known, scan-out allocations prepared for it.
 *   2. Two IOSurfaces of exactly the mode (BGRA, pitch a multiple of the head's alignment), dark grey with a white
 *      square on the left (A) or on the right (B); granted to this process: both must get scan-out memory.
 *   3. `frames` frames alternating A and B (FIFO, vsync): every one must latch (completed), none refused or abandoned.
 *      On screen: the two squares, each at half brightness.
 *   4. 30 frames with a write hold each, on this process's semaphore surface set from the CPU 2 ms after the submit
 *      (the writer is this process; nothing stands in for the GPU in the kernel): every frame must latch after its
 *      value, and the imports of the semaphore into NVKMS are reported (flip-waits counts the frames the display
 *      waited for in hardware: from the second frame on, since the RM gives the same
 *      reference for the same semaphore; reported, not required, until the import from a kernel thread is seen working).
 *   5. Back to the framebuffer's own buffer (surface 0): WindowServer's picture returns.
 *   Formats (P8): BGRA by default; RGhA (Metal RGBA16Float, 8 bytes a pixel); rgb10a2:XXXX names XXXX as the FourCC of
 *   RGB10A2 surfaces ({"nvga-present": {"rgb10a2-fourcc": "XXXX"}}, kept after the run) and paints with it, red in the
 *   low bits. A format the head does not offer stops at step 2 (scanout-fourccs in "nvga-present").
 *   6. NVGA's connection closed and the IOSurfaces released: their scan-out memory is forgotten by NVGFramebuffer and
 *      freed (nvgfb-forgets, forget-retried).
 */
static CFDictionaryRef present_dict(io_service_t *svc)
{
    io_service_t s = IOServiceGetMatchingService(MACH_PORT_NULL, IOServiceMatching("NVGAccelerator"));
    if (svc)
        *svc = s;
    if (!s)
        return NULL;
    CFTypeRef d = IORegistryEntryCreateCFProperty(s, CFSTR("nvga-present"), kCFAllocatorDefault, 0);
    if (!svc)
        IOObjectRelease(s);
    if (d && CFGetTypeID(d) != CFDictionaryGetTypeID()) {
        CFRelease(d);
        d = NULL;
    }
    return (CFDictionaryRef) d;
}

/* One number of "nvga-present" (published at most twice a second), 0 when absent. */
static uint64_t pv(const char *key)
{
    uint64_t v = 0;
    CFDictionaryRef d = present_dict(NULL);
    if (!d)
        return 0;
    CFStringRef k = CFStringCreateWithCString(kCFAllocatorDefault, key, kCFStringEncodingUTF8);
    CFNumberRef n = k ? CFDictionaryGetValue(d, k) : NULL;
    if (n && CFGetTypeID(n) == CFNumberGetTypeID())
        CFNumberGetValue(n, kCFNumberSInt64Type, &v);
    if (k)
        CFRelease(k);
    CFRelease(d);
    return v;
}

static void pv_settle(void) { usleep(700 * 1000); }   /* "nvga-present" is refreshed every 500 ms at most */

static kern_return_t present_arm(int on)
{
    io_service_t s = IOServiceGetMatchingService(MACH_PORT_NULL, IOServiceMatching("NVGAccelerator"));
    if (!s)
        return KERN_FAILURE;
    CFStringRef key = CFStringCreateWithCString(kCFAllocatorDefault, "nvga-present", kCFStringEncodingUTF8);
    kern_return_t kr = IORegistryEntrySetCFProperty(s, key, on ? kCFBooleanTrue : kCFBooleanFalse);
    CFRelease(key);
    IOObjectRelease(s);
    return kr;
}

static int present_armed(void)
{
    io_service_t s = IOServiceGetMatchingService(MACH_PORT_NULL, IOServiceMatching("NVGAccelerator"));
    if (!s)
        return 0;
    CFTypeRef b = IORegistryEntryCreateCFProperty(s, CFSTR("nvga-present-armed"), kCFAllocatorDefault, 0);
    int on = b && CFGetTypeID(b) == CFBooleanGetTypeID() && CFBooleanGetValue((CFBooleanRef) b);
    if (b)
        CFRelease(b);
    IOObjectRelease(s);
    return on;
}

/* P8: the format under test */
enum flip_kind { FK_BGRA, FK_RGHA, FK_R10 };
static enum flip_kind fk = FK_BGRA;
static uint32_t fk_fourcc = 0x42475241u;   /* 'BGRA' */
static uint32_t fk_bpe(void) { return fk == FK_RGHA ? 8 : 4; }

static uint32_t fourcc_of(const char *c)
{
    return strlen(c) == 4 ? (uint32_t) (uint8_t) c[0] << 24 | (uint32_t) (uint8_t) c[1] << 16 | (uint32_t) (uint8_t) c[2] << 8 | (uint8_t) c[3] : 0;
}

/* {"nvga-present": {"rgb10a2-fourcc": "XXXX"}} */
static kern_return_t present_rgb10a2(const char *fourcc)
{
    io_service_t s = IOServiceGetMatchingService(MACH_PORT_NULL, IOServiceMatching("NVGAccelerator"));
    if (!s)
        return KERN_FAILURE;
    CFStringRef v = CFStringCreateWithCString(kCFAllocatorDefault, fourcc, kCFStringEncodingASCII);
    const void *k1 = CFSTR("rgb10a2-fourcc"), *v1 = v;
    CFDictionaryRef d = CFDictionaryCreate(kCFAllocatorDefault, &k1, &v1, 1, &kCFTypeDictionaryKeyCallBacks,
                                           &kCFTypeDictionaryValueCallBacks);
    kern_return_t kr = IORegistryEntrySetCFProperty(s, CFSTR("nvga-present"), d);
    CFRelease(d);
    CFRelease(v);
    IOObjectRelease(s);
    return kr;
}

static IOSurfaceRef flip_surface(uint32_t w, uint32_t h, uint32_t bpr)
{
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks,
                                                         &kCFTypeDictionaryValueCallBacks);
    int32_t v[5] = { (int32_t) w, (int32_t) h, (int32_t) fk_bpe(), (int32_t) bpr, (int32_t) fk_fourcc };
    CFStringRef k[5] = { kIOSurfaceWidth, kIOSurfaceHeight, kIOSurfaceBytesPerElement, kIOSurfaceBytesPerRow,
                         kIOSurfacePixelFormat };
    for (int i = 0; i < 5; i++) {
        CFNumberRef n = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &v[i]);
        CFDictionarySetValue(d, k[i], n);
        CFRelease(n);
    }
    IOSurfaceRef s = IOSurfaceCreate(d);
    CFRelease(d);
    return s;
}

/* dark grey, with a white 240x240 square at x0. BGRA little-endian words 0xAARRGGBB; RGhA half floats R G B A
 * (0x3c00 = 1.0, 0x2c00 = 0.0625); RGB10A2 words A2 B10 G10 R10 from the top (0x3ff = 1.0, 0x0c0 ~ 0.19). */
static void paint(IOSurfaceRef s, uint32_t w, uint32_t h, uint32_t x0)
{
    IOSurfaceLock(s, 0, NULL);
    uint8_t *base = IOSurfaceGetBaseAddress(s);
    const size_t bpr = IOSurfaceGetBytesPerRow(s);
    for (uint32_t y = 0; y < h; y++) {
        uint8_t *row = base + (size_t) y * bpr;
        for (uint32_t x = 0; x < w; x++) {
            const int white = y >= h / 2 - 120 && y < h / 2 + 120 && x >= x0 && x < x0 + 240;
            if (fk == FK_RGHA) {
                const uint16_t c = white ? 0x3c00 : 0x2c00;
                uint16_t *px = (uint16_t *) (row + (size_t) x * 8);
                px[0] = px[1] = px[2] = c, px[3] = 0x3c00;
            } else if (fk == FK_R10) {
                const uint32_t c = white ? 0x3ffu : 0x0c0u;
                ((uint32_t *) row)[x] = 3u << 30 | c << 20 | c << 10 | c;
            } else {
                ((uint32_t *) row)[x] = white ? 0xffffffffu : 0xff303030u;
            }
        }
    }
    IOSurfaceUnlock(s, 0, NULL);
}

/* PRESENT_SUBMIT, retried while the queue is full or a flip is in flight (1 s at most); the last status */
static uint32_t flip_submit(io_connect_t nv, uint32_t head, uint32_t surface, uint32_t vsync)
{
    struct nvga_present_submit r;
    for (int tries = 0; tries < 1000; tries++) {
        memset(&r, 0, sizeof r);
        r.head = head, r.surface = surface, r.plane = 0, r.vsync = vsync;
        uint32_t kr = surf_call(nv, NVGA_SEL_PRESENT_SUBMIT, &r, sizeof r);
        if (kr)
            return kr;
        if (r.status != NVGA_ST_LIMIT && r.status != NVGA_ST_BUSY)
            return r.status;
        usleep(1000);
    }
    return r.status;
}

static int present_stats(io_connect_t nv, uint32_t head, struct nvga_present_stats *st)
{
    memset(st, 0, sizeof *st);
    st->head = head;
    return !surf_call(nv, NVGA_SEL_PRESENT_STATS, st, sizeof *st) && st->status == NVGA_ST_OK;
}

/* One string of "nvga-present" into out ("" when absent). */
static void pv_str(const char *key, char *out, size_t n)
{
    out[0] = 0;
    CFDictionaryRef d = present_dict(NULL);
    if (!d)
        return;
    CFStringRef k = CFStringCreateWithCString(kCFAllocatorDefault, key, kCFStringEncodingUTF8);
    CFStringRef v = k ? CFDictionaryGetValue(d, k) : NULL;
    if (v && CFGetTypeID(v) == CFStringGetTypeID())
        CFStringGetCString(v, out, (CFIndex) n, kCFStringEncodingUTF8);
    if (k)
        CFRelease(k);
    CFRelease(d);
}

/* nvga_ctl present on|off (P8): NVGA's display side armed or disarmed and left so (WindowServer reads the pipes'
 * capabilities when it starts: log out and in after `on`). Root. */
static int present_cmd(int argc, char **argv)
{
    if (argc < 1 || (strcmp(argv[0], "on") && strcmp(argv[0], "off"))) {
        fprintf(stderr, "usage: nvga_ctl present on|off\n");
        return 2;
    }
    if (geteuid() != 0) {
        printf("FAIL  nvga_ctl present necesita root (sudo)\n");
        return 1;
    }
    const int on = !strcmp(argv[0], "on");
    kern_return_t kr = present_arm(on);
    pv_settle();
    char by[64];
    pv_str("armed-by", by, sizeof by);
    const int armed = present_armed();
    step(on ? "pantalla de NVGA armada (se queda así)" : "pantalla de NVGA desarmada", kr == KERN_SUCCESS && armed == on,
         "kr 0x%x, armed %llu, armed-by %s, armados %llu, desarmados %llu", kr, (unsigned long long) pv("armed"), by,
         (unsigned long long) pv("arms"), (unsigned long long) pv("disarms"));
    if (on && kr == KERN_SUCCESS)
        printf("INFO  WindowServer lee IOAccelDisplayPipeCapabilities al arrancar: cierra sesión y vuelve a entrar\n");
    return kr == KERN_SUCCESS && armed == on ? 0 : 1;
}

static int flip(int argc, char **argv)
{
    const uint32_t frames = argc > 0 ? (uint32_t) strtoul(argv[0], NULL, 0) : 240;
    if (argc > 1) {
        if (!strcmp(argv[1], "BGRA")) {
            fk = FK_BGRA;
        } else if (!strcmp(argv[1], "RGhA")) {
            fk = FK_RGHA, fk_fourcc = fourcc_of("RGhA");
        } else if (!strncmp(argv[1], "rgb10a2:", 8) && fourcc_of(argv[1] + 8)) {
            fk = FK_R10, fk_fourcc = fourcc_of(argv[1] + 8);
        } else {
            printf("FAIL  formato: BGRA, RGhA o rgb10a2:XXXX (la FourCC de 4 caracteres de las IOSurfaces RGB10A2)\n");
            return 1;
        }
    }
    if (geteuid() != 0) {
        printf("FAIL  nvga_ctl flip necesita root (sudo): quita la pantalla a WindowServer unos segundos\n");
        return 1;
    }
    /* 1 */
    const int was_armed = present_armed();
    kern_return_t kr = was_armed ? KERN_SUCCESS : present_arm(1);
    step("pantalla de NVGA armada", kr == KERN_SUCCESS, "kr 0x%x%s", kr, was_armed ? " (ya lo estaba)" : "");
    if (kr != KERN_SUCCESS)
        return 1;
    uint64_t t0 = ctl_now_ns();
    while (ctl_now_ns() - t0 < 5000000000ull && !(pv("device") && pv("head-ok") && pv("pool-made")))
        usleep(100 * 1000);
    const uint32_t head = (uint32_t) pv("head"), w = (uint32_t) pv("width"), h = (uint32_t) pv("height");
    const uint32_t align = (uint32_t) pv("pitch-align");
    step("dispositivo de NVGFramebuffer, cabeza y reserva de memoria de pantalla", pv("device") && pv("head-ok") && pv("pool-made"),
         "tabla %llu, dispositivo %llu (bind %llu), cabeza %u %ux%u, alineación %u, reservas %llu", (unsigned long long) pv("table"),
         (unsigned long long) pv("device"), (unsigned long long) pv("bind-status"), head, w, h, align,
         (unsigned long long) pv("pool-made"));
    if (!pv("device") || !pv("head-ok") || !w || !h || !align)
        goto disarm;

    /* 2 */
    struct rm_proc r;
    if (!rm_proc_open(&r)) {
        rm_proc_close(&r);
        goto disarm;
    }
    if (fk == FK_R10) {
        kern_return_t k10 = present_rgb10a2(argv[1] + 8);
        pv_settle();
        step("FourCC de RGB10A2 en NVGA", k10 == KERN_SUCCESS && pv("rgb10a2-fourcc") == fk_fourcc, "kr 0x%x, %s", k10, argv[1] + 8);
        if (k10 != KERN_SUCCESS)
            goto disarm;
    }
    if (fk != FK_BGRA)
        printf("INFO  formato %c%c%c%c, %u bytes por píxel, formatos NVKMS de la cabeza 0x%llx\n", (char) (fk_fourcc >> 24),
               (char) (fk_fourcc >> 16), (char) (fk_fourcc >> 8), (char) fk_fourcc, fk_bpe(), (unsigned long long) pv("formats"));
    const uint32_t bpr = (w * fk_bpe() + align - 1) / align * align;
    IOSurfaceRef sa = flip_surface(w, h, bpr), sb = flip_surface(w, h, bpr);
    step("dos IOSurfaces del tamaño del modo", sa && sb && IOSurfaceGetBytesPerRow(sa) == bpr && IOSurfaceGetBytesPerRow(sb) == bpr,
         "%ux%u, %u bytes por fila", w, h, bpr);
    io_connect_t nv = (sa && sb) ? open_service("NVGAccelerator", NVGA_UC_CONTROL) : 0;
    step("cliente NVGA en NVGAccelerator", nv != 0, "%s", "");
    if (!nv)
        goto out;
    paint(sa, w, h, w / 8);
    paint(sb, w, h, w - w / 8 - 240);
    const uint32_t ida = IOSurfaceGetID(sa), idb = IOSurfaceGetID(sb);
    pv_settle();
    const uint64_t scan0 = pv("scan-allocs");
    IOSurfaceRef ss[2] = { sa, sb };
    for (int i = 0; i < 2; i++) {
        struct nvga_surf_share g;
        memset(&g, 0, sizeof g);
        g.version = NVGA_SURF_SHARE_VERSION, g.surface = IOSurfaceGetID(ss[i]), g.client = r.client;
        g.size = IOSurfaceGetAllocSize(ss[i]);
        uint32_t k = surf_call(nv, NVGA_SEL_SURF_GRANT, &g, sizeof g);
        step(i ? "SURF_GRANT de B" : "SURF_GRANT de A", !k && g.status == NVGA_ST_OK, "kr 0x%x, status 0x%x, bloque %u", k,
             g.status, g.block);
    }
    pv_settle();
    step("las dos tienen memoria de pantalla (KAPI SCANOUT, duplicada en NVGA)", pv("scan-allocs") == scan0 + 2,
         "scan-allocs %llu -> %llu, plain %llu, fallos %llu, reservas que faltaron %llu", (unsigned long long) scan0,
         (unsigned long long) pv("scan-allocs"), (unsigned long long) pv("plain-allocs"),
         (unsigned long long) pv("scan-alloc-failed"), (unsigned long long) pv("pool-misses"));

    /* 3 */
    struct nvga_present_stats s0, s1;
    present_stats(nv, head, &s0);
    const uint64_t refused0 = pv("nvgfb-flip-refused"), notscan0 = pv("flip-not-scanout"), aband0 = pv("done-abandoned");
    printf("      %u fotogramas alternando A y B: en pantalla, los dos cuadrados blancos a media luz\n", frames);
    uint32_t bad = 0, last = 0;
    t0 = ctl_now_ns();
    for (uint32_t i = 0; i < frames; i++) {
        uint32_t st = flip_submit(nv, head, (i & 1) ? idb : ida, 1);
        if (st)
            bad++, last = st;
    }
    for (int i = 0; i < 100 && present_stats(nv, head, &s1) && s1.completed < s0.completed + frames - bad; i++)
        usleep(10 * 1000);
    const uint64_t ns = ctl_now_ns() - t0;
    pv_settle();
    step("PRESENT_SUBMIT aceptados", bad == 0, "%u rechazados, último 0x%x", bad, last);
    step("todos los fotogramas en pantalla (vblank)", s1.completed - s0.completed == frames,
         "completados %llu, flips %llu, reemplazados %llu, en %.2f s (%.1f por segundo)",
         (unsigned long long) (s1.completed - s0.completed), (unsigned long long) (s1.flipped - s0.flipped),
         (unsigned long long) (s1.replaced - s0.replaced), (double) ns / 1e9,
         ns ? (double) (s1.completed - s0.completed) * 1e9 / (double) ns : 0.0);
    step("ningún flip rechazado, abandonado o sin memoria de pantalla",
         pv("nvgfb-flip-refused") == refused0 && pv("flip-not-scanout") == notscan0 && pv("done-abandoned") == aband0,
         "rechazados +%llu (último %llu), sin scanout +%llu, abandonados +%llu",
         (unsigned long long) (pv("nvgfb-flip-refused") - refused0), (unsigned long long) pv("nvgfb-last-flip-status"),
         (unsigned long long) (pv("flip-not-scanout") - notscan0), (unsigned long long) (pv("done-abandoned") - aband0));

    /* 4 */
    uint32_t sst = cpulock_sem(&r);
    step("superficie de semáforo del proceso", sst == NV_OK, "status 0x%x", sst);
    if (sst == NV_OK) {
        const uint64_t waits0 = pv("flip-waits"), imp0 = pv("kapi-imports"), impf0 = pv("kapi-import-failed");
        present_stats(nv, head, &s0);
        uint32_t hold_bad = 0, sub_bad = 0;
        for (uint32_t k = 1; k <= 30; k++) {
            const uint32_t id = (k & 1) ? idb : ida;
            struct nvga_hold_req hq;
            memset(&hq, 0, sizeof hq);
            hq.op = NVGA_HOLD_OPEN, hq.surface = id;
            uint32_t e = hold_call(nv, &hq);
            struct nvga_hold_req aq;
            memset(&aq, 0, sizeof aq);
            aq.op = NVGA_HOLD_ARM, aq.surface = id, aq.hold = hq.hold, aq.sem_client = r.client, aq.sem_object = H_SEMSURF;
            aq.sem_index = 0, aq.value = k;
            e |= e ? 0 : hold_call(nv, &aq);
            if (e)
                hold_bad++;
            if (flip_submit(nv, head, id, 1))
                sub_bad++;
            usleep(2000);
            sem_set(&r, 0, k);   /* the writer is done: the display (or NVGA, without the import) lets the frame go */
        }
        for (int i = 0; i < 100 && present_stats(nv, head, &s1) && s1.completed < s0.completed + 30; i++)
            usleep(10 * 1000);
        pv_settle();
        step("30 fotogramas con hold, liberados por el semáforo", !hold_bad && !sub_bad && s1.completed - s0.completed == 30,
             "holds fallidos %u, submits fallidos %u, completados %llu", hold_bad, sub_bad,
             (unsigned long long) (s1.completed - s0.completed));
        printf("      INFO  espera en hardware: flip-waits +%llu, importaciones en NVKMS +%llu (fallidas +%llu)\n",
               (unsigned long long) (pv("flip-waits") - waits0), (unsigned long long) (pv("kapi-imports") - imp0),
               (unsigned long long) (pv("kapi-import-failed") - impf0));
        rm_free(r.ctl, r.client, H_SUBDEV, H_SEMSURF);
        rm_free(r.ctl, r.client, r.dev, H_SEMMEM);
        rm_free(r.ctl, r.client, r.dev, H_SUBDEV);
    }

    /* 5 */
    const uint64_t homes0 = pv("nvgfb-homes");
    uint32_t hs = flip_submit(nv, head, 0, 1);
    usleep(300 * 1000);
    pv_settle();
    step("vuelta al buffer propio del framebuffer (WindowServer vuelve)", hs == 0 && pv("nvgfb-homes") == homes0 + 1,
         "status 0x%x, homes %llu -> %llu", hs, (unsigned long long) homes0, (unsigned long long) pv("nvgfb-homes"));

    /* 6 */
    const uint64_t forgets0 = pv("nvgfb-forgets");
    IOServiceClose(nv);
    nv = 0;
out:
    if (sa)
        CFRelease(sa);
    if (sb)
        CFRelease(sb);
    if (nv)
        IOServiceClose(nv);
    rm_proc_close(&r);
    if (!failed) {
        usleep(1200 * 1000);
        step("memoria de pantalla olvidada por NVGFramebuffer y liberada", pv("nvgfb-forgets") >= forgets0 + 2,
             "forgets %llu -> %llu (ocupada %llu), reintentos %llu", (unsigned long long) forgets0,
             (unsigned long long) pv("nvgfb-forgets"), (unsigned long long) pv("nvgfb-forget-busy"),
             (unsigned long long) pv("forget-retried"));
    }
disarm:
    if (!was_armed) {
        kr = present_arm(0);
        step("pantalla de NVGA desarmada otra vez", kr == KERN_SUCCESS, "kr 0x%x", kr);
    }
    printf("%s: %d pasos fallidos\n", failed ? "FAIL" : "PASS", failed);
    return failed ? 1 : 0;
}
