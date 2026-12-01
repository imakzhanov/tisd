#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hash.h"
#include "return_codes.h"

static size_t byte_sum(const char *word, int weighted)
{
    size_t sum = 0;
    const unsigned char *bytes = (const unsigned char *)word;
    for (size_t i = 0; bytes[i]; i++)
        sum += bytes[i] * (weighted ? i + 1 : 1);
    return sum;
}

static size_t address(const hash_table *table, const char *word)
{
    if (table->function == HASH_DIVISION)
    {
        const unsigned char *bytes = (const unsigned char *)word;
        size_t remainder = 0;
        for (size_t i = 0; bytes[i]; i++)
            remainder = (256 * remainder + bytes[i]) % table->capacity;
        return remainder;
    }
    size_t sum = byte_sum(word, table->function == HASH_WEIGHTED_SUM);
    if (table->function == HASH_MULTIPLICATION)
    {
        double product = sum * 0.6180339887498949;
        double fraction = product - (size_t)product;
        return (size_t)(table->capacity * fraction);
    }
    return sum % table->capacity;
}

size_t hash_prime_capacity(size_t minimum)
{
    size_t candidate = minimum < 2 ? 2 : minimum;
    for (;; candidate++)
    {
        size_t divisor = 2;
        while (divisor <= candidate / divisor && candidate % divisor)
            divisor++;
        if (candidate >= 2 && divisor > candidate / divisor)
            return candidate;
        if (candidate == SIZE_MAX)
            return 0;
    }
}

/* For primes M = 3 mod 4, the positive and negative squares cover distinct slots. */
size_t hash_probe_capacity(size_t minimum)
{
    size_t capacity = hash_prime_capacity(minimum < 3 ? 3 : minimum);
    while (capacity && capacity % 4 != 3)
        capacity = hash_prime_capacity(capacity + 1);
    return capacity;
}

int hash_init(hash_table *table, size_t capacity, hash_method method, hash_function function)
{
    *table = (hash_table){ .method = method, .function = function };
    size_t width = method != HASH_CHAINS ? sizeof(hash_slot) : sizeof(hash_link *);
    if (!capacity || capacity > SIZE_MAX / width)
        return ERROR_SIZE;
    capacity = method != HASH_CHAINS ? hash_probe_capacity(capacity) : hash_prime_capacity(capacity);
    if (!capacity || capacity > SIZE_MAX / width)
        return ERROR_SIZE;
    void *storage = calloc(capacity, width);
    if (!storage)
        return ERROR_ALLOC_MEMORY;
    if (method != HASH_CHAINS)
        table->data.slots = storage;
    else
        table->data.buckets = storage;
    table->capacity = capacity;
    return SUCCESS;
}

void hash_clear(hash_table *table)
{
    for (size_t i = 0; i < table->capacity; i++)
    {
        if (table->method != HASH_CHAINS)
            free(table->data.slots[i].word);
        else
        {
            hash_link *node = table->data.buckets[i];
            while (node)
            {
                hash_link *next = node->next;
                free(node->word);
                free(node);
                node = next;
            }
        }
    }
    if (table->method != HASH_CHAINS)
        free(table->data.slots);
    else
        free(table->data.buckets);
    *table = (hash_table){0};
}

static hash_link **chain_position(const hash_table *table, const char *word, size_t *cmp)
{
    hash_link **link = &table->data.buckets[address(table, word)];
    *cmp = 0;
    while (*link)
    {
        (*cmp)++;
        if (!strcmp((*link)->word, word))
            break;
        link = &(*link)->next;
    }
    return link;
}

/* Return the matching slot or the first reusable slot on the probe path. */
static hash_slot *probe_position(const hash_table *table, const char *word, size_t *cmp)
{
    const size_t base = address(table, word), m = table->capacity;
    const int linear = table->method == HASH_LINEAR;
    size_t i = base;
    size_t offset = 0, difference = 1;
    hash_slot *first_deleted = NULL;
    *cmp = 0;
    for (size_t step = 0; step < m; step++)
    {
        if (linear)
        {
            if (step && ++i == m)
                i = 0;
        }
        else if (step % 2)
        {
            /* Build successive squares with 1, 3, 5, ... to avoid multiplication. */
            offset += difference;
            if (offset >= m)
                offset -= m;
            difference += 2;
            i = base + offset;
            if (i >= m)
                i -= m;
        }
        else
            i = base >= offset ? base - offset : m - (offset - base);
        hash_slot *slot = &table->data.slots[i];
        if (slot->word)
        {
            (*cmp)++;
            if (!strcmp(slot->word, word))
                return slot;
        }
        else if (!slot->deleted)
            return first_deleted ? first_deleted : slot;
        else if (!first_deleted)
            first_deleted = slot;
    }
    return first_deleted;
}

