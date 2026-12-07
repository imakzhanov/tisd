#include "catalog.h"
#include "io.h"

#include <string.h>

// Создаёт хеш-таблицы с цепочками и линейными пробами.
static int init_tables(catalog_t *catalog, size_t chains, size_t linear,
                       hash_function_t chains_fn, hash_function_t linear_fn)
{
    int rc = hash_init(&catalog->tables[CHAINS], chains, CHAINS, chains_fn);
    if (rc == OK)
        rc = hash_init(&catalog->tables[LINEAR], linear, LINEAR, linear_fn);
    if (rc != OK)
        catalog_clear(catalog);
    return rc;
}

// Создаёт пустой каталог с настройками по умолчанию.
int catalog_init(catalog_t *catalog)
{
    *catalog = (catalog_t){.limit = DEFAULT_LIMIT};
    return init_tables(catalog, DEFAULT_CAPACITY, DEFAULT_CAPACITY, BYTE_SUM, BYTE_SUM);
}

// Освобождает оба дерева и обе хеш-таблицы.
void catalog_clear(catalog_t *catalog)
{
    tree_clear(&catalog->bst);
    tree_clear(&catalog->avl);
    hash_clear(&catalog->tables[CHAINS]);
    hash_clear(&catalog->tables[LINEAR]);
    *catalog = (catalog_t){0};
}

// Вычисляет новый размер таблицы с учётом предела.
static size_t larger_capacity(size_t capacity)
{
    return capacity < MAX_CAPACITY / 2 ? 2 * capacity + 1 : MAX_CAPACITY;
}

// Освобождает старую таблицу и переносит на её место новую.
static void replace_table(hash_t *table, hash_t *next)
{
    hash_clear(table);
    *table = *next;
    *next = (hash_t){0};
}

// Пробует другую хеш-функцию и больший размер при превышении порога.
void catalog_tune(hash_t *table, const char *word, size_t comparisons, size_t limit, int verbose)
{
    if (comparisons <= limit)
        return;

    size_t capacity = table->capacity;
    size_t larger = larger_capacity(capacity);
    hash_function_t alternative = table->function == BYTE_SUM ? WEIGHTED_SUM : BYTE_SUM;
    const size_t capacities[] = {capacity, larger, larger};
    const hash_function_t functions[] = {alternative, table->function, alternative};
    size_t best_comparisons = comparisons;
    hash_t best = {0};

    for (size_t i = 0; i < (larger > capacity ? 3U : 1U) && best_comparisons > limit; ++i)
    {
        hash_t candidate = {0};
        if (hash_rebuild(table, &candidate, capacities[i], functions[i]) != OK)
            continue;

        size_t current = 0;
        hash_find(&candidate, word, &current);
        if (current < best_comparisons)
        {
            best_comparisons = current;
            replace_table(&best, &candidate);
        }
        hash_clear(&candidate);
    }

    if (best.capacity)
        replace_table(table, &best);
    if (verbose)
        printf("Реструктуризация (%s): %zu -> %zu сравнений при поиске «%s», "
               "порог %zu, ячеек %zu -> %zu, функция %s.\n",
               hash_method_name(table->method), comparisons, best_comparisons, word,
               limit, capacity, table->capacity, hash_function_name(table->function));
}

// Вставляет слово и при заполнении увеличивает таблицу.
static int insert_linear(hash_t *table, const char *word, size_t *comparisons)
{
    int rc = hash_insert(table, word, comparisons);
    if (rc != TABLE_FULL)
        return rc;
    size_t capacity = larger_capacity(table->capacity);
    if (capacity == table->capacity)
        return TABLE_FULL;

    hash_t grown = {0};
    rc = hash_rebuild(table, &grown, capacity, table->function);
    if (rc == OK)
        rc = hash_insert(&grown, word, NULL);
    if (rc == OK)
        replace_table(table, &grown);
    hash_clear(&grown);
    return rc;
}

