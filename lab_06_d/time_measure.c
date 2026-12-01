#define _POSIX_C_SOURCE 200809L

#include <string.h>
#include <time.h>

#include "dictionary.h"
#include "return_codes.h"
#include "time_measure.h"

#define KEY_SIZE 16
#define QUERY_COUNT 64
#define SEARCH_RUNS 20
#define SORT_RUNS 10
#define OPERATIONS_RUNS 10
#define UPDATE_COUNT (QUERY_COUNT / 2)

typedef char word_key[KEY_SIZE];

typedef struct
{
    size_t height;
    size_t forks;
    size_t bytes;
} tree_stats;

typedef struct list_node
{
    char *word;
    size_t quantity;
    struct list_node *next;
} list_node;

typedef enum
{
    BUILD, SEARCH, INSERT, DELETE, WALK, CLEAR, PHASE_COUNT
} bench_phase;

typedef struct
{
    double time[PHASE_COUNT];
    double full;
    size_t comparisons;
} dictionary_timings;

double now_us(void)
{
    struct timespec ts = { 0, 0 };
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e6 + ts.tv_nsec / 1e3;
}

static int add_balanced(node_t **root, const word_key *keys, size_t begin, size_t end)
{
    if (begin == end)
        return SUCCESS;

    size_t mid = begin + (end - begin) / 2;
    int rc = tree_add(root, keys[mid]);
    if (rc == SUCCESS)
        rc = add_balanced(root, keys, begin, mid);
    if (rc == SUCCESS)
        rc = add_balanced(root, keys, mid + 1, end);
    return rc;
}

static tree_stats measure_shape(const node_t *root)
{
    if (!root)
        return (tree_stats){ 0, 0, 0 };

    tree_stats left = measure_shape(root->left);
    tree_stats right = measure_shape(root->right);
    return (tree_stats){
        1 + (left.height > right.height ? left.height : right.height),
        left.forks + right.forks + (root->left && root->right),
        left.bytes + right.bytes + sizeof(*root) + strlen(root->word) + 1
    };
}

static void make_queries(const word_key *keys, size_t n, word_key *absent,
    const char **query)
{
    for (size_t i = 0; i < UPDATE_COUNT; i++)
    {
        size_t index = i * (n - 1) / (UPDATE_COUNT - 1);
        snprintf(absent[i], sizeof(absent[i]), "w%06ua", (unsigned)index);
        query[2 * i] = keys[index];
        query[2 * i + 1] = absent[i];
    }
}

static int measure_search(const node_t *balanced, const node_t *chain, FILE *file,
    const word_key *keys, size_t n, size_t file_bytes)
{
    const node_t *trees[] = { balanced, chain };
    const char *names[] = { "BST balanced", "BST chain", "File scan" };
    double elapsed[3] = { 0 };
    size_t total[3] = { 0 };
    const char *query[QUERY_COUNT];
    word_key absent[UPDATE_COUNT];
    make_queries(keys, n, absent, query);

    for (int type = 0; type < 3; type++)
    {
        double start = now_us();
        for (int run = 0; run < SEARCH_RUNS; run++)
        {
            for (size_t q = 0; q < QUERY_COUNT; q++)
            {
                size_t count;
                int found;
                if (type < 2)
                    found = tree_find(trees[type], query[q], &count) != NULL;
                else
                {
                    if (fseek(file, 0, SEEK_SET) != 0)
                        return ERROR_DATA;
                    int rc = file_search(file, query[q], &count);
                    if (rc != SUCCESS && rc != ERROR_NO_DATA)
                        return rc;
                    found = rc == SUCCESS;
                }
                total[type] += count;
                if (found != (q % 2 == 0))
                    return ERROR_DATA;
            }
        }
        elapsed[type] = now_us() - start;
    }

    const double queries = SEARCH_RUNS * QUERY_COUNT;
    for (int type = 0; type < 2; type++)
    {
        tree_stats stats = measure_shape(trees[type]);
        printf("%6zu | %-12s | %7zu | %7zu | %11.3f | %11.2f | %10zu\n",
            n, names[type], stats.height, stats.forks, elapsed[type] / queries,
            total[type] / queries, stats.bytes + sizeof(node_t *));
    }
    printf("%6zu | %-12s | %7s | %7s | %11.3f | %11.2f | %10zu\n",
        n, names[2], "-", "-", elapsed[2] / queries, total[2] / queries, file_bytes);
    return SUCCESS;
}