size_t hash_find(const hash_table *table, const char *word, size_t *cmp)
{
    if (table->method != HASH_CHAINS)
    {
        const hash_slot *slot = probe_position(table, word, cmp);
        return slot && slot->word ? slot->quantity : 0;
    }
    const hash_link *node = *chain_position(table, word, cmp);
    return node ? node->quantity : 0;
}

static int put(hash_table *table, const char *word, size_t quantity, size_t *cmp)
{
    if (table->method != HASH_CHAINS)
    {
        hash_slot *slot = probe_position(table, word, cmp);
        if (!slot)
            return ERROR_SIZE;
        if (slot->word)
        {
            slot->quantity += quantity;
            return SUCCESS;
        }
        char *copy = strdup(word);
        if (!copy)
            return ERROR_ALLOC_MEMORY;
        *slot = (hash_slot){ .word = copy, .quantity = quantity };
    }
    else
    {
        hash_link **link = chain_position(table, word, cmp);
        if (*link)
        {
            (*link)->quantity += quantity;
            return SUCCESS;
        }
        hash_link *node = malloc(sizeof(*node));
        if (!node)
            return ERROR_ALLOC_MEMORY;
        node->word = strdup(word);
        if (!node->word)
        {
            free(node);
            return ERROR_ALLOC_MEMORY;
        }
        node->quantity = quantity;
        node->next = NULL;
        *link = node;
    }
    table->count++;
    return SUCCESS;
}

int hash_rebuild_into(const hash_table *table, hash_table *next, size_t capacity, hash_function function)
{
    int rc = hash_init(next, capacity, table->method, function);
    if (rc == SUCCESS && table->method != HASH_CHAINS && next->capacity < table->count)
        rc = ERROR_SIZE;
    size_t cmp;
    for (size_t i = 0; rc == SUCCESS && i < table->capacity; i++)
    {
        if (table->method != HASH_CHAINS)
        {
            const hash_slot *s = &table->data.slots[i];
            if (s->word)
                rc = put(next, s->word, s->quantity, &cmp);
        }
        else
            for (hash_link *p = table->data.buckets[i]; p && rc == SUCCESS; p = p->next)
                rc = put(next, p->word, p->quantity, &cmp);
    }
    if (rc != SUCCESS)
        hash_clear(next);
    return rc;
}

int hash_rebuild(hash_table *table, size_t capacity, hash_function function)
{
    hash_table next;
    int rc = hash_rebuild_into(table, &next, capacity, function);
    if (rc == SUCCESS)
    {
        hash_clear(table);
        *table = next;
    }
    return rc;
}

int hash_add(hash_table *table, const char *word, size_t *cmp)
{
    int rc = put(table, word, 1, cmp);
    if (rc != ERROR_SIZE || table->capacity > (SIZE_MAX - 1) / 2)
        return rc;
    size_t before = *cmp;
    rc = hash_rebuild(table, 2 * table->capacity + 1, table->function);
    if (rc == SUCCESS)
    {
        rc = put(table, word, 1, cmp);
        *cmp += before;
    }
    return rc;
}

void hash_remove(hash_table *table, const char *word, int one_occurrence)
{
    size_t cmp;
    if (table->method != HASH_CHAINS)
    {
        hash_slot *s = probe_position(table, word, &cmp);
        if (!s || !s->word)
            return;
        if (one_occurrence && --s->quantity)
            return;
        free(s->word);
        *s = (hash_slot){ .deleted = 1 };
    }
    else
    {
        hash_link **link = chain_position(table, word, &cmp);
        if (!*link)
            return;
        hash_link *node = *link;
        if (one_occurrence && --node->quantity)
            return;
        *link = node->next;
        free(node->word);
        free(node);
    }
    table->count--;
}

int hash_copy(const hash_table *source, hash_table *copy)
{
    int rc = hash_init(copy, source->capacity, source->method, source->function);
    for (size_t i = 0; rc == SUCCESS && i < source->capacity; i++)
    {
        if (source->method != HASH_CHAINS)
        {
            hash_slot slot = source->data.slots[i];
            if (slot.word && !(slot.word = strdup(slot.word)))
                rc = ERROR_ALLOC_MEMORY;
            copy->data.slots[i] = slot;
        }
        else
        {
            hash_link **tail = &copy->data.buckets[i];
            for (const hash_link *p = source->data.buckets[i]; p; p = p->next)
            {
                hash_link *node = malloc(sizeof(*node));
                if (!node || !(node->word = strdup(p->word)))
                {
                    free(node);
                    rc = ERROR_ALLOC_MEMORY;
                    break;
                }
                node->quantity = p->quantity;
                node->next = NULL;
                *tail = node;
                tail = &node->next;
            }
        }
    }
    if (rc == SUCCESS)
        copy->count = source->count;
    else
        hash_clear(copy);
    return rc;
}

