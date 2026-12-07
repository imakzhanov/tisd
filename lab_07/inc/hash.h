#ifndef HASH_H
#define HASH_H

#include <stddef.h>

#include "config.h"
#include "errors.h"

typedef enum { CHAINS, LINEAR } hash_method_t;
typedef enum { BYTE_SUM, WEIGHTED_SUM } hash_function_t;

typedef struct
{
    char *word;
    size_t count;
    size_t insert_comparisons;
} hash_entry_t;

typedef struct hash_link
{
    hash_entry_t entry;
    struct hash_link *next;
} hash_link_t;

typedef struct
{
    union
    {
        hash_link_t **buckets;
        hash_entry_t *slots;
    } data;
    size_t capacity;
    size_t size;
    size_t collisions;
    hash_method_t method;
    hash_function_t function;
} hash_t;

int hash_init(hash_t *table, size_t capacity, hash_method_t method, hash_function_t function);
void hash_clear(hash_t *table);
int hash_insert(hash_t *table, const char *word, size_t *comparisons);
size_t hash_find(const hash_t *table, const char *word, size_t *comparisons);
size_t hash_remove(hash_t *table, const char *word, int all, size_t *comparisons);
int hash_rebuild(const hash_t *table, hash_t *next, size_t capacity, hash_function_t function);
size_t hash_memory(const hash_t *table);
const char *hash_method_name(hash_method_t method);
const char *hash_function_name(hash_function_t function);
void hash_print(const hash_t *table);

#endif
