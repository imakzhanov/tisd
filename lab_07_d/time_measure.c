#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "catalog.h"
#include "dictionary.h"
#include "hash.h"
#include "return_codes.h"
#include "time_measure.h"

enum { RUNS = 60, WARMUP_RUNS = 12, PASSES = 8, EXTRA = 100, FILE_QUERIES = 64, SHUFFLE_SEED = 7421 };
enum { TREE_SCENARIO_WORDS = 1024 };
static const size_t benchmark_sizes[] = {64, 256, TREE_SCENARIO_WORDS};
enum { SIZE_COUNT = sizeof(benchmark_sizes) / sizeof(benchmark_sizes[0]) };
typedef char bench_word[16];
typedef struct
{
    bench_word *keys, *absent, extra[EXTRA];
    size_t *order, n;
} dataset;

static void free_data(dataset *d)
{
    free(d->keys);
    free(d->absent);
    free(d->order);
}

static int allocate_data(dataset *d, size_t n)
{
    d->keys = calloc(n, sizeof(*d->keys));
    d->absent = calloc(n, sizeof(*d->absent));
    d->order = calloc(n, sizeof(*d->order));
    if (d->keys && d->absent && d->order)
        return SUCCESS;
    free_data(d);
    return ERROR_ALLOC_MEMORY;
}

typedef enum { BST, AVL, CHAINS, QUAD, LINEAR } structure;
static const char *const names[] = {"BST", "AVL", "Chains", "Probes", "Linear"};
typedef struct
{
    structure kind;
    node_t *root;
    hash_table table;
} index_t;

typedef struct
{
    double build, hit, miss, add, del, full, hit_cmp, miss_cmp, rehash, height;
    size_t bytes, collisions, capacity;
} result;

double now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e6 + ts.tv_nsec / 1e3;
}

static void shuffle_data(dataset *d, uint32_t seed)
{
    size_t n = d->n;
    for (size_t i = 0; i < n; i++)
        d->order[i] = i;
    for (size_t i = 0; i < EXTRA; i++)
        snprintf(d->extra[i], sizeof(bench_word), "w%06u", (unsigned)(((n + i) * 3571 + 7919) % 1000000));
    uint32_t state = seed;
    for (size_t i = n - 1; i; i--)
    {
        state = 1664525u * state + 1013904223u;
        size_t j = (state >> 8) % (i + 1);
        size_t tmp = d->order[i];
        d->order[i] = d->order[j];
        d->order[j] = tmp;
    }
    for (size_t i = EXTRA - 1; i; i--)
    {
        state = 1664525u * state + 1013904223u;
        size_t j = (state >> 8) % (i + 1);
        bench_word tmp;
        memcpy(tmp, d->extra[i], sizeof(tmp));
        memcpy(d->extra[i], d->extra[j], sizeof(tmp));
        memcpy(d->extra[j], tmp, sizeof(tmp));
    }
}

static void set_right_edge_keys(dataset *d)
{
    // Every initial key starts with 'w', so these grow only the right edge.
    for (unsigned i = 0; i < EXTRA; i++)
        snprintf(d->extra[i], sizeof(d->extra[i]), "x%06u", i);
}

static void make_data(dataset *d, size_t n, uint32_t seed)
{
    d->n = n;
    for (size_t i = 0; i < n; i++)
    {
        unsigned code = (unsigned)((i * 3571 + 7919) % 1000000);
        snprintf(d->keys[i], sizeof(bench_word), "w%06u", code);
        snprintf(d->absent[i], sizeof(bench_word), "w%06ux", code);
    }
    shuffle_data(d, seed);
}

