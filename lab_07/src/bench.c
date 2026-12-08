#define _POSIX_C_SOURCE 200809L

#include "hash.h"
#include "io.h"
#include "tree.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define KEY_BYTES 6
#define SEARCH_ROUNDS 100
#define DELETE_ROUNDS 30

typedef struct
{
    char word[KEY_BYTES];
} key_t;

typedef enum { BST, AVL, HASH_CHAINS, HASH_LINEAR } kind_t;

typedef struct
{
    kind_t kind;
    node_t *root;
    hash_t hash;
} index_t;

typedef struct
{
    double time;
    size_t comparisons;
} result_t;

typedef struct
{
    double search;
    double deletion;
    size_t memory;
} index_metrics_t;

static const char *names[] = {"BST", "AVL", "chains", "linear"};

// Генерирует тестовые слова и перемешивает их с заданным начальным значением.
static void make_keys(key_t *keys, size_t count, uint32_t state)
{
    const char alphabet[] = "abcdefghijklmnopqrstuvwxyz";
    for (size_t i = 0; i < count; ++i)
    {
        keys[i].word[0] = alphabet[i % 26];
        keys[i].word[1] = alphabet[i / 26 % 26];
        keys[i].word[2] = alphabet[i / (26 * 26) % 26];
        keys[i].word[3] = 'a';
        keys[i].word[4] = 'a';
        keys[i].word[5] = '\0';
    }

    for (size_t i = count - 1; i > 0; --i)
    {
        state = state * UINT32_C(1664525) + UINT32_C(1013904223);
        size_t j = state % (i + 1);
        key_t temp = keys[i];
        keys[i] = keys[j];
        keys[j] = temp;
    }
}

// Освобождает память тестовой структуры.
static void clear_index(index_t *index)
{
    tree_clear(&index->root);
    hash_clear(&index->hash);
}

// Наполняет индекс в фиксированном порядке без автоматической настройки таблицы.
static int build_index(index_t *index, kind_t kind, const key_t *keys, size_t count,
                       size_t capacity)
{
    *index = (index_t){.kind = kind};
    int rc = OK;
    if (kind >= HASH_CHAINS)
        rc = hash_init(&index->hash, capacity, kind == HASH_CHAINS ? CHAINS : LINEAR, POLYNOMIAL);
    for (size_t i = 0; i < count && rc == OK; ++i)
    {
        if (kind < HASH_CHAINS)
            rc = tree_insert(&index->root, keys[i].word, kind == AVL);
        else
            rc = hash_insert(&index->hash, keys[i].word, NULL);
    }
    if (rc != OK)
        clear_index(index);
    return rc;
}

// Проверяет наличие слова и учитывает число сравнений.
static int contains(const index_t *index, const char *word, size_t *comparisons)
{
    if (index->kind < HASH_CHAINS)
        return tree_find(index->root, word, comparisons) != NULL;
    return hash_find(&index->hash, word, comparisons) != 0;
}

// Вычисляет длительность замера в микросекундах.
static double elapsed(struct timespec start, struct timespec end)
{
    return (end.tv_sec - start.tv_sec) * 1e6 + (end.tv_nsec - start.tv_nsec) / 1e3;
}

// Печатает значение в процентах от базового варианта.
static void print_relative(double value, double baseline, int width)
{
    if (value > 0 && baseline > 0)
        printf(" %*.2f%%", width - 1, 100.0 * value / baseline);
    else
        printf(" %*s", width, "n/a");
}

// Замеряет серию поисков и проверяет число совпадений.
static int measure_search(const index_t *index, const key_t *keys, size_t count, result_t *result)
{
    size_t hits = 0;
    struct timespec start, end;
    result->comparisons = 0;
    if (clock_gettime(CLOCK_MONOTONIC, &start) != 0)
        return TIME_ERROR;

    for (size_t run = 0; run < SEARCH_ROUNDS; ++run)
        for (size_t i = 0; i < count; ++i)
            hits += contains(index, keys[i].word, &result->comparisons);

    if (clock_gettime(CLOCK_MONOTONIC, &end) != 0)
        return TIME_ERROR;
    result->time = elapsed(start, end);
    return hits == count / 2 * SEARCH_ROUNDS ? OK : BENCH_ERROR;
}

