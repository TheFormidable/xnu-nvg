/* SPDX-License-Identifier: GPL-3.0-only */
/* M33 Game Mode: a game's VkDevice asks the driver for a high-priority queue (VK_KHR_global_priority). The driver and
 * its RM decide what that means on the GPU (channel group interleave level); nothing is scheduled here. Opt-in, like
 * the reference: NVG_GAME_GPU_PRIORITY=1 raises a process whose Info.plist says it is a game (LSSupportsGameMode, or an
 * app category in the games family); =all raises any process but WindowServer; unset or anything else leaves the
 * default (medium). When the driver says the priority is not permitted, the device is made without it. */
#ifndef NVG_GAME_PRIORITY_H
#define NVG_GAME_PRIORITY_H
#include <stdint.h>
#include <string.h>

#define NVG_PRIO_HIGH 512u   /* VK_QUEUE_GLOBAL_PRIORITY_HIGH_KHR */

/* Info.plist: LSSupportsGameMode true, or LSApplicationCategoryType public.app-category.games / *-games */
static inline int nvg_game_is_game(int supports_game_mode, const char *category)
{
    if (supports_game_mode) return 1;
    if (!category) return 0;
    static const char pre[] = "public.app-category.";
    if (strncmp(category, pre, sizeof pre - 1)) return 0;
    const char *c = category + sizeof pre - 1;
    size_t n = strlen(c);
    return !strcmp(c, "games") || (n > 6 && !strcmp(c + n - 6, "-games"));
}

/* the priority to ask for, or 0 for the default. `supported` lists what the queue family reports
 * (VkQueueFamilyGlobalPriorityPropertiesKHR); n 0 means it could not be queried, then HIGH is asked and the driver may
 * answer VK_ERROR_NOT_PERMITTED_KHR. */
static inline uint32_t nvg_game_priority_pick(const char *env, int is_game, const char *process, const uint32_t *supported, uint32_t n)
{
    if (!env) return 0;
    const int all = !strcmp(env, "all");
    if (strcmp(env, "1") && !all) return 0;
    if (process && !strcmp(process, "WindowServer")) return 0;
    if (!is_game && !all) return 0;
    if (!n) return NVG_PRIO_HIGH;
    for (uint32_t i = 0; i < n; i++) if (supported[i] == NVG_PRIO_HIGH) return NVG_PRIO_HIGH;
    return 0;
}
#endif
