#!/usr/sbin/dtrace -qs
/*
 * SPDX-License-Identifier: GPL-3.0-only
 * NVGA A4: the same census as NVGAccelerator's "nvga-selectors" (kext/nvga_selstat.h), taken read-only on a boot where
 * another accelerator serves IOAcceleratorFamily2 (the normal boot, with the reference driver's accelerator kext): which user clients each
 * process opens, which selectors it calls and what they return. It only observes (fbt entry/return probes, no
 * destructive actions); it changes nothing in the system and stops with Ctrl-C or after the given seconds.
 *
 *   sudo dtrace -qs kernel/accel/tools/nvga_selectors.d 60 > selectors.txt
 *
 * Needs root and a SIP configuration that allows DTrace on the kernel (csrutil status: "DTrace Restrictions:
 * disabled"); with it enabled, dtrace refuses the fbt probes and nothing runs. Probe names are the family's symbols on
 * 25G342 (interop/iofam2-25G342.json), matched with a leading * because fbt names them with or without the Mach-O
 * underscore; first check that they resolve: sudo dtrace -l -n 'fbt::*IOAccel*externalMethod*:entry' | head
 *
 * Output: one line per (process, client, selector, return code) with the number of calls; client "open" is
 * IOGraphicsAccelerator2::newUserClient, with the client type in place of the selector (25G342 types: 0 surface,
 * 1/3/7 contexts, 2 2D, 4 display pipe, 5 device, 6 shared, 8 command queue, 9 GL drawable, 0x20 SurfaceMTL,
 * 0x21 memory info).
 */

#pragma D option defaultargs
#pragma D option aggsize=4m
#pragma D option dynvarsize=4m

dtrace:::BEGIN
{
    secs = $1 ? $1 : 60;
    printf("nvga_selectors.d: %d s; Ctrl-C to stop earlier\n", secs);
}

fbt::*ZN22IOGraphicsAccelerator213newUserClientEP4taskPvjPP12IOUserClient:entry
{
    self->open_type = arg3;
    self->in_open = 1;
}

fbt::*ZN22IOGraphicsAccelerator213newUserClientEP4taskPvjPP12IOUserClient:return
/self->in_open/
{
    @n[execname, "open type", self->open_type, (uint32_t) arg1] = count();
    self->in_open = 0;
}

/* externalMethod of each family user client; a driver subclass that overrides it reaches the family's through its
   base, so the family's probe sees the call either way */
fbt::*ZN14IOAccelDevice214externalMethodEjP25IOExternalMethodArgumentsP24IOExternalMethodDispatchP8OSObjectPv:entry
{ self->depth++; cls[tid, self->depth] = "Device2"; sel[tid, self->depth] = arg1; }

fbt::*ZN24IOAccelSharedUserClient214externalMethodEjP25IOExternalMethodArgumentsP24IOExternalMethodDispatchP8OSObjectPv:entry
{ self->depth++; cls[tid, self->depth] = "Shared2"; sel[tid, self->depth] = arg1; }

fbt::*ZN19IOAccelCommandQueue14externalMethodEjP25IOExternalMethodArgumentsP24IOExternalMethodDispatchP8OSObjectPv:entry
{ self->depth++; cls[tid, self->depth] = "CommandQueue"; sel[tid, self->depth] = arg1; }

fbt::*ZN14IOAccelSurface14externalMethodEjP25IOExternalMethodArgumentsP24IOExternalMethodDispatchP8OSObjectPv:entry
{ self->depth++; cls[tid, self->depth] = "Surface"; sel[tid, self->depth] = arg1; }

fbt::*ZN17IOAccelSurfaceMTL14externalMethodEjP25IOExternalMethodArgumentsP24IOExternalMethodDispatchP8OSObjectPv:entry
{ self->depth++; cls[tid, self->depth] = "SurfaceMTL"; sel[tid, self->depth] = arg1; }

fbt::*ZN15IOAccelContext214externalMethodEjP25IOExternalMethodArgumentsP24IOExternalMethodDispatchP8OSObjectPv:entry
{ self->depth++; cls[tid, self->depth] = "Context2"; sel[tid, self->depth] = arg1; }

fbt::*ZN29IOAccelDisplayPipeUserClient214externalMethodEjP25IOExternalMethodArgumentsP24IOExternalMethodDispatchP8OSObjectPv:entry
{ self->depth++; cls[tid, self->depth] = "DisplayPipe"; sel[tid, self->depth] = arg1; }

fbt::*ZN27IOAccelGLDrawableUserClient14externalMethodEjP25IOExternalMethodArgumentsP24IOExternalMethodDispatchP8OSObjectPv:entry
{ self->depth++; cls[tid, self->depth] = "GLDrawable"; sel[tid, self->depth] = arg1; }

fbt::*ZN27IOAccelMemoryInfoUserClient14externalMethodEjP25IOExternalMethodArgumentsP24IOExternalMethodDispatchP8OSObjectPv:entry
{ self->depth++; cls[tid, self->depth] = "MemoryInfo"; sel[tid, self->depth] = arg1; }

fbt::*IOAccel*14externalMethodEjP25IOExternalMethodArgumentsP24IOExternalMethodDispatchP8OSObjectPv:return
/self->depth > 0/
{
    @n[execname, cls[tid, self->depth], sel[tid, self->depth], (uint32_t) arg1] = count();
    sel[tid, self->depth] = 0;   /* cls stays: one string per (thread, depth), overwritten on the next call */
    self->depth--;
}

tick-1s
{
    ticks++;
}

tick-1s
/ticks >= secs/
{
    exit(0);
}

dtrace:::END
{
    printf("%-20s %-14s %10s %10s %10s\n", "process", "client", "selector", "result", "calls");
    printa("%-20s %-14s %10d 0x%08x %@10d\n", @n);
}