static int compare_keys(const void *left, const void *right)
{
    return strcmp(left, right);
}

static int measure_sort(const word_key *input, word_key *work, size_t n, const char *order)
{
    double walk_time = 0, tree_time = 0;
    double sort_time = 0, array_time = 0;
    for (int run = 0; run < SORT_RUNS; run++)
    {
        node_t *root = NULL;
        int rc = SUCCESS;
        double start = now_us();
        for (size_t i = 0; i < n && rc == SUCCESS; i++)
            rc = tree_add(&root, input[i]);
        double walk_start = now_us();
        size_t count = 0;
        if (rc == SUCCESS)
            for (const node_t *node = tree_first(root); node; node = tree_next(node))
                strcpy(work[count++], node->word);
        double end = now_us();
        walk_time += end - walk_start;
        tree_time += end - start;
        tree_clear(root);
        if (rc != SUCCESS)
            return rc;
        if (count != n)
            return ERROR_DATA;
        for (size_t i = 1; i < n; i++)
            if (strcmp(work[i - 1], work[i]) >= 0)
                return ERROR_DATA;

        start = now_us();
        memcpy(work, input, n * sizeof(*work));
        double sort_start = now_us();
        qsort(work, n, sizeof(*work), compare_keys);
        end = now_us();
        sort_time += end - sort_start;
        array_time += end - start;
        for (size_t i = 1; i < n; i++)
            if (strcmp(work[i - 1], work[i]) >= 0)
                return ERROR_DATA;
    }

    printf("%6zu | %-8s | %11.3f | %11.3f | %11.3f | %12.3f | %11zu\n",
        n, order, walk_time / SORT_RUNS, tree_time / SORT_RUNS,
        sort_time / SORT_RUNS, array_time / SORT_RUNS, n * sizeof(*work));
    return SUCCESS;
}

static list_node **list_find_link(list_node **head, const char *word, size_t *comparisons)
{
    *comparisons = 0;
    while (*head)
    {
        (*comparisons)++;
        if (strcmp((*head)->word, word) == 0)
            break;
        head = &(*head)->next;
    }
    return head;
}

static int list_add(list_node **head, const char *word)
{
    size_t comparisons;
    list_node **link = list_find_link(head, word, &comparisons);
    if (*link)
    {
        (*link)->quantity++;
        return SUCCESS;
    }

    list_node *node = malloc(sizeof(*node));
    if (!node)
        return ERROR_ALLOC_MEMORY;
    node->word = strdup(word);
    if (!node->word)
    {
        free(node);
        return ERROR_ALLOC_MEMORY;
    }
    node->quantity = 1;
    node->next = NULL;
    *link = node;
    return SUCCESS;
}

static void list_del_link(list_node **link)
{
    list_node *node = *link;
    *link = node->next;
    free(node->word);
    free(node);
}

static void finish_phase(dictionary_timings *stats, bench_phase phase, double *start)
{
    double end = now_us();
    stats->time[phase] += end - *start;
    *start = end;
}

