#ifndef HASH_H
#define HASH_H

#include <stddef.h>

typedef enum { HASH_CHAINS, HASH_QUADRATIC, HASH_LINEAR } hash_method;
typedef enum { HASH_SUM, HASH_WEIGHTED_SUM, HASH_MULTIPLICATION, HASH_DIVISION } hash_function;

typedef struct hash_link
{
    char *word;
    size_t quantity;
    struct hash_link *next;
} hash_link;

typedef struct
{
    char *word;
    size_t quantity;
    int deleted;
} hash_slot;

typedef struct
{
    size_t capacity, count;
    hash_method method;
    hash_function function;
    union
    {
        hash_link **buckets;
        hash_slot *slots;
    } data;
} hash_table;

/* Returns the first prime at or above minimum, or zero on overflow. */
size_t hash_prime_capacity(size_t minimum);
size_t hash_probe_capacity(size_t minimum);
int hash_init(hash_table *table, size_t capacity, hash_method method, hash_function function);
void hash_clear(hash_table *table);
int hash_add(hash_table *table, const char *word, size_t *comparisons);
size_t hash_find(const hash_table *table, const char *word, size_t *comparisons);
void hash_remove(hash_table *table, const char *word, int one_occurrence);
int hash_rebuild(hash_table *table, size_t capacity, hash_function function);
int hash_rebuild_into(const hash_table *table, hash_table *next, size_t capacity, hash_function function);
int hash_copy(const hash_table *source, hash_table *copy);
double hash_mean(const hash_table *table);
size_t hash_placement_collisions(const hash_table *table);
size_t hash_max_insert_collisions(const hash_table *table);
size_t hash_rebuild_limit(const hash_table *table);
size_t hash_bytes(const hash_table *table);
void hash_print(const hash_table *table);

#endif
