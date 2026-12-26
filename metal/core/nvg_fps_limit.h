/* SPDX-License-Identifier: GPL-3.0-only */
/* M32 (AUDITORIA-REFERENCIA): límite de cuadros por segundo por app, como el "Max Frame Rate" del driver de Windows.
 * presentDrawable espera en el hilo de la app lo justo para que dos presentaciones queden a un intervalo como mínimo:
 * el bucle de la app va más despacio y la GPU descansa entre cuadros. Nunca cambia lo que se dibuja.
 * Ajuste NVG_FPS_LIMIT (env.txt): un número para todas las apps ("60") o una lista "App=60,Otra=144,*=0" por nombre de
 * ejecutable (getprogname); "*" vale para las no nombradas, 0 = sin límite. Fuera de 10..1000 es un error de tecleo: se
 * ignora esa entrada. WindowServer y los procesos del sistema nunca se limitan. Funciones puras (test_fps_limit.c). */
#ifndef NVG_FPS_LIMIT_H
#define NVG_FPS_LIMIT_H
#include <stdint.h>
#include <string.h>

/* "N" entero: 0, o 10..1000; -1 para todo lo demás */
static inline int nvg_fps_number(const char *s, size_t n)
{
    if (!s || !n || n > 6) return -1;
    int v = 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] < '0' || s[i] > '9') return -1;
        v = v * 10 + (s[i] - '0');
    }
    return v == 0 ? 0 : (v >= 10 && v <= 1000 ? v : -1);
}

static inline int nvg_fps_exempt(const char *exe)
{
    static const char *const sys[] = { "WindowServer", "loginwindow", "Dock", "SystemUIServer", "ControlCenter", "launchd", NULL };
    if (!exe || !*exe) return 1;
    for (int i = 0; sys[i]; i++) if (!strcmp(exe, sys[i])) return 1;
    return 0;
}

/* el límite de exe según spec; 0 = sin límite */
static inline int nvg_fps_limit_of(const char *spec, const char *exe)
{
    if (!spec || !*spec || nvg_fps_exempt(exe)) return 0;
    if (!strchr(spec, '=')) { int v = nvg_fps_number(spec, strlen(spec)); return v > 0 ? v : 0; }
    const size_t el = strlen(exe);
    int any = 0;
    for (const char *p = spec; *p;) {
        const char *c = strchr(p, ',');
        const size_t len = c ? (size_t)(c - p) : strlen(p);
        const char *eq = memchr(p, '=', len);
        if (eq) {
            const size_t kl = (size_t)(eq - p);
            const int v = nvg_fps_number(eq + 1, len - kl - 1);
            if (v >= 0 && kl == el && !memcmp(p, exe, el)) return v;
            if (v >= 0 && kl == 1 && *p == '*') any = v;
        }
        if (!c) break;
        p = c + 1;
    }
    return any;
}

/* el ritmo: next es cuándo puede ir la siguiente presentación */
struct nvg_fps_pace { uint64_t step, next; };
static inline void nvg_fps_pace_init(struct nvg_fps_pace *p, int fps) { p->step = fps > 0 ? 1000000000ull / (uint64_t)fps : 0; p->next = 0; }
/* lo que hay que esperar (ns) antes de presentar en now; avanza un intervalo por cuadro (la media es el límite aunque un
 * cuadro tiemble) y, tras una parada de más de un intervalo (pantalla de carga), vuelve a empezar desde now */
static inline uint64_t nvg_fps_pace_wait(struct nvg_fps_pace *p, uint64_t now)
{
    if (!p->step) return 0;
    if (!p->next || now > p->next + p->step) { p->next = now + p->step; return 0; }
    const uint64_t at = p->next;
    p->next += p->step;
    return at > now ? at - now : 0;
}
#endif
