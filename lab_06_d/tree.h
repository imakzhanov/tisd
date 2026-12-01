#ifndef TREE_H
#define TREE_H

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
int tree_clone(const node_t *root, node_t **copy);
int tree_del(node_t **root, const char *word);
const node_t *tree_find(const node_t *root, const char *word, size_t *comparisons);
const node_t *tree_first(const node_t *root);
const node_t *tree_next(const node_t *node);
void tree_traverse(const node_t *root, tree_order order, void (*visit)(const node_t *));
void tree_clear(node_t *root);

#endif
