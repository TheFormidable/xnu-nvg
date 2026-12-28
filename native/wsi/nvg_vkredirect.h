/* SPDX-License-Identifier: GPL-3.0-only
 * libnvg_vkredirect: the decision, apart from dyld so the host test can check it (test_vkredirect.c). */
#ifndef NVG_VKREDIRECT_H
#define NVG_VKREDIRECT_H

struct nvg_vkredirect_env { int off, excluded, have_loader, have_manifest, have_facade; };
enum { NVG_VKREDIRECT_PASS, NVG_VKREDIRECT_LOADER, NVG_VKREDIRECT_OFF, NVG_VKREDIRECT_EXCLUDED, NVG_VKREDIRECT_MISSING };

int nvg_vkredirect_is_moltenvk(const char *path);
int nvg_vkredirect_excluded(const char *list, const char *name);
int nvg_vkredirect_decide(const struct nvg_vkredirect_env *e, const char *path);
#endif
