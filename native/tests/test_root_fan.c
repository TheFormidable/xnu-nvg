/* Who may use the driver as root: the fan helper's rule (native/nvg_root.h), against a made-up file system. */
#include <stdio.h>
#include <string.h>
#include "../nvg_root.h"

static const char *bad_path;   /* the one entry that differs from a clean install */
static unsigned bad_uid, bad_mode;

static int fake_lstat(const char *p, struct stat *st)
{
    static const char *dirs[] = { "/", "/Library", "/Library/PrivilegedHelperTools", NVG_ROOT_FAN_DIR,
                                  NVG_ROOT_FAN_DIR "/build", NVG_ROOT_FAN_DIR "/vendor-local" };
    memset(st, 0, sizeof *st);
    int found = !strcmp(p, NVG_ROOT_FAN_EXE);
    st->st_mode = 0100000 | 0755;
    for (unsigned i = 0; i < sizeof dirs / sizeof *dirs; i++)
        if (!strcmp(p, dirs[i])) { found = 1; st->st_mode = 040000 | 0755; }
    if (!found) return -1;
    if (bad_path && !strcmp(p, bad_path)) { st->st_uid = bad_uid; st->st_mode = bad_mode; }
    return 0;
}

static int fails, n;
static void check(const char *what, int got, int want)
{
    n++;
    if (got != want) { fails++; printf("FALLA: %s\n", what); }
}
static int ask(const char *path, unsigned flags) { return nvg_root_fan_helper(path, flags, fake_lstat); }

int main(void)
{
    check("el ayudante instalado y firmado entra", ask(NVG_ROOT_FAN_EXE, 1), 1);
    check("sin firma valida no", ask(NVG_ROOT_FAN_EXE, 0), 0);
    check("la marca de plataforma sola no es firma valida", ask(NVG_ROOT_FAN_EXE, 0x04000000u), 0);
    check("otro nombre no", ask(NVG_ROOT_FAN_DIR "/otro", 1), 0);
    check("sufijo no", ask(NVG_ROOT_FAN_EXE "-x", 1), 0);
    check("copia en otra carpeta no", ask("/tmp/nvmetrics-fan-guard", 1), 0);
    check("ruta con .. no", ask(NVG_ROOT_FAN_DIR "/../org.nvmetrics.nvg/nvmetrics-fan-guard", 1), 0);
    const char *all[] = { "/", "/Library", "/Library/PrivilegedHelperTools", NVG_ROOT_FAN_DIR, NVG_ROOT_FAN_EXE,
                          NVG_ROOT_FAN_DIR "/build", NVG_ROOT_FAN_DIR "/vendor-local" };
    for (unsigned i = 0; i < sizeof all / sizeof *all; i++) {
        unsigned type = i == 4 ? 0100000u : 040000u;
        bad_path = all[i];
        bad_uid = 501; bad_mode = type | 0755; check(all[i], ask(NVG_ROOT_FAN_EXE, 1), 0);
        bad_uid = 0; bad_mode = type | 0775; check("escribible por el grupo", ask(NVG_ROOT_FAN_EXE, 1), 0);
        bad_uid = 0; bad_mode = type | 0757; check("escribible por todos", ask(NVG_ROOT_FAN_EXE, 1), 0);
        bad_uid = 0; bad_mode = 0120000 | 0755; check("enlace simbolico", ask(NVG_ROOT_FAN_EXE, 1), 0);
    }
    bad_path = "/Library/PrivilegedHelperTools"; bad_uid = 0; bad_mode = 040000 | 01755;
    check("la carpeta con sticky de macOS vale", ask(NVG_ROOT_FAN_EXE, 1), 1);
    printf("root fan: %d/%d\n", n - fails, n);
    return fails != 0;
}