static int benchmark_tree(const word_key *input, size_t n, const char *const *query,
    dictionary_timings *stats)
{
    node_t *root = NULL;
    int rc = SUCCESS;
    double full_start = now_us();
    double start = full_start;
    for (size_t i = 0; i < n && rc == SUCCESS; i++)
        rc = tree_add(&root, input[i]);
    finish_phase(stats, BUILD, &start);

    for (size_t i = 0; i < QUERY_COUNT && rc == SUCCESS; i++)
    {
        size_t comparisons;
        const node_t *node = tree_find(root, query[i], &comparisons);
        if ((node != NULL) != (i % 2 == 0))
            rc = ERROR_DATA;
        stats->comparisons += comparisons;
    }
    finish_phase(stats, SEARCH, &start);

    for (size_t i = 1; i < QUERY_COUNT && rc == SUCCESS; i += 2)
        rc = tree_add(&root, query[i]);
    finish_phase(stats, INSERT, &start);

    for (size_t i = 1; i < QUERY_COUNT && rc == SUCCESS; i += 2)
        rc = tree_del(&root, query[i]);
    finish_phase(stats, DELETE, &start);

    size_t count = 0;
    for (const node_t *node = tree_first(root); node; node = tree_next(node))
        count += node->quantity;
    finish_phase(stats, WALK, &start);

    tree_clear(root);
    finish_phase(stats, CLEAR, &start);
    stats->full += start - full_start;
    return rc == SUCCESS && count != n ? ERROR_DATA : rc;
}

static int benchmark_list(const word_key *input, size_t n, const char *const *query,
    dictionary_timings *stats)
{
    list_node *head = NULL;
    int rc = SUCCESS;
    double full_start = now_us();
    double start = full_start;
    for (size_t i = 0; i < n && rc == SUCCESS; i++)
        rc = list_add(&head, input[i]);
    finish_phase(stats, BUILD, &start);

    for (size_t i = 0; i < QUERY_COUNT && rc == SUCCESS; i++)
    {
        size_t comparisons;
        list_node **link = list_find_link(&head, query[i], &comparisons);
        if ((*link != NULL) != (i % 2 == 0))
            rc = ERROR_DATA;
        stats->comparisons += comparisons;
    }
    finish_phase(stats, SEARCH, &start);

    for (size_t i = 1; i < QUERY_COUNT && rc == SUCCESS; i += 2)
        rc = list_add(&head, query[i]);
    finish_phase(stats, INSERT, &start);

    for (size_t i = 1; i < QUERY_COUNT && rc == SUCCESS; i += 2)
    {
        size_t comparisons;
        list_node **link = list_find_link(&head, query[i], &comparisons);
        if (*link)
            list_del_link(link);
        else
            rc = ERROR_DATA;
    }
    finish_phase(stats, DELETE, &start);

    size_t count = 0;
    for (const list_node *node = head; node; node = node->next)
        count += node->quantity;
    finish_phase(stats, WALK, &start);

    while (head)
        list_del_link(&head);
    finish_phase(stats, CLEAR, &start);
    stats->full += start - full_start;
    return rc == SUCCESS && count != n ? ERROR_DATA : rc;
}

static void print_operations(size_t n, const char *name, const dictionary_timings *stats,
    size_t bytes)
{
    printf("%5zu | %-4s | %9.3f | %6.3f | %6.3f | %6.3f | %6.3f | %7.3f | %9.3f | %8.2f | %7zu\n",
        n, name, stats->time[BUILD] / OPERATIONS_RUNS,
        stats->time[SEARCH] / (OPERATIONS_RUNS * QUERY_COUNT),
        stats->time[INSERT] / (OPERATIONS_RUNS * UPDATE_COUNT),
        stats->time[DELETE] / (OPERATIONS_RUNS * UPDATE_COUNT),
        stats->time[WALK] / OPERATIONS_RUNS, stats->time[CLEAR] / OPERATIONS_RUNS,
        stats->full / OPERATIONS_RUNS, (double)stats->comparisons / (OPERATIONS_RUNS * QUERY_COUNT),
        bytes);
}

