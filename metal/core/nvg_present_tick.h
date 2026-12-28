/* SPDX-License-Identifier: GPL-3.0-only */
/* Lo que hace cada present de NVGMetal, Vulkan y GL en macOS: esperar lo que pida el límite de cuadros y publicar los
 * tiempos (nvg_frame_stats.h). Todo por notificaciones de Darwin con estado, sin ficheros ni memoria compartida:
 *   org.nvmetrics.nvg.fps.<pid>  estado del proceso; org.nvmetrics.nvg.fps.last  pid del último que publicó
 *   org.nvmetrics.nvg.limit      límite en vivo (0 = sin límite), lo pone el panel; NVG_FPS_LIMIT (env.txt) manda
 * WindowServer y los procesos del sistema ni se limitan ni publican. NVG_FRAME_STATS=0 apaga la publicación. */
#ifndef NVG_PRESENT_TICK_H
#define NVG_PRESENT_TICK_H
#include <notify.h>
#include <os/lock.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include "nvg_fps_limit.h"
#include "nvg_frame_stats.h"

/* se llama en el hilo de la app, antes de presentar; key distingue la superficie. Devuelve el límite puesto ahora. */
static inline int nvg_present_tick(const void *key)
{
    static os_unfair_lock lk = OS_UNFAIR_LOCK_INIT;
    static struct nvg_fps_pace pace;
    static struct nvg_frames frames;
    static int limit = 0, exempt = -1, stats = 1, limit_tok = -1, fps_tok = -1, last_tok = -1;
    static pid_t pid = 0;
    static uint64_t checked = 0;
    os_unfair_lock_lock(&lk);
    if (exempt < 0) {
        exempt = nvg_fps_exempt(getprogname());
        const char *e = getenv("NVG_FRAME_STATS");
        stats = !(e && e[0] == '0' && !e[1]);
    }
    if (exempt) { os_unfair_lock_unlock(&lk); return 0; }
    uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    if (!checked || now - checked >= NVG_SECOND) {
        checked = now;
        const char *spec = getenv("NVG_FPS_LIMIT");
        int want = 0;
        if (spec && *spec) want = nvg_fps_limit_of(spec, getprogname());
        else {
            uint64_t v = 0;
            if (limit_tok < 0 && notify_register_check("org.nvmetrics.nvg.limit", &limit_tok) != NOTIFY_STATUS_OK) limit_tok = -1;
            if (limit_tok >= 0 && notify_get_state(limit_tok, &v) == NOTIFY_STATUS_OK && v >= 10 && v <= 1000) want = (int)v;
        }
        if (want != limit) { limit = want; nvg_fps_pace_init(&pace, limit); }
    }
    const uint64_t wait = nvg_fps_pace_wait(&pace, now);
    const int set = limit;
    os_unfair_lock_unlock(&lk);
    if (wait) { struct timespec ts = { (time_t)(wait / NVG_SECOND), (long)(wait % NVG_SECOND) }; nanosleep(&ts, NULL); }
    if (!stats) return set;
    os_unfair_lock_lock(&lk);
    uint64_t state = 0;
    if (nvg_frames_add(&frames, key, clock_gettime_nsec_np(CLOCK_UPTIME_RAW), &state)) {
        if (pid != getpid()) {                       /* primera vez, o un hijo tras fork */
            pid = getpid();
            char name[64];
            snprintf(name, sizeof name, "org.nvmetrics.nvg.fps.%d", (int)pid);
            if (notify_register_check(name, &fps_tok) != NOTIFY_STATUS_OK) fps_tok = -1;
            if (notify_register_check("org.nvmetrics.nvg.fps.last", &last_tok) != NOTIFY_STATUS_OK) last_tok = -1;
        }
        if (fps_tok >= 0) notify_set_state(fps_tok, state);
        if (last_tok >= 0) notify_set_state(last_tok, (uint64_t)pid);
    }
    os_unfair_lock_unlock(&lk);
    return set;
}
#endif
