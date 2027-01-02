/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal D1: the recipes of an app's pipeline stages, so that a new NVGMetal, new templates or a new driver (a new
 * cache identity, which empties the app cache: nvg_shader_cache_app_dir) compiles them again before the app asks.
 * WindowServer is the reason: with a cold cache its first frames wait ~100 ms for every pipeline.
 *
 * A recipe is what nvg_shader_stage_nvuc was given for a stage it translated and compiled: the stage, the function
 * (entry, threads, air2nvvm options), the render state, the fragment's reads, the link, and the AIR (stored once per
 * distinct AIR, by its SHA-256). Nothing in it depends on the identity: compiled again under a new one it gives that
 * identity's entry, by the same path as the app's own request (the driver still validates everything, S3 keys too).
 *
 * The journal is one append-only file per app, next to the identities' directories (which nvg_shader_cache_app_dir
 * clears, the journal stays): <app dir>/recipes.nvgrc. A recipe already there is not written again. A journal made
 * by a build with other struct sizes is started anew. Capped at NVG_RECIPES_MAX_BYTES (recording stops there). */
#ifndef NVG_SHADER_RECIPES_H
#define NVG_SHADER_RECIPES_H
#include <stdint.h>
#include "nvg_shader.h"

#define NVG_RECIPES_MAX_BYTES (64ull << 20)

struct nvg_recipes;
/* Opens (or makes) the journal at path and reads which recipes and AIRs it has. NULL when it cannot be opened. */
struct nvg_recipes *nvg_recipes_open(const char *path);
void nvg_recipes_close(struct nvg_recipes *r);
/* An nvg_shader_compiled_fn: ctx is the struct nvg_recipes. Appends the recipe unless the journal has it. */
void nvg_recipes_note(void *ctx, int stage, const struct nvg_shader_fn *fn, const struct nvg_render_state *rs,
                      const struct nvg_fragment_reads *reads, const char *link);
/* recipes in the journal (for tests and the log) */
unsigned nvg_recipes_count(struct nvg_recipes *r);

struct nvg_recipes_warm_stats {
    unsigned recipes;      /* in the journal */
    unsigned done;         /* nvg_shader_stage_nvuc answered OK (compiled now, or already in the cache) */
    unsigned failed;       /* it refused (the reason is the app's to see when it asks) */
    unsigned skipped;      /* a journal of another build's struct sizes, or a recipe whose AIR is missing */
    int stopped;           /* stop() said so before the end */
};
/* Every recipe of the journal at path through nvg_shader_stage_nvuc on s (which has the app cache), in the order they
 * were first compiled: lock() before and unlock() after each one (NVGMetal: one compile at a time), stop(ctx) between
 * them. Any of the three may be NULL. 0, or -1 when the journal cannot be read. */
int nvg_recipes_warm(const char *path, struct nvg_shader *s, void (*lock)(void), void (*unlock)(void), int (*stop)(void *),
                     void *ctx, struct nvg_recipes_warm_stats *st);
/* One line per recipe for whoever checks a journal (ws_pipelines recipes): its entry, its stage, nvg_shader_stage_nvuc's
 * answer (NVG_SHADER_OK or the refusal) and, on a refusal, what failed (NULL otherwise). */
typedef void (*nvg_recipes_report_fn)(void *rctx, const char *entry, int stage, int result, const char *error);
/* nvg_recipes_warm, telling report (which may be NULL) each recipe it compiled or that was refused. */
int nvg_recipes_replay(const char *path, struct nvg_shader *s, void (*lock)(void), void (*unlock)(void), int (*stop)(void *),
                       void *ctx, struct nvg_recipes_warm_stats *st, nvg_recipes_report_fn report, void *rctx);
#endif