static void prepare_branch_pairs(dataset *d, uint32_t seed)
{
    d->n = TREE_SCENARIO_WORDS;
    for (unsigned i = 0; i < TREE_SCENARIO_WORDS; i++)
    {
        snprintf(d->keys[i], sizeof(d->keys[i]), "w%06u", 4 * i);
        snprintf(d->absent[i], sizeof(d->absent[i]), "w%06ux", 4 * i);
    }
    // Insert level by level, starting at the median, then add the largest key.
    size_t pos = 0;
    for (size_t step = TREE_SCENARIO_WORDS / 2; step; step /= 2)
        for (size_t i = step - 1; i < d->n - 1; i += 2 * step)
            d->order[pos++] = i;
    d->order[pos] = d->n - 1;

    // Add a zigzag of two nodes at a different leaf each time, alternating halves.
    // Exclude the last leaf of the complete tree, which already has a child.
    for (unsigned pair = 0; pair < EXTRA / 2; pair++)
    {
        const unsigned leaves_per_half = TREE_SCENARIO_WORDS / 4;
        unsigned leaf = 8 * ((73 * (pair / 2) + 19 * seed) % (leaves_per_half - 1));
        if (pair % 2)
            leaf += 8 * leaves_per_half;
        unsigned farther = pair % 2 ? leaf - 2 : leaf + 2;
        unsigned closer = pair % 2 ? leaf - 1 : leaf + 1;
        snprintf(d->extra[2 * pair], sizeof(d->extra[0]), "w%06u", farther);
        snprintf(d->extra[2 * pair + 1], sizeof(d->extra[0]), "w%06u", closer);
    }
}

static int read_benchmark_words(dataset *d, size_t expected)
{
    FILE *file = tmpfile();
    if (!file)
        return ERROR_NO_FILE;
    make_data(d, expected, SHUFFLE_SEED);
    int rc = SUCCESS;
    for (size_t i = 0; rc == SUCCESS && i < expected; i++)
        if (fprintf(file, "%s\n", d->keys[i]) < 0)
            rc = ERROR_DATA;
    if (rc == SUCCESS && fseek(file, 0, SEEK_SET))
        rc = ERROR_DATA;

    d->n = 0;
    char word[WORD_MAX + 1];
    while (rc == SUCCESS && (rc = word_read(file, word)) == SUCCESS)
    {
        if (d->n == expected || strlen(word) + 2 > sizeof(bench_word))
        {
            rc = ERROR_DATA;
            break;
        }
        strcpy(d->keys[d->n], word);
        snprintf(d->absent[d->n], sizeof(bench_word), "%sx", word);
        d->n++;
    }
    if (fclose(file))
        return ERROR_DATA;
    return rc == END_OF_FILE && d->n == expected ? SUCCESS : ERROR_DATA;
}

static int add(index_t *index, const char *word, size_t *cmp)
{
    if (index->kind == BST)
        return tree_add(&index->root, word);
    if (index->kind == AVL)
        return avl_add(&index->root, word);
    return hash_add(&index->table, word, cmp);
}

static int search_batch(const index_t *index, const dataset *d, int hits, double *avg_cmp)
{
    size_t total = 0, found = 0;
    for (size_t pass = 0; pass < PASSES; pass++)
        for (size_t i = 0; i < d->n; i++)
        {
            size_t k = d->order[i], cmp;
            const char *key = hits ? d->keys[k] : d->absent[k];
            if (index->kind < CHAINS)
                found += tree_find(index->root, key, &cmp) != NULL;
            else
                found += hash_find(&index->table, key, &cmp) != 0;
            total += cmp;
        }
    *avg_cmp = (double)total / (PASSES * d->n);
    return found == (hits ? PASSES * d->n : 0) ? SUCCESS : ERROR_DATA;
}

static size_t memory(const index_t *index)
{
    if (index->kind >= CHAINS)
        return hash_bytes(&index->table);
    size_t bytes = sizeof(index->root);
    const node_t *node = index->root;
    size_t width = sizeof(node->word) + sizeof(node->quantity) + sizeof(node->parent)
        + sizeof(node->left) + sizeof(node->right);
    if (index->kind == AVL)
        width += sizeof(avl_height(node));
    for (const node_t *p = tree_first(index->root); p; p = tree_next(p))
        bytes += width + strlen(p->word) + 1;
    return bytes;
}

