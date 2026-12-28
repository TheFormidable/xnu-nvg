// SPDX-License-Identifier: GPL-3.0-only
// ukc: red-black trees (ukc/tree.h). The textbook algorithm (insert fix-up by recolouring and rotations, delete
// fix-up of the doubly black node), with the colour in bit 0 of the parent word: 0 red, 1 black.
#include "ukc_internal.h"

#define RB_RED   0UL
#define RB_BLACK 1UL

static inline unsigned long color_of(const struct rb_node *n) { return n ? (n->__rb_parent_color & 1UL) : RB_BLACK; }
static inline bool is_red(const struct rb_node *n)   { return n && !(n->__rb_parent_color & 1UL); }
static inline void set_parent(struct rb_node *n, struct rb_node *p)
{ n->__rb_parent_color = (unsigned long)p | (n->__rb_parent_color & 1UL); }
static inline void set_color(struct rb_node *n, unsigned long c)
{ n->__rb_parent_color = (n->__rb_parent_color & ~1UL) | c; }

/* parent's link to old (or the root) now points at new */
static void change_child(struct rb_node *old, struct rb_node *new, struct rb_node *parent, struct rb_root *root)
{
    if (!parent) root->rb_node = new;
    else if (parent->rb_left == old) parent->rb_left = new;
    else parent->rb_right = new;
}

static void rotate_left(struct rb_node *x, struct rb_root *root)
{
    struct rb_node *y = x->rb_right, *p = rb_parent(x);
    x->rb_right = y->rb_left;
    if (y->rb_left) set_parent(y->rb_left, x);
    set_parent(y, p);
    change_child(x, y, p, root);
    y->rb_left = x;
    set_parent(x, y);
}

static void rotate_right(struct rb_node *x, struct rb_root *root)
{
    struct rb_node *y = x->rb_left, *p = rb_parent(x);
    x->rb_left = y->rb_right;
    if (y->rb_right) set_parent(y->rb_right, x);
    set_parent(y, p);
    change_child(x, y, p, root);
    y->rb_right = x;
    set_parent(x, y);
}

void rb_insert_color(struct rb_node *node, struct rb_root *root)
{
    struct rb_node *parent, *gparent, *uncle;
    set_color(node, RB_RED);
    while ((parent = rb_parent(node)) && is_red(parent)) {
        gparent = rb_parent(parent);   /* a red parent is never the root */
        if (parent == gparent->rb_left) {
            uncle = gparent->rb_right;
            if (is_red(uncle)) {
                set_color(uncle, RB_BLACK); set_color(parent, RB_BLACK); set_color(gparent, RB_RED);
                node = gparent;
                continue;
            }
            if (node == parent->rb_right) { rotate_left(parent, root); node = parent; parent = rb_parent(node); }
            set_color(parent, RB_BLACK); set_color(gparent, RB_RED);
            rotate_right(gparent, root);
        } else {
            uncle = gparent->rb_left;
            if (is_red(uncle)) {
                set_color(uncle, RB_BLACK); set_color(parent, RB_BLACK); set_color(gparent, RB_RED);
                node = gparent;
                continue;
            }
            if (node == parent->rb_left) { rotate_right(parent, root); node = parent; parent = rb_parent(node); }
            set_color(parent, RB_BLACK); set_color(gparent, RB_RED);
            rotate_left(gparent, root);
        }
    }
    set_color(root->rb_node, RB_BLACK);
}

/* x (possibly NULL) with parent xp carries an extra black */
static void erase_fixup(struct rb_node *x, struct rb_node *xp, struct rb_root *root)
{
    struct rb_node *w;
    while (x != root->rb_node && !is_red(x)) {
        if (x == xp->rb_left) {
            w = xp->rb_right;
            if (is_red(w)) {
                set_color(w, RB_BLACK); set_color(xp, RB_RED); rotate_left(xp, root); w = xp->rb_right;
            }
            if (!is_red(w->rb_left) && !is_red(w->rb_right)) {
                set_color(w, RB_RED); x = xp; xp = rb_parent(x);
            } else {
                if (!is_red(w->rb_right)) {
                    set_color(w->rb_left, RB_BLACK); set_color(w, RB_RED); rotate_right(w, root); w = xp->rb_right;
                }
                set_color(w, color_of(xp)); set_color(xp, RB_BLACK);
                if (w->rb_right) set_color(w->rb_right, RB_BLACK);
                rotate_left(xp, root);
                x = root->rb_node;
                break;
            }
        } else {
            w = xp->rb_left;
            if (is_red(w)) {
                set_color(w, RB_BLACK); set_color(xp, RB_RED); rotate_right(xp, root); w = xp->rb_left;
            }
            if (!is_red(w->rb_left) && !is_red(w->rb_right)) {
                set_color(w, RB_RED); x = xp; xp = rb_parent(x);
            } else {
                if (!is_red(w->rb_left)) {
                    set_color(w->rb_right, RB_BLACK); set_color(w, RB_RED); rotate_left(w, root); w = xp->rb_left;
                }
                set_color(w, color_of(xp)); set_color(xp, RB_BLACK);
                if (w->rb_left) set_color(w->rb_left, RB_BLACK);
                rotate_right(xp, root);
                x = root->rb_node;
                break;
            }
        }
    }
    if (x) set_color(x, RB_BLACK);
}

