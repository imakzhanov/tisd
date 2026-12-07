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
} operation_times_t;

static const char *names[] = {"BST", "AVL", "chains", "linear"};

// Генерирует тестовые слова и перемешивает их в воспроизводимом порядке.
static void make_keys(key_t *keys, size_t count)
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

    uint32_t state = 42;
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
        rc = hash_init(&index->hash, capacity, kind == HASH_CHAINS ? CHAINS : LINEAR, BYTE_SUM);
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

// Печатает время в процентах от времени базового варианта.
static void print_relative_time(double time, double baseline)
{
    if (time > 0 && baseline > 0)
        printf(" %9.2f%%", 100.0 * time / baseline);
    else
        printf(" %10s", "n/a");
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
    print_relative_time(average, *avl_time);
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
                       size_t capacity, operation_times_t *avl_times)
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
    operation_times_t times = {search.time / searches, deletion.time / deletions};
    if (kind == AVL)
        *avl_times = times;
    printf("%6zu  %-14s", count, names[kind]);
    if (kind < HASH_CHAINS)
        printf(" %6d %6s", height, "-");
    else
        printf(" %6s %6zu", "-", capacity);
    printf(" %10zu %10.3f", collisions, times.search);
    print_relative_time(times.search, avl_times->search);
    printf(" %10.2f %10.3f", search.comparisons / searches, times.deletion);
    print_relative_time(times.deletion, avl_times->deletion);
    printf(" %10.2f %10zu", deletion.comparisons / deletions, memory);
    if (kind < HASH_CHAINS)
        printf(" %10s\n", "-");
    else
        printf(" %9.2f%%\n", load);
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
            rc = hash_rebuild(&before.hash, &after.hash, after_capacity, WEIGHTED_SUM);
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
        printf("%s: ячеек %zu -> %zu, коллизий %zu -> %zu, память %zu -> %zu Б, "
               "сравнений %.2f -> %.2f, поиск %.3f -> %.3f мкс, перенос %.3f мкс.\n",
               names[kind], before_capacity, after_capacity, before.hash.collisions,
               after.hash.collisions, hash_memory(&before.hash), hash_memory(&after.hash),
               old_result.comparisons / searches, new_result.comparisons / searches,
               old_result.time / searches, new_result.time / searches, rebuild_time);
        printf("  Поиск после перестройки:");
        print_relative_time(new_result.time, old_result.time);
        printf("   Перенос:");
        print_relative_time(rebuild_time, *chains_time);
        putchar('\n');
    }
    clear_index(&before);
    clear_index(&after);
    return rc;
}

// Готовит данные и запускает выбранный эксперимент.
static int bench_dataset(size_t count, int experiment)
{
    key_t *data = malloc(3 * count * sizeof(*data));
    if (!data)
        return MEMORY_ERROR;
    key_t *queries = data + count;
    make_keys(data, count);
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
        operation_times_t avl_times = {0};
        rc = bench_index(AVL, data, queries, count, 0, &avl_times);
        if (rc == OK)
            rc = bench_index(BST, data, queries, count, 0, &avl_times);
        const size_t capacities[] = {count + count / 4 + 1, 2 * count + 1, 4 * count + 1};
        for (size_t i = 0; i < sizeof(capacities) / sizeof(capacities[0]) && rc == OK; ++i)
            for (kind_t kind = HASH_CHAINS; kind <= HASH_LINEAR && rc == OK; ++kind)
                rc = bench_index(kind, data, queries, count, capacities[i], &avl_times);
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
    const size_t sizes[] = {128, 512, 2048};
    puts("Поиск: половина запросов успешна. Удаление: каждый четвёртый ключ в обратном порядке вставки.");
    puts("Время одной операции в мкс. Коллизии подсчитаны при построении таблицы.");
    puts("Время построения исключено. Память хранения без служебных расходов malloc.");
    puts("Относительное время: АВЛ для того же n и операции = 100%. Меньше — быстрее.");
    puts("Высота дерева в рёбрах. Заполнение таблицы — число различных слов на 100 корзин или ячеек.");
    printf("%6s  %-14s %6s %6s %10s %10s %10s %10s %10s %10s %10s %10s %10s\n",
           "n", "index", "height", "slots", "collisions", "search, us", "search, %", "comp.",
           "delete, us", "delete, %", "comp.", "bytes", "load, %");

    int rc = OK;
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]) && rc == OK; ++i)
    {
        rc = bench_dataset(sizes[i], 0);
        putchar('\n');
    }

    if (rc == OK)
    {
        puts("Массовое удаление по букве a (АВЛ для того же n = 100%)");
        printf("%6s  %-6s %8s %12s %10s\n", "n", "tree", "removed", "time, us", "time, %");
        for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]) && rc == OK; ++i)
            rc = bench_dataset(sizes[i], 1);
    }
    if (rc == OK)
    {
        puts("\nПерестройка таблиц на 2048 ключах: увеличение размера и переход на взвешенную сумму байтов");
        puts("Поиск до перестройки = 100% для каждой таблицы. Время переноса в цепочках = 100%.");
        rc = bench_dataset(2048, 2);
    }
    if (rc != OK)
        print_error(rc);
    return rc;
}