static int measure_operations(const word_key *input, size_t n)
{
    word_key absent[UPDATE_COUNT];
    const char *query[QUERY_COUNT];
    make_queries(input, n, absent, query);
    dictionary_timings tree = { 0 }, list = { 0 };
    for (int run = 0; run < OPERATIONS_RUNS; run++)
    {
        int rc = benchmark_tree(input, n, query, &tree);
        if (rc == SUCCESS)
            rc = benchmark_list(input, n, query, &list);
        if (rc != SUCCESS)
            return rc;
    }
    size_t key_bytes = 0;
    for (size_t i = 0; i < n; i++)
        key_bytes += strlen(input[i]) + 1;
    print_operations(n, "BST", &tree, sizeof(node_t *) + n * sizeof(node_t) + key_bytes);
    print_operations(n, "List", &list, sizeof(list_node *) + n * sizeof(list_node) + key_bytes);
    return SUCCESS;
}

int run_measurements(void)
{
    static word_key keys[4096], mixed[4096], work[4096];
    const size_t sizes[] = { 128, 512, 2048, 4096 };
    puts("Search: 32 hits and 32 misses, repeated 20 times. Height in levels.");
    puts("File timing includes rewind and scan, with an already open file.");
    puts("     N | Structure    |  Height |   Forks |     Time us | Comparisons | Data bytes");
    for (size_t k = 0; k < sizeof(sizes) / sizeof(*sizes); k++)
    {
        size_t n = sizes[k];
        node_t *balanced = NULL, *chain = NULL;
        FILE *file = tmpfile();
        if (!file)
            return ERROR_NO_FILE;
        size_t bytes = 0;
        int rc = SUCCESS;
        for (size_t i = 0; i < n && rc == SUCCESS; i++)
        {
            snprintf(keys[i], KEY_SIZE, "w%06u", (unsigned)i);
            rc = tree_add(&chain, keys[i]);
            int written = fprintf(file, "%s\n", keys[i]);
            if (written < 0)
                rc = ERROR_DATA;
            else
                bytes += (size_t)written;
        }
        if (rc == SUCCESS)
            rc = add_balanced(&balanced, (const word_key *)keys, 0, n);
        if (rc == SUCCESS)
            rc = measure_search(balanced, chain, file, (const word_key *)keys, n, bytes);
        fclose(file);
        tree_clear(balanced);
        tree_clear(chain);
        if (rc != SUCCESS)
            return rc;
    }

    puts("\nSorting (us): BST total is build + walk. Array total is copy + qsort.");
    puts("     N | Order    |    BST walk |   BST total |       qsort |  Array total | Array bytes");
    for (size_t k = 0; k < sizeof(sizes) / sizeof(*sizes); k++)
    {
        size_t n = sizes[k];
        for (size_t i = 0; i < n; i++)
            strcpy(mixed[i], keys[(i * 109U + 17U) % n]);
        int rc = measure_sort((const word_key *)mixed, work, n, "mixed");
        if (rc == SUCCESS)
            rc = measure_sort((const word_key *)keys, work, n, "sorted");
        if (rc != SUCCESS)
            return rc;
    }

    puts("\nBST vs linked list: mean of 10 runs, same mixed keys and queries.");
    puts("Time in us: per search/add/delete, otherwise per full batch.");
    puts("Each run uses 64 searches, 32 adds and 32 deletes.");
    puts("Full includes build, search, add, delete, walk and free. Comparisons are per search.");
    puts("    N | Type |     Build | Search |    Add | Delete |   Walk |    Free |      Full | Compares |   Bytes");
    for (size_t k = 0; k < sizeof(sizes) / sizeof(*sizes); k++)
    {
        size_t n = sizes[k];
        for (size_t i = 0; i < n; i++)
            strcpy(mixed[i], keys[(i * 109U + 17U) % n]);
        int rc = measure_operations((const word_key *)mixed, n);
        if (rc != SUCCESS)
            return rc;
    }
    return SUCCESS;
}
