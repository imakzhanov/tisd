#include <stdint.h>
#include <stdio.h>
#include "catalog.h"
#include "dictionary.h"
#include "return_codes.h"

int catalog_init(catalog *c, size_t chains, size_t quadratic, const size_t limits[2])
{
    *c = (catalog){ .limits = {limits[0], limits[1]} };
    int rc = hash_init(&c->tables[0], chains, HASH_CHAINS, HASH_DIVISION);
    if (rc == SUCCESS)
        rc = hash_init(&c->tables[1], quadratic, HASH_QUADRATIC, HASH_DIVISION);
    if (rc != SUCCESS)
        catalog_clear(c);
    return rc;
}

void catalog_clear(catalog *c)
{
    tree_clear(c->bst);
    tree_clear(c->avl);
    hash_clear(&c->tables[0]);
    hash_clear(&c->tables[1]);
    *c = (catalog){0};
}

static void tune_table(hash_table *table, size_t collisions, size_t limit, int after_rebuild)
{
    if (collisions < limit)
        return;
    const char *method = table->method == HASH_CHAINS ? "цепочки" : "пробы";
    const char *reason = after_rebuild ? "максимум коллизий после переноса" : "коллизий при вставке";
    size_t old = table->capacity;
    size_t ceiling = hash_rebuild_limit(table);
    if (old <= (SIZE_MAX - 1) / 2 && ceiling < 2 * old + 1)
        ceiling = 2 * old + 1;
    size_t best_collisions = hash_max_insert_collisions(table);
    hash_table best = {0};
    int rc = SUCCESS;
    while (old < ceiling && old <= (SIZE_MAX - 1) / 2)
    {
        size_t minimum = 2 * old + 1;
        if (minimum > ceiling)
            minimum = ceiling;
        size_t capacity = table->method == HASH_CHAINS
            ? hash_prime_capacity(minimum) : hash_probe_capacity(minimum);
        hash_table candidate = {0};
        rc = hash_rebuild_into(table, &candidate, capacity, table->function);
        if (rc != SUCCESS)
            break;
        printf("Реструктуризация (%s): %s %zu, порог %zu. Ячеек: %zu -> %zu.\n",
            method, reason, collisions, limit, old, capacity);
        collisions = hash_max_insert_collisions(&candidate);
        if (collisions < limit)
        {
            hash_clear(&best);
            hash_clear(table);
            *table = candidate;
            return;
        }
        if (collisions < best_collisions)
        {
            hash_clear(&best);
            best = candidate;
            best_collisions = collisions;
        }
        else
            hash_clear(&candidate);
        old = capacity;
        reason = "максимум коллизий после переноса";
    }
    if (best.capacity)
    {
        hash_clear(table);
        *table = best;
    }
    puts(rc == SUCCESS ? "Достигнут предел автоматического подбора размера."
        : "Не удалось продолжить перестройку.");
    printf("Сохранена таблица (%s): %zu ячеек, максимум коллизий %zu, порог %zu.\n",
        method, table->capacity, best_collisions, limit);
}

static void tune_after_transfer(catalog *c)
{
    for (size_t i = 0; i < 2; i++)
        tune_table(&c->tables[i], hash_max_insert_collisions(&c->tables[i]), c->limits[i], 1);
}

static int add_word(catalog *c, const char *word, int tune)
{
    size_t comparisons[2];
    size_t counts[] = {c->tables[0].count, c->tables[1].count};
    size_t old_capacity = c->tables[1].capacity;
    int rc = hash_add(&c->tables[0], word, &comparisons[0]);
    if (rc != SUCCESS)
        return rc;
    rc = hash_add(&c->tables[1], word, &comparisons[1]);
    if (rc != SUCCESS)
    {
        hash_remove(&c->tables[0], word, 1);
        return rc;
    }
    rc = tree_add(&c->bst, word);
    if (rc == SUCCESS)
    {
        rc = avl_add(&c->avl, word);
        /* A repeated key needs no allocation in either tree. */
        if (rc != SUCCESS)
            tree_del(&c->bst, word);
    }
    if (rc != SUCCESS)
    {
        hash_remove(&c->tables[0], word, 1);
        hash_remove(&c->tables[1], word, 1);
        return rc;
    }
    if (old_capacity != c->tables[1].capacity)
        printf("Реструктуризация: таблица проб заполнена, M = %zu.\n", c->tables[1].capacity);
    if (tune)
        for (size_t i = 0; i < 2; i++)
            if (c->tables[i].count > counts[i])
            {
                int grew = i == 1 && old_capacity != c->tables[i].capacity;
                size_t collisions = grew ? hash_max_insert_collisions(&c->tables[i]) : comparisons[i];
                tune_table(&c->tables[i], collisions, c->limits[i], grew);
            }
    return SUCCESS;
}