static size_t tree_height(const node_t *node)
{
    size_t height = 0, depth = node ? 1 : 0;
    while (node)
    {
        if (depth > height)
            height = depth;
        if (node->left || node->right)
        {
            node = node->left ? node->left : node->right;
            depth++;
        }
        else
        {
            while (node->parent && (node->parent->right == node || !node->parent->right))
            {
                node = node->parent;
                depth--;
            }
            node = node->parent ? node->parent->right : NULL;
        }
    }
    return height;
}

static int build_index(index_t *index, const dataset *d, size_t capacity, hash_function function)
{
    int rc = SUCCESS;
    if (index->kind >= CHAINS)
    {
        const hash_method methods[] = {HASH_CHAINS, HASH_QUADRATIC, HASH_LINEAR};
        rc = hash_init(&index->table, capacity, methods[index->kind - CHAINS], function);
    }
    size_t cmp;
    for (size_t i = 0; rc == SUCCESS && i < d->n; i++)
        rc = add(index, d->keys[d->order[i]], &cmp);
    return rc;
}

static int measure_lookups(const index_t *index, const dataset *d, result *r)
{
    for (int hits = 1; hits >= 0; hits--)
    {
        double comparisons;
        double start = now_us();
        int rc = search_batch(index, d, hits, &comparisons);
        double ns = (now_us() - start) * 1000 / (PASSES * d->n);
        if (rc != SUCCESS)
            return rc;
        if (hits)
        {
            r->hit += ns;
            r->hit_cmp = comparisons;
        }
        else
        {
            r->miss += ns;
            r->miss_cmp = comparisons;
        }
    }
    return SUCCESS;
}

static int measure_once(const dataset *d, const dataset *queries, structure kind, size_t m, result *r)
{
    *r = (result){0};
    index_t index = { .kind = kind };
    size_t cmp;
    double start = now_us();
    int rc = build_index(&index, d, m, HASH_DIVISION);
    double build = now_us() - start;
    r->build += build;
    r->bytes = memory(&index);
    if (kind < CHAINS)
        r->height = (double)tree_height(index.root);
    double operation_start = now_us();
    if (rc == SUCCESS)
        rc = measure_lookups(&index, queries, r);
    start = now_us();
    for (size_t i = 0; rc == SUCCESS && i < EXTRA; i++)
        rc = add(&index, d->extra[i], &cmp);
    r->add = now_us() - start;
    start = now_us();
    for (size_t i = 0; rc == SUCCESS && i < EXTRA; i++)
    {
        if (kind == BST)
            rc = tree_del(&index.root, d->extra[i]);
        else if (kind == AVL)
            rc = avl_del(&index.root, d->extra[i]);
        else
            hash_remove(&index.table, d->extra[i], 0);
    }
    r->del = now_us() - start;
    tree_clear(index.root);
    hash_clear(&index.table);
    r->full += build + (now_us() - operation_start);
    if (rc != SUCCESS)
        return rc;
    return SUCCESS;
}

