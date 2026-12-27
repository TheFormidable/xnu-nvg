// SPDX-License-Identifier: GPL-3.0-only
// ukc: radix tree (ukc/tree.h): a 64-ary trie over the index, as tall as the largest index needs. Callers serialise
// writers themselves (as Linux requires); nodes come from kmalloc with the root's gfp mask.
#include "ukc_internal.h"

struct radix_tree_node {
    unsigned int count;                       /* non-NULL slots */
    void        *slots[RADIX_TREE_MAP_SIZE];
};

static unsigned long max_index(unsigned int height)
{
    unsigned int bits = height * RADIX_TREE_MAP_SHIFT;
    return bits >= BITS_PER_LONG ? ULONG_MAX : (1UL << bits) - 1;
}

static unsigned int slot_of(unsigned long index, unsigned int level)   /* level 1 = leaves */
{
    unsigned int shift = (level - 1) * RADIX_TREE_MAP_SHIFT;
    return shift >= BITS_PER_LONG ? 0 : (unsigned int)((index >> shift) & (RADIX_TREE_MAP_SIZE - 1));
}

static struct radix_tree_node *node_alloc(const struct radix_tree_root *root)
{
    return kzalloc(sizeof(struct radix_tree_node), root->gfp_mask);
}

int radix_tree_insert(struct radix_tree_root *root, unsigned long index, void *item)
{
    struct radix_tree_node *n;
    unsigned int level;
    void **slot;
    if (WARN_ON(!item)) return -EINVAL;
    if (root->height == 0) {
        n = node_alloc(root);
        if (!n) return -ENOMEM;
        root->rnode = n; root->height = 1;
    }
    while (index > max_index(root->height)) {   /* grow upwards: the old root becomes slot 0 */
        n = node_alloc(root);
        if (!n) return -ENOMEM;
        n->slots[0] = root->rnode; n->count = 1;
        root->rnode = n; root->height++;
    }
    n = root->rnode;
    for (level = root->height; level > 1; level--) {
        slot = &n->slots[slot_of(index, level)];
        if (!*slot) {
            struct radix_tree_node *c = node_alloc(root);
            if (!c) return -ENOMEM;   /* empty intermediate nodes stay; delete and the next insert reuse them */
            *slot = c; n->count++;
        }
        n = *slot;
    }
    slot = &n->slots[slot_of(index, 1)];
    if (*slot) return -EEXIST;
    *slot = item; n->count++;
    return 0;
}

void *radix_tree_lookup(const struct radix_tree_root *root, unsigned long index)
{
    struct radix_tree_node *n = root->rnode;
    unsigned int level;
    if (!n || index > max_index(root->height)) return NULL;
    for (level = root->height; level > 1 && n; level--) n = n->slots[slot_of(index, level)];
    return n ? n->slots[slot_of(index, 1)] : NULL;
}

void *radix_tree_delete(struct radix_tree_root *root, unsigned long index)
{
    struct radix_tree_node *path[(BITS_PER_LONG + RADIX_TREE_MAP_SHIFT - 1) / RADIX_TREE_MAP_SHIFT + 1];
    struct radix_tree_node *n = root->rnode;
    unsigned int level, depth = 0;
    void *item;
    if (!n || index > max_index(root->height)) return NULL;
    for (level = root->height; level >= 1; level--) {
        path[depth++] = n;
        if (level == 1) break;
        n = n->slots[slot_of(index, level)];
        if (!n) return NULL;
    }
    item = n->slots[slot_of(index, 1)];
    if (!item) return NULL;
    n->slots[slot_of(index, 1)] = NULL;
    /* free nodes that became empty, bottom up */
    for (level = 1; depth > 0; level++) {
        struct radix_tree_node *c = path[--depth];
        if (--c->count > 0) break;
        kfree(c);
        if (depth == 0) { root->rnode = NULL; root->height = 0; break; }
        path[depth - 1]->slots[slot_of(index, level + 1)] = NULL;
    }
    return item;
}

/* first non-NULL slot at index >= start: walks the trie in order */
static void **next_in(struct radix_tree_node *n, unsigned int level, unsigned long start, unsigned long base,
                      unsigned long *found)
{
    unsigned int i, shift = (level - 1) * RADIX_TREE_MAP_SHIFT;
    unsigned long span = shift >= BITS_PER_LONG ? 0 : (1UL << shift);
    for (i = (start > base && span) ? (unsigned int)((start - base) >> shift) : 0; i < RADIX_TREE_MAP_SIZE; i++) {
        unsigned long b = base + (unsigned long)i * span;
        if (!n->slots[i]) continue;
        if (level == 1) { *found = b; return &n->slots[i]; }
        {
            void **s = next_in(n->slots[i], level - 1, start > b ? start : b, b, found);
            if (s) return s;
        }
    }
    return NULL;
}

void **ukc_radix_tree_next_slot(const struct radix_tree_root *root, struct radix_tree_iter *iter, unsigned long start)
{
    void **s;
    if (!root->rnode || start > max_index(root->height)) return NULL;
    s = next_in(root->rnode, root->height, start, 0, &iter->index);
    if (s) iter->next_index = iter->index + 1;
    return s;
}

void **ukc_radix_tree_next_slot_after(const struct radix_tree_root *root, struct radix_tree_iter *iter)
{
    if (iter->index == ULONG_MAX) return NULL;
    return ukc_radix_tree_next_slot(root, iter, iter->index + 1);
}