void rb_erase(struct rb_node *z, struct rb_root *root)
{
    struct rb_node *x, *xp, *y = z;
    unsigned long y_color = color_of(y);
    if (!z->rb_left) {
        x = z->rb_right; xp = rb_parent(z);
        change_child(z, x, xp, root);
        if (x) set_parent(x, xp);
    } else if (!z->rb_right) {
        x = z->rb_left; xp = rb_parent(z);
        change_child(z, x, xp, root);
        set_parent(x, xp);
    } else {
        y = z->rb_right;
        while (y->rb_left) y = y->rb_left;     /* successor */
        y_color = color_of(y);
        x = y->rb_right;
        if (rb_parent(y) == z) {
            xp = y;
        } else {
            xp = rb_parent(y);
            xp->rb_left = x;
            if (x) set_parent(x, xp);
            y->rb_right = z->rb_right;
            set_parent(z->rb_right, y);
        }
        change_child(z, y, rb_parent(z), root);
        y->__rb_parent_color = z->__rb_parent_color;   /* z's parent and colour */
        y->rb_left = z->rb_left;
        set_parent(z->rb_left, y);
    }
    if (y_color == RB_BLACK) erase_fixup(x, xp, root);
}

void rb_replace_node(struct rb_node *victim, struct rb_node *new_node, struct rb_root *root)
{
    struct rb_node *parent = rb_parent(victim);
    *new_node = *victim;
    if (victim->rb_left) set_parent(victim->rb_left, new_node);
    if (victim->rb_right) set_parent(victim->rb_right, new_node);
    change_child(victim, new_node, parent, root);
}

struct rb_node *rb_first(const struct rb_root *root)
{
    struct rb_node *n = root->rb_node;
    if (!n) return NULL;
    while (n->rb_left) n = n->rb_left;
    return n;
}

struct rb_node *rb_last(const struct rb_root *root)
{
    struct rb_node *n = root->rb_node;
    if (!n) return NULL;
    while (n->rb_right) n = n->rb_right;
    return n;
}

struct rb_node *rb_next(const struct rb_node *node)
{
    struct rb_node *parent;
    if (RB_EMPTY_NODE(node)) return NULL;
    if (node->rb_right) {
        node = node->rb_right;
        while (node->rb_left) node = node->rb_left;
        return (struct rb_node *)node;
    }
    while ((parent = rb_parent(node)) && node == parent->rb_right) node = parent;
    return parent;
}

struct rb_node *rb_prev(const struct rb_node *node)
{
    struct rb_node *parent;
    if (RB_EMPTY_NODE(node)) return NULL;
    if (node->rb_left) {
        node = node->rb_left;
        while (node->rb_right) node = node->rb_right;
        return (struct rb_node *)node;
    }
    while ((parent = rb_parent(node)) && node == parent->rb_left) node = parent;
    return parent;
}

static struct rb_node *leftmost_leaf(const struct rb_node *n)
{
    for (;;) {
        if (n->rb_left) n = n->rb_left;
        else if (n->rb_right) n = n->rb_right;
        else return (struct rb_node *)n;
    }
}

struct rb_node *ukc_rb_first_postorder(const struct rb_root *root)
{
    return root->rb_node ? leftmost_leaf(root->rb_node) : NULL;
}

struct rb_node *ukc_rb_next_postorder(const struct rb_node *node)
{
    const struct rb_node *parent;
    if (!node) return NULL;
    parent = rb_parent(node);
    if (parent && node == parent->rb_left && parent->rb_right) return leftmost_leaf(parent->rb_right);
    return (struct rb_node *)parent;
}