static int file_baseline(const dataset *d)
{
    FILE *file = tmpfile();
    if (!file)
        return ERROR_NO_FILE;
    int rc = SUCCESS;
    for (size_t i = 0; i < d->n; i++)
        if (fprintf(file, "%s\n", d->keys[d->order[i]]) < 0)
            rc = ERROR_DATA;
    if (fflush(file))
        rc = ERROR_DATA;
    size_t query_order[FILE_QUERIES];
    uint32_t state = SHUFFLE_SEED;
    for (size_t i = 0; i < FILE_QUERIES; i++)
        query_order[i] = i;
    for (size_t i = FILE_QUERIES - 1; i; i--)
    {
        state = 1664525u * state + 1013904223u;
        size_t j = (state >> 8) % (i + 1);
        size_t tmp = query_order[i];
        query_order[i] = query_order[j];
        query_order[j] = tmp;
    }
    double times[2] = {0};
    size_t totals[2] = {0};
    for (int hits = 0; hits <= 1 && rc == SUCCESS; hits++)
    {
        double start = 0;
        const size_t warmup = WARMUP_RUNS * FILE_QUERIES;
        for (size_t i = 0; i < warmup + RUNS * FILE_QUERIES; i++)
        {
            if (i == warmup)
                start = now_us();
            size_t k = d->order[query_order[i % FILE_QUERIES] * (d->n - 1) / (FILE_QUERIES - 1)];
            rewind(file);
            size_t cmp;
            int found = file_search(file, hits ? d->keys[k] : d->absent[k], &cmp);
            if (found != (hits ? SUCCESS : ERROR_NO_DATA))
            {
                rc = ERROR_DATA;
                break;
            }
            if (i >= warmup)
                totals[hits] += cmp;
        }
        times[hits] = (now_us() - start) * 1000 / (RUNS * FILE_QUERIES);
    }
    if (rc == SUCCESS)
        printf("| %5zu | %10.2f | %10.2f | %8.2f | %8.2f |\n", d->n, times[1], times[0],
            (double)totals[1] / (RUNS * FILE_QUERIES), (double)totals[0] / (RUNS * FILE_QUERIES));
    fclose(file);
    return rc;
}

typedef enum { SHUFFLED, RIGHT_EDGE, BRANCH_PAIRS } input_order;
static const char *const order_names[] = {"shuffle", "right", "pairs"};

static void print_indexes(size_t n, const size_t capacities[2], const result rows[4],
    result tree_rows[BRANCH_PAIRS + 1][2])
{
    const char *search_rule = "+---------+--------+----------+----------+---------+----------+-------+--------+";
    printf("\nПоиск в деревьях и хеш-таблицах. Число слов в файле: %zu.\n", n);
    printf("Начальные размеры: цепочки %zu, пробы %zu.\n", capacities[0], capacities[1]);
    puts("Высота дерева измеряется в уровнях от корня до самого дальнего листа.");
    puts(search_rule);
    puts("| Order   | Index  |   Hit ns |  Miss ns | Hit cmp | Miss cmp | Bytes | Height |");
    puts(search_rule);
    for (structure k = BST; k <= QUAD; k++)
    {
        const result *r = &rows[k];
        char height[16] = "-";
        if (k < CHAINS)
            snprintf(height, sizeof(height), "%.2f", r->height);
        printf("| %-7s | %-6s | %8.2f | %8.2f | %7.2f | %8.2f | %5zu | %6s |\n",
            "shuffle", names[k], r->hit, r->miss, r->hit_cmp, r->miss_cmp, r->bytes, height);
    }
    puts(search_rule);

    const char *cost_rule = "+---------+--------+-----------+----------+----------+------------+";
    printf("\nПостроение, вставка и удаление. Исходное число слов: %zu.\n", n);
    printf("Время вставки и удаления приведено за пачку из %d ключей.\n", EXTRA);
    if (tree_rows)
    {
        puts("Для строк right исходные слова перемешаны. Дополнительные ключи больше исходных, вставка и удаление идут по возрастанию.");
        puts("Для строк pairs исходное дерево построено по уровням. Пары новых ключей поочерёдно идут под разные листья слева и справа.");
    }
    puts(cost_rule);
    puts("| Order   | Index  |  Build us |   Add us |   Del us |    Full us |");
    puts(cost_rule);
    for (structure k = BST; k <= QUAD; k++)
    {
        const result *r = &rows[k];
        printf("| %-7s | %-6s | %9.2f | %8.2f | %8.2f | %10.2f |\n",
            "shuffle", names[k], r->build, r->add, r->del, r->full);
    }
    if (tree_rows)
        for (input_order order = RIGHT_EDGE; order <= BRANCH_PAIRS; order++)
        {
            for (structure k = BST; k <= AVL; k++)
            {
                const result *r = &tree_rows[order][k];
                printf("| %-7s | %-6s | %9.2f | %8.2f | %8.2f | %10.2f |\n",
                    order_names[order], names[k], r->build, r->add, r->del, r->full);
            }
        }
    puts(cost_rule);
}

