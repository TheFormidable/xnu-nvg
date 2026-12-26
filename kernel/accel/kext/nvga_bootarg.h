// SPDX-License-Identifier: GPL-3.0-only
// Boot-args of NVGAccelerator. K1 mode (XnuNvgRM started, boot-arg xnvg >= 1) is the one switch that turns the stack on;
// what a K1 has validated is then the default, and its boot-arg stays only as an emergency switch (name=0 turns it off).
// Before 11-dic 2026 each of these needed its own arg: nvga=1 nvgaccel=1 nvgadesk=1 nvgahold=1.
// Needs <mach/boolean.h> (IOKit/IOLib.h brings it).
#ifndef NVGA_BOOTARG_H
#define NVGA_BOOTARG_H

extern "C" boolean_t PE_parse_boot_argn(const char *arg_string, void *arg_ptr, int max_arg);

static inline bool nvga_k1_mode(void)
{
    int level = 0;
    return PE_parse_boot_argn("xnvg", &level, sizeof level) && level >= 1;
}

// A gate: on in K1 mode; "name=1" still turns it on by itself, any other value turns it off (nvga=0: emergency off).
static inline bool nvga_gate_on(const char *name)
{
    int v = 0;
    if (PE_parse_boot_argn(name, &v, sizeof v)) return v == 1;
    return nvga_k1_mode();
}

// A validated behaviour: on unless "name=0".
static inline bool nvga_default_on(const char *name)
{
    int v = 1;
    if (PE_parse_boot_argn(name, &v, sizeof v)) return v != 0;
    return true;
}

#endif
