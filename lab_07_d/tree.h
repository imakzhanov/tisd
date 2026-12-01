#ifndef TREE_H
#define TREE_H

#include <stdint.h>
#include <stdlib.h>

typedef struct node
{
    char *word;
    size_t quantity;

    struct node *parent;
    struct node *left;
    struct node *right;
} node_t;

typedef enum
{
    TREE_PREORDER,
    TREE_POSTORDER,
    TREE_INORDER
} tree_order;

int tree_add(node_t **root, const char *word);
int avl_add(node_t **root, const char *word);
int avl_del(node_t **root, const char *word);
size_t avl_node_size(void);
int avl_height(const node_t *node);
typedef struct
{
    uint64_t elapsed;
    size_t ancestors;
    size_t rotations;
} avl_balance_sample;

/* Times rebalancing from the first imbalance and counts single rotations. */
int avl_add_timed(node_t **root, const char *word, uint64_t (*clock_ns)(void), avl_balance_sample *sample);
int avl_clone(const node_t *root, node_t **copy);
int tree_clone(const node_t *root, node_t **copy);
int tree_del(node_t **root, const char *word);
const node_t *tree_find(const node_t *root, const char *word, size_t *comparisons);
const node_t *tree_first(const node_t *root);
const node_t *tree_next(const node_t *node);
void tree_traverse(const node_t *root, tree_order order, void (*visit)(const node_t *));
void tree_clear(node_t *root);

#endif