// Удаляет одно вхождение указанного слова из тестовой структуры.
static size_t remove_exact(index_t *index, const char *word, size_t *comparisons)
{
    if (index->kind < HASH_CHAINS)
        return tree_remove(&index->root, word, index->kind == AVL, 0, comparisons);
    return hash_remove(&index->hash, word, 0, comparisons);
}

// Замеряет удаление одинакового набора слов из заново построенных структур.
static int measure_delete(kind_t kind, const key_t *keys, size_t count, size_t capacity,
                          result_t *result)
{
    *result = (result_t){0};
    for (size_t run = 0; run < DELETE_ROUNDS; ++run)
    {
        index_t index;
        int rc = build_index(&index, kind, keys, count, capacity);
        if (rc != OK)
            return rc;

        size_t removed = 0;
        struct timespec start, end;
        if (clock_gettime(CLOCK_MONOTONIC, &start) == 0)
        {
            for (size_t i = 0; i < count / 4; ++i)
                removed += remove_exact(&index, keys[count - 1 - 4 * i].word, &result->comparisons);
            if (clock_gettime(CLOCK_MONOTONIC, &end) == 0)
                result->time += elapsed(start, end);
            else
                rc = TIME_ERROR;
        }
        else
            rc = TIME_ERROR;
        clear_index(&index);
        if (rc != OK)
            return rc;
        if (removed != count / 4)
            return BENCH_ERROR;
    }
    return OK;
}

// Удаляет из дерева все слова на букву a.
static size_t remove_prefix(index_t *index)
{
    size_t removed = 0;
    const node_t *node;
    while ((node = tree_find_prefix(index->root, "a", 1)))
        removed += tree_remove(&index->root, node->word, index->kind == AVL, 1, NULL);
    return removed;
}

// Замеряет массовое удаление по букве и печатает результат.
static int bench_prefix(kind_t kind, const key_t *keys, size_t count, size_t expected,
                        double *avl_time)
{
    double time = 0;
    for (size_t run = 0; run < DELETE_ROUNDS; ++run)
    {
        index_t index;
        int rc = build_index(&index, kind, keys, count, 0);
        if (rc != OK)
            return rc;

        struct timespec start, end;
        size_t actual = 0;
        if (clock_gettime(CLOCK_MONOTONIC, &start) == 0)
        {
            actual = remove_prefix(&index);
            if (clock_gettime(CLOCK_MONOTONIC, &end) == 0)
                time += elapsed(start, end);
            else
                rc = TIME_ERROR;
        }
        else
            rc = TIME_ERROR;
        clear_index(&index);
        if (rc != OK)
            return rc;
        if (actual != expected)
            return BENCH_ERROR;
    }

    double average = time / DELETE_ROUNDS;
    if (kind == AVL)
        *avl_time = average;
    printf("%6zu  %-6s %8zu %12.3f", count, names[kind], expected, average);
    print_relative(average, *avl_time, 10);
    putchar('\n');
    return OK;
}

// Считает высоту дерева в рёбрах.
static int tree_height(const node_t *root)
{
    if (!root)
        return -1;
    int left = tree_height(root->left);
    int right = tree_height(root->right);
    return 1 + (left > right ? left : right);
}

