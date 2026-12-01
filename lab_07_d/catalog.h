#ifndef CATALOG_H
#define CATALOG_H

#include "tree.h"
#include "hash.h"

typedef struct
{
    node_t *bst, *avl;
    hash_table tables[2];
    size_t limits[2];
} catalog;

int catalog_init(catalog *c, size_t chains, size_t quadratic, const size_t limits[2]);
void catalog_clear(catalog *c);
int catalog_add(catalog *c, const char *word);
int catalog_delete(catalog *c, const char *word);
int catalog_import(catalog *c, const char *path, size_t *added);
/* Zero capacity and a null function preserve the corresponding settings. */
int catalog_configure(catalog *c, size_t capacity, const hash_function *function, const size_t limits[2]);
int catalog_initial_capacities(size_t words, size_t capacities[2]);
int catalog_load_initial(catalog *c, const char *path, size_t *words);

#endif
