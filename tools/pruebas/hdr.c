/* HDR del monitor por software, con la misma llamada privada que usa Ajustes > Pantallas (SkyLight).
 * hdr ver: solo lee. hdr: lo enciende hasta que se pulse Enter (máximo 5 min) y deja como estaba. */
#include <CoreGraphics/CoreGraphics.h>
#include <dlfcn.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <unistd.h>

static bool (*supports)(CGDirectDisplayID), (*enabled)(CGDirectDisplayID);
static int (*set)(CGDirectDisplayID, bool);
static volatile sig_atomic_t stop;
static void onsig(int s) { (void)s; stop = 1; }

static void show(const char *tag, CGDirectDisplayID d)
{
    CGDisplayModeRef m = CGDisplayCopyDisplayMode(d);
    printf("%s: HDR %s, modo %zux%zu %.2f Hz\n", tag, enabled(d) ? "encendido" : "apagado",
           m ? CGDisplayModeGetPixelWidth(m) : 0, m ? CGDisplayModeGetPixelHeight(m) : 0, m ? CGDisplayModeGetRefreshRate(m) : 0);
    CGDisplayModeRelease(m);
    fflush(stdout);
}

int main(int argc, char **argv)
{
    void *h = dlopen("/System/Library/PrivateFrameworks/SkyLight.framework/SkyLight", RTLD_NOW);
    if (h) {
        supports = (bool (*)(CGDirectDisplayID))dlsym(h, "SLSDisplaySupportsHDRMode");
        enabled = (bool (*)(CGDirectDisplayID))dlsym(h, "SLSDisplayIsHDRModeEnabled");
        set = (int (*)(CGDirectDisplayID, bool))dlsym(h, "SLSDisplaySetHDRModeEnabled");
    }
    if (!supports || !enabled || !set) { puts("FALLO: este macOS no tiene esas funciones"); return 1; }
    CGDirectDisplayID d = CGMainDisplayID();
    if (!supports(d)) { puts("macOS dice que esta pantalla NO admite HDR ahora. No se cambió nada."); return 1; }
    show("Ahora", d);
    if (argc > 1 && !strcmp(argv[1], "ver")) return 0;
    if (enabled(d)) { puts("Ya estaba encendido; no toco nada."); return 0; }
    signal(SIGINT, onsig); signal(SIGTERM, onsig); signal(SIGHUP, onsig);
    int e = set(d, true);
    printf("encender: código %d\n", e);
    sleep(3); show("Con HDR", d);
    puts("Encendido. Mira el monitor y pulsa Enter para apagarlo (se apaga solo a los 5 minutos).");
    fflush(stdout);
    for (int i = 0; i < 300 && !stop; i++) {
        fd_set r; FD_ZERO(&r); FD_SET(0, &r);
        struct timeval t = { 1, 0 };
        if (select(1, &r, NULL, NULL, &t) != 0) break;   /* Enter, fin de la entrada o señal */
    }
    e = set(d, false);
    printf("apagar: código %d\n", e);
    sleep(3); show("Restaurado", d);
    return 0;
}