int catalog_add(catalog *c, const char *word)
{
    return add_word(c, word, 1);
}

int catalog_delete(catalog *c, const char *word)
{
    int rc = tree_del(&c->bst, word);
    if (rc == SUCCESS)
    {
        avl_del(&c->avl, word);
        hash_remove(&c->tables[0], word, 0);
        hash_remove(&c->tables[1], word, 0);
    }
    return rc;
}

int catalog_configure(catalog *c, size_t capacity, const hash_function *function, const size_t limits[2])
{
    hash_table next[2] = {0};
    int rebuild[2] = {0};
    int rc = SUCCESS;
    if (capacity)
    {
        size_t actual = hash_probe_capacity(capacity);
        if (!actual || actual < c->tables[1].count)
            return ERROR_SIZE;
    }
    for (size_t i = 0; i < 2 && rc == SUCCESS; i++)
    {
        rebuild[i] = capacity || function || limits[i] != c->limits[i];
        if (!rebuild[i])
            continue;
        rc = hash_copy(&c->tables[i], &next[i]);
        if (rc == SUCCESS)
            rc = hash_rebuild(&next[i], capacity ? capacity : c->tables[i].capacity,
                function ? *function : c->tables[i].function);
    }
    if (rc == SUCCESS)
    {
        for (size_t i = 0; i < 2; i++)
        {
            if (rebuild[i])
            {
                hash_clear(&c->tables[i]);
                c->tables[i] = next[i];
                c->limits[i] = limits[i];
                tune_table(&c->tables[i], hash_max_insert_collisions(&c->tables[i]), limits[i], 1);
            }
        }
    }
    else
        for (size_t i = 0; i < 2; i++)
            hash_clear(&next[i]);
    return rc;
}

int catalog_import(catalog *c, const char *path, size_t *added)
{
    FILE *file = fopen(path, "r");
    if (!file)
        return ERROR_NO_FILE;
    catalog next = { .limits = {c->limits[0], c->limits[1]} };
    size_t count = 0;
    char word[WORD_MAX + 1];
    int rc = word_read(file, word);
    if (rc == END_OF_FILE)
    {
        *added = 0;
        return fclose(file) ? ERROR_DATA : SUCCESS;
    }
    if (rc == SUCCESS)
        rc = tree_clone(c->bst, &next.bst);
    if (rc == SUCCESS)
        rc = avl_clone(c->avl, &next.avl);
    for (size_t i = 0; i < 2 && rc == SUCCESS; i++)
        rc = hash_copy(&c->tables[i], &next.tables[i]);
    while (rc == SUCCESS)
    {
        rc = add_word(&next, word, 1);
        if (rc == SUCCESS)
        {
            count++;
            rc = word_read(file, word);
        }
    }
    if (fclose(file))
        rc = ERROR_DATA;
    if (rc != END_OF_FILE)
    {
        catalog_clear(&next);
        return rc;
    }
    catalog_clear(c);
    *c = next;
    *added = count;
    return SUCCESS;
}


int catalog_initial_capacities(size_t words, size_t capacities[2])
{
    if (words >= SIZE_MAX - words / 5)
        return ERROR_SIZE;
    size_t chains = words - words / 5 - (words % 5 != 0);
    capacities[0] = hash_prime_capacity(chains + 1);
    capacities[1] = hash_probe_capacity(words + words / 5 + 1);
    return capacities[0] && capacities[1] ? SUCCESS : ERROR_SIZE;
}

int catalog_load_initial(catalog *c, const char *path, size_t *words)
{
    const size_t limits[] = {3, 5};
    FILE *file = fopen(path, "r");
    if (!file)
        return ERROR_NO_FILE;
    char word[WORD_MAX + 1];
    size_t n = 0;
    int rc;
    while ((rc = word_read(file, word)) == SUCCESS)
        n++;
    if (rc == END_OF_FILE)
    {
        size_t capacities[2];
        rc = catalog_initial_capacities(n, capacities);
        if (rc == SUCCESS && fseek(file, 0, SEEK_SET))
            rc = ERROR_DATA;
        if (rc == SUCCESS)
        {
            rc = catalog_init(c, capacities[0], capacities[1], limits);
            while (rc == SUCCESS && (rc = word_read(file, word)) == SUCCESS)
                rc = add_word(c, word, 0);
            if (rc == END_OF_FILE)
                rc = SUCCESS;
        }
    }
    if (fclose(file) && rc == SUCCESS)
        rc = ERROR_DATA;
    if (rc != SUCCESS)
        catalog_clear(c);
    else
    {
        *words = n;
        tune_after_transfer(c);
    }
    return rc;
}