// Замеряет поиск и удаление в одной структуре и печатает результат.
static int bench_index(kind_t kind, const key_t *keys, const key_t *queries, size_t count,
                       size_t capacity, index_metrics_t *avl_metrics)
{
    index_t index;
    int rc = build_index(&index, kind, keys, count, capacity);
    if (rc != OK)
        return rc;
    size_t memory = kind < HASH_CHAINS ? tree_memory(index.root) : hash_memory(&index.hash);
    size_t collisions = index.hash.collisions;
    int height = tree_height(index.root);
    double load = index.hash.capacity ? 100.0 * index.hash.size / index.hash.capacity : 0.0;

    result_t search, deletion;
    rc = measure_search(&index, queries, 2 * count, &search);
    clear_index(&index);
    if (rc == OK)
        rc = measure_delete(kind, keys, count, capacity, &deletion);
    if (rc != OK)
        return rc;

    double searches = 2.0 * count * SEARCH_ROUNDS;
    double deletions = (double)(count / 4) * DELETE_ROUNDS;
    index_metrics_t metrics = {search.time / searches, deletion.time / deletions, memory};
    if (kind == AVL)
        *avl_metrics = metrics;
    printf("%6zu | %-6s |", count, names[kind]);
    if (kind < HASH_CHAINS)
        printf(" %6d %6s %10s", height, "-", "-");
    else
        printf(" %6s %6zu %9.2f%%", "-", capacity, load);
    printf(" %10zu | %7.3f", collisions, metrics.search);
    print_relative(metrics.search, avl_metrics->search, 8);
    printf(" %7.2f | %7.3f", search.comparisons / searches, metrics.deletion);
    print_relative(metrics.deletion, avl_metrics->deletion, 8);
    printf(" %7.2f | %10zu", deletion.comparisons / deletions, memory);
    print_relative((double)memory, (double)avl_metrics->memory, 10);
    putchar('\n');
    return OK;
}

// Измеряет стоимость перестройки и повторяет те же запросы после неё.
static int bench_rebuild(const key_t *keys, const key_t *queries, size_t count, kind_t kind,
                         double *chains_time)
{
    size_t before_capacity = count + count / 4 + 1;
    size_t after_capacity = 4 * count + 1;
    index_t before, after = {.kind = kind};
    int rc = build_index(&before, kind, keys, count, before_capacity);
    if (rc != OK)
        return rc;

    result_t old_result, new_result;
    rc = measure_search(&before, queries, 2 * count, &old_result);
    struct timespec start, end;
    double rebuild_time = 0;
    if (rc == OK)
    {
        if (clock_gettime(CLOCK_MONOTONIC, &start) != 0)
            rc = TIME_ERROR;
        else
        {
            rc = hash_rebuild(&before.hash, &after.hash, after_capacity, before.hash.function);
            if (rc == OK && clock_gettime(CLOCK_MONOTONIC, &end) != 0)
                rc = TIME_ERROR;
            if (rc == OK)
                rebuild_time = elapsed(start, end);
        }
    }

    if (rc == OK)
        rc = measure_search(&after, queries, 2 * count, &new_result);
    if (rc == OK)
    {
        double searches = 2.0 * count * SEARCH_ROUNDS;
        if (kind == HASH_CHAINS)
            *chains_time = rebuild_time;
        printf("%6zu | %-6s | %5zu->%-5zu %6zu->%-6zu %7zu->%-7zu | %5.3f->%-5.3f",
               count, names[kind], before_capacity, after_capacity, before.hash.collisions,
               after.hash.collisions, hash_memory(&before.hash), hash_memory(&after.hash),
               old_result.time / searches, new_result.time / searches);
        print_relative(new_result.time, old_result.time, 8);
        printf(" %5.2f->%-5.2f | %9.3f", old_result.comparisons / searches,
               new_result.comparisons / searches, rebuild_time);
        print_relative(rebuild_time, *chains_time, 8);
        putchar('\n');
    }
    clear_index(&before);
    clear_index(&after);
    return rc;
}

