#ifndef TREE_H
#define TREE_H

#include <stddef.h>

#include "config.h"
#include "errors.h"

typedef struct node
{
    char *word;
    size_t count;
    struct node *left;
    struct node *right;
    int height;
} node_t;

int tree_insert(node_t **root, const char *word, int avl);
const node_t *tree_find(const node_t *root, const char *word, size_t *comparisons);
const node_t *tree_find_prefix(const node_t *root, const char *letter, size_t length);
size_t tree_remove(node_t **root, const char *word, int avl, int all, size_t *comparisons);
size_t tree_memory(const node_t *root);
void tree_clear(node_t **root);

#endif