// Добавляет вхождение во все структуры и откатывает вставку при ошибке.
int catalog_insert(catalog_t *catalog, const char *word, int verbose)
{
    hash_t *chains = &catalog->tables[CHAINS];
    hash_t *linear = &catalog->tables[LINEAR];
    size_t size_before = linear->capacity;
    size_t comparisons[2] = {0};

    int rc = tree_insert(&catalog->bst, word, 0);
    if (rc != OK)
        return rc;
    rc = tree_insert(&catalog->avl, word, 1);
    if (rc != OK)
    {
        tree_remove(&catalog->bst, word, 0, 0, NULL);
        return rc;
    }

    rc = hash_insert(chains, word, &comparisons[CHAINS]);
    if (rc == OK)
    {
        rc = insert_linear(linear, word, &comparisons[LINEAR]);
        if (rc != OK)
            hash_remove(chains, word, 0, NULL);
    }
    if (rc != OK)
    {
        tree_remove(&catalog->bst, word, 0, 0, NULL);
        tree_remove(&catalog->avl, word, 1, 0, NULL);
        return rc;
    }

    if (verbose && linear->capacity != size_before)
        printf("Реструктуризация (линейные пробы): таблица заполнена, ячеек %zu -> %zu.\n",
               size_before, linear->capacity);

    for (size_t i = 0; i < 2; ++i)
        if (comparisons[i] > catalog->limit)
        {
            size_t current = 0;
            hash_find(&catalog->tables[i], word, &current);
            if (verbose)
                printf("%s: при вставке «%s» выполнено %zu сравнений, порог %zu.\n",
                       hash_method_name(catalog->tables[i].method), word, comparisons[i], catalog->limit);
            catalog_tune(&catalog->tables[i], word, current, catalog->limit, verbose);
        }
    return OK;
}

// Загружает один файл во временный каталог и заменяет текущий после проверки.
int catalog_load(catalog_t *catalog, const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file)
        return FILE_ERROR;

    catalog_t loaded = {.limit = catalog->limit};
    int rc = init_tables(&loaded, catalog->tables[CHAINS].capacity, catalog->tables[LINEAR].capacity,
                         catalog->tables[CHAINS].function, catalog->tables[LINEAR].function);
    char word[WORD_CAPACITY];
    int has_word = 0;
    while (rc == OK)
    {
        rc = file_read_word(file, word, &has_word);
        if (rc != OK || !has_word)
            break;
        rc = catalog_insert(&loaded, word, 0);
    }
    if (fclose(file) != 0 && rc == OK)
        rc = FILE_ERROR;
    if (rc == OK && !loaded.bst)
        rc = EMPTY_FILE;
    if (rc == OK)
    {
        if (loaded.tables[CHAINS].capacity != catalog->tables[CHAINS].capacity ||
            loaded.tables[LINEAR].capacity != catalog->tables[LINEAR].capacity ||
            loaded.tables[CHAINS].function != catalog->tables[CHAINS].function ||
            loaded.tables[LINEAR].function != catalog->tables[LINEAR].function)
            puts("При загрузке выполнена реструктуризация хеш-таблиц.");
        catalog_clear(catalog);
        *catalog = loaded;
    }
    else
        catalog_clear(&loaded);
    return rc;
}

// Удаляет одно или все вхождения слова из четырёх структур.
size_t catalog_remove(catalog_t *catalog, const char *word, int all)
{
    size_t removed = tree_remove(&catalog->bst, word, 0, all, NULL);
    if (removed)
    {
        tree_remove(&catalog->avl, word, 1, all, NULL);
        hash_remove(&catalog->tables[CHAINS], word, all, NULL);
        hash_remove(&catalog->tables[LINEAR], word, all, NULL);
    }
    return removed;
}

// Удаляет все вхождения слов на букву и обновляет обе хеш-таблицы.
size_t catalog_remove_prefix(catalog_t *catalog, const char *letter)
{
    size_t length = strlen(letter);
    size_t removed = 0;
    const node_t *match;
    while ((match = tree_find_prefix(catalog->avl, letter, length)))
    {
        char word[WORD_CAPACITY];
        strcpy(word, match->word);
        removed += catalog_remove(catalog, word, 1);
    }
    return removed;
}

// Перестраивает обе таблицы и сохраняет новый порог сравнений.
int catalog_configure(catalog_t *catalog, size_t capacity, hash_function_t function, size_t limit)
{
    hash_t next[2] = {0};
    int rc = hash_rebuild(&catalog->tables[CHAINS], &next[CHAINS], capacity, function);
    if (rc == OK)
        rc = hash_rebuild(&catalog->tables[LINEAR], &next[LINEAR], capacity, function);
    if (rc == OK)
    {
        replace_table(&catalog->tables[CHAINS], &next[CHAINS]);
        replace_table(&catalog->tables[LINEAR], &next[LINEAR]);
        catalog->limit = limit;
    }
    hash_clear(&next[CHAINS]);
    hash_clear(&next[LINEAR]);
    return rc;
}
