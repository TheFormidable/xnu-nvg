/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * ukc (K-UVM tramo U1): our own Linux compatibility layer for NVIDIA's nvidia-uvm (MIT, unmodified) inside NVGRM.
 *
 * Written from scratch from the documented behaviour of the Linux kernel API (no GPL code, nothing from the reference driver's
 * lkc). Every <linux/...> and <asm/...> header nvidia-uvm and NVIDIA's common/inc include is a one-line wrapper of
 * this umbrella: Linux headers include each other freely and NVIDIA's code relies on that, so ukc offers all of them
 * at once and keeps the families in separate files.
 *
 * Where XNU lacks a Linux feature (HMM, NUMA, mmu_notifier, procfs, dma-buf, IOMMU SVA), conftest/ and
 * generated/autoconf.h answer as a Linux kernel built without it, so nvidia-uvm takes its own "not supported" path;
 * the few declarations left for those features exist so that NVIDIA's inline helpers parse, and any call that still
 * happens returns the error such a kernel returns. Nothing pretends a feature is there.
 *
 * Implementations live in kernel/uvm/ukc/src over nvxnu_kpi.h, the same KPI the RM's XNU layer uses (host stand-in in
 * kernel/xnu/host/nvxnu_kpi_host.c for the tests in kernel/uvm/ukc/host).
 */
#ifndef UKC_ALL_H
#define UKC_ALL_H

#include <ukc/types.h>
#include <ukc/math64.h>
#include <ukc/compiler.h>
#include <ukc/errno.h>
#include <ukc/list.h>
#include <ukc/atomic.h>
#include <ukc/bitops.h>
#include <ukc/string.h>
#include <ukc/printk.h>
#include <ukc/sched.h>
#include <ukc/sync.h>
#include <ukc/time.h>
#include <ukc/cpu.h>
#include <ukc/mm.h>
#include <ukc/slab.h>
#include <ukc/workqueue.h>
#include <ukc/tree.h>
#include <ukc/module.h>
#include <ukc/fs.h>
#include <ukc/uaccess.h>
#include <ukc/dma.h>
#include <ukc/pci.h>
#include <ukc/procfs.h>
#include <ukc/absent.h>

#endif