// Готовит данные и запускает выбранный эксперимент.
static int bench_dataset(size_t count, int experiment, uint32_t seed)
{
    key_t *data = malloc(3 * count * sizeof(*data));
    if (!data)
        return MEMORY_ERROR;
    key_t *queries = data + count;
    make_keys(data, count, seed);
    size_t prefixes = 0;
    for (size_t i = 0; i < count; ++i)
    {
        queries[2 * i] = data[i];
        queries[2 * i + 1] = data[i];
        queries[2 * i + 1].word[4] = 'z';
        prefixes += data[i].word[0] == 'a';
    }

    int rc = OK;
    if (experiment == 0)
    {
        index_metrics_t avl_metrics = {0};
        rc = bench_index(AVL, data, queries, count, 0, &avl_metrics);
        if (rc == OK)
            rc = bench_index(BST, data, queries, count, 0, &avl_metrics);
        const size_t capacities[] = {count + count / 4 + 1, 2 * count + 1, 4 * count + 1};
        for (size_t i = 0; i < sizeof(capacities) / sizeof(capacities[0]) && rc == OK; ++i)
            for (kind_t kind = HASH_CHAINS; kind <= HASH_LINEAR && rc == OK; ++kind)
                rc = bench_index(kind, data, queries, count, capacities[i], &avl_metrics);
    }
    else if (experiment == 1)
    {
        double avl_time = 0;
        rc = bench_prefix(AVL, data, count, prefixes, &avl_time);
        if (rc == OK)
            rc = bench_prefix(BST, data, count, prefixes, &avl_time);
    }
    else
    {
        double chains_time = 0;
        for (kind_t kind = HASH_CHAINS; kind <= HASH_LINEAR && rc == OK; ++kind)
            rc = bench_rebuild(data, queries, count, kind, &chains_time);
    }
    free(data);
    return rc;
}

// Запускает все серии замеров.
int main(void)
{
    struct timespec started;
    if (clock_gettime(CLOCK_REALTIME, &started) != 0)
    {
        print_error(TIME_ERROR);
        return TIME_ERROR;
    }
    uint32_t seed = (uint32_t)((uint64_t)started.tv_sec * UINT64_C(1000000000) +
                               (uint64_t)started.tv_nsec);

    const size_t sizes[] = {100, 1000, 10000};
    puts("1. Поиск и удаление одного слова (АВЛ = 100% при том же n)");
    puts("Время в мкс, высота в рёбрах. Половина поисков успешна. Хеш-функция полиномиальная (основание 31).");
    printf("%6s | %-6s | %6s %6s %10s %10s | %7s %8s %7s | %7s %8s %7s | %10s %10s\n",
           "n", "index", "height", "slots", "load, %", "collisions", "search", "%",
           "cmp", "delete", "%", "cmp", "bytes", "memory, %");

    int rc = OK;
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]) && rc == OK; ++i)
    {
        rc = bench_dataset(sizes[i], 0, seed);
        putchar('\n');
    }

    if (rc == OK)
    {
        puts("2. Удаление всех слов на a из дерева (время на весь набор, АВЛ = 100%)");
        printf("%6s  %-6s %8s %12s %10s\n", "n", "tree", "removed", "time, us", "time, %");
        for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]) && rc == OK; ++i)
            rc = bench_dataset(sizes[i], 1, seed);
    }
    if (rc == OK)
    {
        puts("\n3. Поиск до и после перестройки, время переноса");
        puts("Время в мкс. 100% — поиск до перестройки и перенос в цепочках.");
        printf("%6s | %-6s | %12s %14s %16s | %12s %8s %12s | %9s %8s\n",
               "n", "index", "slots", "collisions", "bytes", "search", "%", "cmp", "rebuild", "%");
        for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]) && rc == OK; ++i)
        {
            if (i > 0)
                puts("-------+--------+----------------------------------------------+"
                     "------------------------------------+-------------------");
            rc = bench_dataset(sizes[i], 2, seed);
        }
    }
    if (rc != OK)
        print_error(rc);
    return rc;
}