static int measure_index_series(dataset *data, structure kind, size_t capacity, input_order order, result *r)
{
    for (size_t run = 0; run < WARMUP_RUNS + RUNS; run++)
    {
        uint32_t seed = SHUFFLE_SEED + (uint32_t)run;
        shuffle_data(data, seed);
        dataset queries = *data;
        size_t shuffled_order[TREE_SCENARIO_WORDS];
        if (order == BRANCH_PAIRS)
        {
            memcpy(shuffled_order, data->order, data->n * sizeof(shuffled_order[0]));
            queries.order = shuffled_order;
            prepare_branch_pairs(data, seed);
        }
        else if (order == RIGHT_EDGE)
            set_right_edge_keys(data);

        result sample;
        int rc = measure_once(data, &queries, kind, capacity, &sample);
        if (rc != SUCCESS)
            return rc;
        if (run < WARMUP_RUNS)
            continue;
        r->build += sample.build / RUNS;
        r->hit += sample.hit / RUNS;
        r->miss += sample.miss / RUNS;
        r->hit_cmp += sample.hit_cmp / RUNS;
        r->miss_cmp += sample.miss_cmp / RUNS;
        r->add += sample.add / RUNS;
        r->del += sample.del / RUNS;
        r->full += sample.full / RUNS;
        r->height += sample.height / RUNS;
        r->bytes = sample.bytes;
    }
    return SUCCESS;
}

static int compare_indexes(dataset *data)
{
    for (size_t i = 0; i < SIZE_COUNT; i++)
    {
        int rc = read_benchmark_words(data, benchmark_sizes[i]);
        if (rc != SUCCESS)
            return rc;
        size_t capacities[2];
        rc = catalog_initial_capacities(data->n, capacities);
        if (rc != SUCCESS)
            return rc;
        result rows[4] = {0}, tree_rows[BRANCH_PAIRS + 1][2] = {0};
        for (structure k = BST; k <= QUAD; k++)
        {
            size_t capacity = k >= CHAINS ? capacities[k - CHAINS] : 0;
            rc = measure_index_series(data, k, capacity, SHUFFLED, &rows[k]);
            if (rc != SUCCESS)
                return rc;
        }
        if (data->n == TREE_SCENARIO_WORDS)
            for (input_order order = RIGHT_EDGE; order <= BRANCH_PAIRS; order++)
                for (structure k = BST; k <= AVL; k++)
                {
                    rc = measure_index_series(data, k, 0, order, &tree_rows[order][k]);
                    if (rc != SUCCESS)
                        return rc;
                }
        print_indexes(data->n, capacities, rows, data->n == TREE_SCENARIO_WORDS ? tree_rows : NULL);
    }
    return SUCCESS;
}

static int measure_hash(const dataset *d, structure kind, size_t capacity, size_t target, result *r)
{
    for (size_t run = 0; run < WARMUP_RUNS + RUNS; run++)
    {
        index_t index = { .kind = kind };
        result sample = {0};
        int rc = build_index(&index, d, capacity, HASH_DIVISION);
        if (target && rc == SUCCESS)
        {
            double start = now_us();
            rc = hash_rebuild(&index.table, target, index.table.function);
            sample.rehash = now_us() - start;
        }
        if (rc == SUCCESS)
            rc = measure_lookups(&index, d, &sample);
        if (rc == SUCCESS && run >= WARMUP_RUNS)
        {
            r->hit += sample.hit / RUNS;
            r->miss += sample.miss / RUNS;
            r->rehash += sample.rehash / RUNS;
            r->hit_cmp = sample.hit_cmp;
            r->miss_cmp = sample.miss_cmp;
            if (run == WARMUP_RUNS)
            {
                r->capacity = index.table.capacity;
                r->bytes = hash_bytes(&index.table);
                r->collisions = hash_placement_collisions(&index.table);
            }
        }
        hash_clear(&index.table);
        if (rc != SUCCESS)
            return rc;
    }
    return SUCCESS;
}

