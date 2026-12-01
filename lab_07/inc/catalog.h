#ifndef CATALOG_H
#define CATALOG_H

#include "hash.h"
#include "tree.h"

typedef struct
{
    node_t *bst;
    node_t *avl;
    hash_t tables[2];
    size_t limit;
} catalog_t;

int catalog_init(catalog_t *catalog);
void catalog_clear(catalog_t *catalog);
int catalog_load(catalog_t *catalog, const char *path);
int catalog_insert(catalog_t *catalog, const char *word, int verbose);
size_t catalog_remove(catalog_t *catalog, const char *word, int all);
size_t catalog_remove_prefix(catalog_t *catalog, const char *letter);
int catalog_configure(catalog_t *catalog, size_t capacity, hash_function_t function, size_t limit);
void catalog_tune(hash_t *table, const char *word, size_t comparisons, size_t limit, int verbose);

#endif