double hash_mean(const hash_table *table)
{
    double sum = 0;
    for (size_t i = 0; i < table->capacity; i++)
    {
        if (table->method != HASH_CHAINS)
        {
            const hash_slot *s = &table->data.slots[i];
            if (s->word)
            {
                size_t cmp;
                hash_find(table, s->word, &cmp);
                sum += cmp;
            }
        }
        else
        {
            size_t depth = 0;
            for (const hash_link *p = table->data.buckets[i]; p; p = p->next)
                sum += ++depth;
        }
    }
    return table->count ? sum / table->count : 0;
}

size_t hash_rebuild_limit(const hash_table *table)
{
    size_t max = 0;
    for (size_t i = 0; i < table->capacity; i++)
    {
        if (table->method != HASH_CHAINS)
        {
            const char *word = table->data.slots[i].word;
            size_t sum = word ? byte_sum(word, 1) : 0;
            if (sum > max)
                max = sum;
        }
        else
            for (const hash_link *p = table->data.buckets[i]; p; p = p->next)
            {
                size_t sum = byte_sum(p->word, 1);
                if (sum > max)
                    max = sum;
            }
    }
    /* Use the unmodded weighted sum to bound the automatic capacity search. */
    if (max >= SIZE_MAX - table->count)
        return SIZE_MAX;
    return max + table->count + 1;
}

size_t hash_max_insert_collisions(const hash_table *table)
{
    size_t max = 0;
    for (size_t i = 0; i < table->capacity; i++)
    {
        size_t collisions = 0;
        if (table->method != HASH_CHAINS)
        {
            const hash_slot *slot = &table->data.slots[i];
            if (slot->word)
            {
                size_t searched;
                hash_find(table, slot->word, &searched);
                collisions = searched - 1;
            }
        }
        else
            for (const hash_link *p = table->data.buckets[i]; p && p->next; p = p->next)
                collisions++;
        if (collisions > max)
            max = collisions;
    }
    return max;
}

/* Only used for fresh tables with distinct keys and no deletion marks. */
size_t hash_placement_collisions(const hash_table *table)
{
    size_t collisions = 0;
    for (size_t index = 0; index < table->capacity; index++)
    {
        if (table->method != HASH_CHAINS)
        {
            const char *word = table->data.slots[index].word;
            if (word && address(table, word) != index)
                collisions++;
        }
        else
            for (const hash_link *p = table->data.buckets[index]; p && p->next; p = p->next)
                collisions++;
    }
    return collisions;
}

size_t hash_bytes(const hash_table *table)
{
    size_t bytes = sizeof(table->capacity) + sizeof(table->count) + sizeof(table->method)
        + sizeof(table->function) + sizeof(table->data.buckets);
    for (size_t i = 0; i < table->capacity; i++)
    {
        if (table->method != HASH_CHAINS)
        {
            const hash_slot *slot = &table->data.slots[i];
            bytes += sizeof(slot->word) + sizeof(slot->quantity) + sizeof(slot->deleted);
            if (slot->word)
                bytes += strlen(slot->word) + 1;
        }
        else
        {
            bytes += sizeof(hash_link *);
            for (const hash_link *p = table->data.buckets[i]; p; p = p->next)
                bytes += sizeof(p->word) + sizeof(p->quantity) + sizeof(p->next) + strlen(p->word) + 1;
        }
    }
    return bytes;
}

void hash_print(const hash_table *table)
{
    printf("%s, M = %zu, N = %zu, среднее сравнений %.2f\n",
        table->method != HASH_CHAINS ? "Пробы" : "Цепочки",
        table->capacity, table->count,
        hash_mean(table));
    for (size_t i = 0; i < table->capacity; i++)
    {
        printf("[%zu]", i);
        if (table->method != HASH_CHAINS)
        {
            const hash_slot *s = &table->data.slots[i];
            if (s->word)
                printf(" %s (%zu)", s->word, s->quantity);
            else
                printf(" %s", s->deleted ? "удалено" : "-");
        }
        else
        {
            if (!table->data.buckets[i])
                printf(" -");
            for (const hash_link *p = table->data.buckets[i]; p; p = p->next)
                printf(" %s (%zu)%s", p->word, p->quantity, p->next ? " ->" : "");
        }
        putchar('\n');
    }
}