static int compare_hashes(const dataset *data)
{
    const size_t sizes[] = {271, 383, 787};
    const size_t target = hash_probe_capacity(2 * sizes[0] + 1);
    if (!target)
        return ERROR_SIZE;
    const char *rule = "+-------+--------+-----+-------+------------+---------+----------+---------+---------+-----------+";
    printf("\nВлияние размера и перестройки. Число слов: %zu.\n", data->n);
    printf("Строки after показывают перенос ключей из %zu в %zu ячеек.\n", sizes[0], target);
    puts("Коллизия засчитывается, если начальная ячейка ключа уже занята.");
    puts(rule);
    puts("| Stage | Method |   M | Bytes | Collisions | Hit cmp | Miss cmp |  Hit ns | Miss ns | Rehash us |");
    puts(rule);
    for (structure k = CHAINS; k <= QUAD; k++)
        for (size_t i = 0; i <= sizeof(sizes) / sizeof(sizes[0]); i++)
        {
            int after = i == sizeof(sizes) / sizeof(sizes[0]);
            result r = {0};
            int rc = measure_hash(data, k, after ? sizes[0] : sizes[i], after ? target : 0, &r);
            if (rc != SUCCESS)
                return rc;
            printf("| %-5s | %-6s | %3zu | %5zu | %10zu | %7.2f | %8.2f | %7.2f | %7.2f | %9.2f |\n",
                after ? "after" : "base", names[k], r.capacity, r.bytes, r.collisions,
                r.hit_cmp, r.miss_cmp, r.hit, r.miss, r.rehash);
        }
    puts(rule);

    rule = "+-----+--------+---------+----------+---------+---------+";
    printf("\nСравнение способов проб. Число слов: %zu.\n", data->n);
    puts(rule);
    puts("|   M | Method | Hit cmp | Miss cmp |  Hit ns | Miss ns |");
    puts(rule);
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++)
        for (structure k = QUAD; k <= LINEAR; k++)
        {
            result r = {0};
            int rc = measure_hash(data, k, sizes[i], 0, &r);
            if (rc != SUCCESS)
                return rc;
            if (r.capacity != sizes[i])
                return ERROR_DATA;
            printf("| %3zu | %-6s | %7.2f | %8.2f | %7.2f | %7.2f |\n",
                r.capacity, k == QUAD ? "Quad" : "Linear", r.hit_cmp, r.miss_cmp, r.hit, r.miss);
        }
    puts(rule);
    return SUCCESS;
}

static uint64_t balance_clock_ns(void)
{
    struct timespec ts;
#ifdef CLOCK_MONOTONIC_RAW
    clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
#else
    clock_gettime(CLOCK_MONOTONIC, &ts);
#endif
    return (uint64_t)ts.tv_sec * UINT64_C(1000000000) + (uint64_t)ts.tv_nsec;
}

