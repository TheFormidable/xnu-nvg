// SPDX-License-Identifier: GPL-3.0-only
// ukc: module parameters from boot-args (ukc/module.h, K-UVM §10).
//
// Linux sets nvidia-uvm's parameters from "nvidia_uvm.<name>=<value>" on its command line, or modprobe's arguments,
// before uvm_init runs. Here the same words in boot-args do it: module_init calls ukc_params_load, the table
// build_uvm_ukc.sh generates from the module_param records in the compiled objects, and that applies it here.
// The values are parsed by Linux's rules (kernel/params.c, behaviour observed): int, uint and ulong with kstrto* in
// base 0 (decimal, 0x hex, 0 octal), bool with kstrtobool (1/y/Y/on and 0/n/N/off), charp as the text itself. A
// value that does not parse leaves the default and says so, as Linux's "invalid for parameter" does.
#include "ukc_internal.h"

#define PARAM_PREFIX  "nvidia_uvm."   /* KBUILD_MODNAME of nvidia-uvm, as on the Linux command line */
#define PARAM_NAME    96
#define PARAM_VALUE   128
#define CHARP_SLOTS   8               /* nvidia-uvm 620.70.06 has 5 charp parameters */

static char charp_store[CHARP_SLOTS][PARAM_VALUE];
static unsigned int charp_used;

static int parse_bool(const char *s, bool *res)
{
    if (s[0] == '\0')
        return -EINVAL;
    switch (s[0]) {
    case '1': case 'y': case 'Y': *res = true;  return 0;
    case '0': case 'n': case 'N': *res = false; return 0;
    case 'o': case 'O':
        if (s[1] == 'n' || s[1] == 'N') { *res = true;  return 0; }
        if (s[1] == 'f' || s[1] == 'F') { *res = false; return 0; }
        return -EINVAL;
    default:
        return -EINVAL;
    }
}

static int set_param(const struct ukc_param *p, const char *val)
{
    switch (p->type) {
    case UKC_PARAM_int:   return kstrtoint(val, 0, (int *)p->var);
    case UKC_PARAM_uint:  return kstrtouint(val, 0, (unsigned int *)p->var);
    case UKC_PARAM_ulong: return kstrtoul(val, 0, (unsigned long *)p->var);
    case UKC_PARAM_bool:  return parse_bool(val, (bool *)p->var);
    case UKC_PARAM_charp:
        if (charp_used == CHARP_SLOTS)
            return -ENOSPC;
        strscpy(charp_store[charp_used], val, PARAM_VALUE);
        *(char **)p->var = charp_store[charp_used++];
        return 0;
    }
    return -EINVAL;
}

int ukc_params_apply(const struct ukc_param *const *table)
{
    char name[PARAM_NAME], val[PARAM_VALUE];
    int set = 0, rc;

    for (; table != NULL && *table != NULL; table++) {
        const struct ukc_param *p = *table;

        if (scnprintf(name, sizeof(name), PARAM_PREFIX "%s", p->name) >= (int)sizeof(name) - 1)
            continue;
        if (!ukc_kpi_boot_arg(name, val, sizeof(val)))
            continue;
        rc = set_param(p, val);
        if (rc != 0) {
            printk(KERN_ERR "nvidia_uvm: `%s' invalid for parameter `%s' (%d)\n", val, p->name, rc);
            continue;
        }
        printk(KERN_INFO "nvidia_uvm: parameter %s=%s from boot-args\n", p->name, val);
        set++;
    }
    return set;
}
