/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc: red-black trees (linux/rbtree.h) and radix trees (linux/radix-tree.h). src/ukc_rbtree.c, src/ukc_radix.c.
 * Own implementations of the documented API: the caller links a node with rb_link_node, then rb_insert_color
 * rebalances; rb_erase removes. The colour lives in the low bit of the parent pointer, as the API's RB_EMPTY_NODE
 * and RB_CLEAR_NODE expect (a node whose parent is itself is not in a tree). */
#ifndef UKC_TREE_H
#define UKC_TREE_H

struct rb_node {
    unsigned long  __rb_parent_color;
    struct rb_node *rb_right;
    struct rb_node *rb_left;
} __attribute__((aligned(sizeof(long))));
struct rb_root { struct rb_node *rb_node; };
struct rb_root_cached { struct rb_root rb_root; struct rb_node *rb_leftmost; };
#define RB_ROOT        (struct rb_root) { NULL, }
#define RB_ROOT_CACHED (struct rb_root_cached) { { NULL, }, NULL }
#define rb_parent(r)   ((struct rb_node *)((r)->__rb_parent_color & ~3UL))
#define rb_entry(ptr, type, member) container_of(ptr, type, member)
#define rb_entry_safe(ptr, type, member) ({ __typeof__(ptr) ____p = (ptr); ____p ? rb_entry(____p, type, member) : NULL; })
#define RB_EMPTY_ROOT(root)  (READ_ONCE((root)->rb_node) == NULL)
#define RB_EMPTY_NODE(node)  ((node)->__rb_parent_color == (unsigned long)(node))
#define RB_CLEAR_NODE(node)  ((node)->__rb_parent_color = (unsigned long)(node))
static inline void rb_link_node(struct rb_node *node, struct rb_node *parent, struct rb_node **link)
{
    node->__rb_parent_color = (unsigned long)parent;   /* red */
    node->rb_left = node->rb_right = NULL;
    *link = node;
}
void rb_insert_color(struct rb_node *node, struct rb_root *root);
void rb_erase(struct rb_node *node, struct rb_root *root);
void rb_replace_node(struct rb_node *victim, struct rb_node *new_node, struct rb_root *root);
struct rb_node *rb_first(const struct rb_root *root);
struct rb_node *rb_last(const struct rb_root *root);
struct rb_node *rb_next(const struct rb_node *node);
struct rb_node *rb_prev(const struct rb_node *node);
#define rb_first_cached(root) ((root)->rb_leftmost)
static inline void rb_insert_color_cached(struct rb_node *n, struct rb_root_cached *r, bool leftmost)
{ if (leftmost) r->rb_leftmost = n; rb_insert_color(n, &r->rb_root); }
static inline void rb_erase_cached(struct rb_node *n, struct rb_root_cached *r)
{ if (r->rb_leftmost == n) r->rb_leftmost = rb_next(n); rb_erase(n, &r->rb_root); }
#define rbtree_postorder_for_each_entry_safe(pos, n, root, field) \
    for (pos = rb_entry_safe(ukc_rb_first_postorder(root), __typeof__(*pos), field); \
         pos && ({ n = rb_entry_safe(ukc_rb_next_postorder(&pos->field), __typeof__(*pos), field); 1; }); pos = n)
struct rb_node *ukc_rb_first_postorder(const struct rb_root *root);
struct rb_node *ukc_rb_next_postorder(const struct rb_node *node);

/* radix tree: maps unsigned long index -> non-NULL pointer. ukc's is a 64-ary trie (6 bits per level). */
#define RADIX_TREE_MAP_SHIFT 6
#define RADIX_TREE_MAP_SIZE  (1UL << RADIX_TREE_MAP_SHIFT)
struct radix_tree_node;
struct radix_tree_root {
    gfp_t                   gfp_mask;
    unsigned int            height;   /* levels below the root pointer; 0 = empty */
    struct radix_tree_node *rnode;
};
#define RADIX_TREE_INIT(name, mask) { .gfp_mask = (mask), .height = 0, .rnode = NULL }
#define RADIX_TREE(name, mask) struct radix_tree_root name = RADIX_TREE_INIT(name, mask)
#define INIT_RADIX_TREE(root, mask) do { (root)->gfp_mask = (mask); (root)->height = 0; (root)->rnode = NULL; } while (0)
struct radix_tree_iter { unsigned long index; unsigned long next_index; };
int   radix_tree_insert(struct radix_tree_root *root, unsigned long index, void *item);  /* 0, -EEXIST, -ENOMEM */
void *radix_tree_lookup(const struct radix_tree_root *root, unsigned long index);
void *radix_tree_delete(struct radix_tree_root *root, unsigned long index);
/* the first used slot at an index >= start (sets iter->index), and the next one after iter->index */
void **ukc_radix_tree_next_slot(const struct radix_tree_root *root, struct radix_tree_iter *iter, unsigned long start);
void **ukc_radix_tree_next_slot_after(const struct radix_tree_root *root, struct radix_tree_iter *iter);
#define radix_tree_for_each_slot(slot, root, iter, start) \
    for (slot = ukc_radix_tree_next_slot((root), (iter), (start)); slot; \
         slot = ukc_radix_tree_next_slot_after((root), (iter)))
static inline void *radix_tree_deref_slot(void **slot) { return *slot; }
static inline bool radix_tree_empty(const struct radix_tree_root *r) { return r->rnode == NULL; }

#endif