static int measure_avl_balance(dataset *data)
{
    const char *rule = "+-------+----------+-------------+-----------+-----------+-----------+";
    puts("\nБалансировка АВЛ при вставке перемешанных ключей");
    puts("Таймер запускается при первом нарушении баланса и останавливается после исправления.");
    puts("В среднее входят только вставки с поворотами. Время чтения таймера входит в замер.");
    puts("Считаются проверенные предки на пути от нового узла и выполненные повороты.");
    puts("Двойной поворот считается как два одиночных.");
    puts(rule);
    puts("|     N | Inserts  | With rotate |   Mean ns | Ancestors | Rotations |");
    puts(rule);
    for (size_t i = 0; i < SIZE_COUNT + 2; i++)
    {
        input_order order = i < SIZE_COUNT ? SHUFFLED : i == SIZE_COUNT ? RIGHT_EDGE : BRANCH_PAIRS;
        size_t n = i < SIZE_COUNT ? benchmark_sizes[i] : TREE_SCENARIO_WORDS;
        size_t count = 0;
        double total_ns = 0;
        size_t ancestors = 0, rotations = 0;
        for (size_t run = 0; run < WARMUP_RUNS + RUNS; run++)
        {
            uint32_t seed = SHUFFLE_SEED + (uint32_t)run;
            if (order == BRANCH_PAIRS)
                prepare_branch_pairs(data, seed);
            else
            {
                make_data(data, n, seed);
                if (order == RIGHT_EDGE)
                    set_right_edge_keys(data);
            }
            index_t index = { .kind = AVL };
            int rc = build_index(&index, data, 0, HASH_DIVISION);
            for (size_t key = 0; rc == SUCCESS && key < EXTRA; key++)
            {
                avl_balance_sample sample;
                rc = avl_add_timed(&index.root, data->extra[key], balance_clock_ns, &sample);
                if (rc == SUCCESS && run >= WARMUP_RUNS && sample.rotations)
                {
                    count++;
                    total_ns += (double)sample.elapsed;
                    ancestors += sample.ancestors;
                    rotations += sample.rotations;
                }
            }
            tree_clear(index.root);
            if (rc != SUCCESS)
                return rc;
        }
        if (order != SHUFFLED)
        {
            if (order == RIGHT_EDGE)
                puts(rule);
            printf("%s при N = %zu: вставок с поворотами %zu из %d, всего одиночных поворотов %zu.\n",
                order == RIGHT_EDGE ? "Правый край" : "Пары в разных ветках",
                n, count, RUNS * EXTRA, rotations);
        }
        else if (count)
            printf("| %5zu | %8d | %11zu | %9.2f | %9.2f | %9.2f |\n",
                n, RUNS * EXTRA, count, total_ns / count, (double)ancestors / count,
                (double)rotations / count);
        else
            printf("| %5zu | %8d | %11zu | %9s | %9s | %9s |\n",
                n, RUNS * EXTRA, count, "-", "-", "-");
    }
    uint64_t total = 0;
    for (size_t i = 0; i < RUNS * EXTRA; i++)
    {
        uint64_t start = balance_clock_ns();
        total += balance_clock_ns() - start;
    }
    printf("Средний интервал между двумя чтениями таймера без балансировки: %.2f нс.\n",
        (double)total / (RUNS * EXTRA));
    return SUCCESS;
}

int run_measurements(void)
{
    dataset data;
    int rc = allocate_data(&data, benchmark_sizes[SIZE_COUNT - 1]);
    if (rc != SUCCESS)
        return rc;
    printf("Прогревочных повторов: %d. Измеряемых повторов: %d. Проходов по набору при поиске: %d.\n",
        WARMUP_RUNS, RUNS, PASSES);
    printf("Дополнительных ключей для вставки и удаления: %d. Начальное значение генератора: %d.\n",
        EXTRA, SHUFFLE_SEED);
    puts("Память рассчитана по размерам полей и строк без выравнивания.");
    rc = compare_indexes(&data);
    if (rc == SUCCESS)
    {
        make_data(&data, 256, SHUFFLE_SEED);
        rc = compare_hashes(&data);
    }
    if (rc == SUCCESS)
    {
        const char *rule = "+-------+------------+------------+----------+----------+";
        puts("\nПоследовательный поиск в файле");
        puts(rule);
        puts("|     N |     Hit ns |    Miss ns |  Hit cmp | Miss cmp |");
        puts(rule);
        for (size_t i = 0; i < SIZE_COUNT && rc == SUCCESS; i++)
        {
            make_data(&data, benchmark_sizes[i], SHUFFLE_SEED);
            rc = file_baseline(&data);
        }
        puts(rule);
    }
    if (rc == SUCCESS)
        rc = measure_avl_balance(&data);
    free_data(&data);
    return rc;
}
