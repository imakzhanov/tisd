#include "hash.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char deleted;

typedef struct
{
    size_t index;         // Номер корзины или ячейки, capacity при отсутствии свободной ячейки.
    hash_entry_t *entry;  // Адрес записи с найденным словом или NULL.
    hash_link_t **link;   // Адрес указателя на начало корзины или поля next в цепочке.
    size_t comparisons;   // Число сравнений слов при поиске.
} position_t;

// Вычисляет начальный индекс слова по сумме байтов или полиному.
static size_t hash_index(const hash_t *table, const char *word)
{
    const unsigned char *bytes = (const unsigned char *)word;
    uint64_t h = 0;
    if (table->function == POLYNOMIAL)
        while (*bytes)
            h = h * 31 + *bytes++;
    else
        while (*bytes)
            h += *bytes++;
    return (size_t)(h % table->capacity);
}

// Ищет слово и запоминает место для вставки и число сравнений.
static position_t locate(const hash_t *table, const char *word)
{
    position_t result = {.index = hash_index(table, word)};
    if (table->method == CHAINS)
    {
        result.link = &table->data.buckets[result.index];
        while (*result.link)
        {
            hash_link_t *node = *result.link;
            ++result.comparisons;
            if (strcmp(node->entry.word, word) == 0)
            {
                result.entry = &node->entry;
                break;
            }
            result.link = &node->next;
        }
        return result;
    }

    size_t first_deleted = table->capacity;
    for (size_t i = 0; i < table->capacity; ++i)
    {
        size_t index = (result.index + 2 * i) % table->capacity;
        hash_entry_t *entry = &table->data.slots[index];
        if (!entry->word)
        {
            result.index = first_deleted < table->capacity ? first_deleted : index;
            return result;
        }
        if (entry->word == &deleted)
        {
            if (first_deleted == table->capacity)
                first_deleted = index;
            continue;
        }
        ++result.comparisons;
        if (strcmp(entry->word, word) == 0)
        {
            result.index = index;
            result.entry = entry;
            return result;
        }
    }

    result.index = first_deleted;
    return result;
}

// Выделяет память под корзины или ячейки таблицы.
int hash_init(hash_t *table, size_t capacity, hash_method_t method, hash_function_t function)
{
    // При шаге 2 размер массива должен быть нечётным.
    if (!capacity || capacity > MAX_CAPACITY || (method == LINEAR && capacity % 2 == 0))
        return CAPACITY_ERROR;
    size_t cell_bytes = method == CHAINS ? sizeof(hash_link_t *) : sizeof(hash_entry_t);
    void *cells = calloc(capacity, cell_bytes);
    if (!cells)
        return MEMORY_ERROR;
    *table = (hash_t){.capacity = capacity, .method = method, .function = function};
    if (method == CHAINS)
        table->data.buckets = cells;
    else
        table->data.slots = cells;
    return OK;
}

// Проверяет, хранится ли в ячейке слово.
static int occupied(const hash_entry_t *entry)
{
    return entry->word && entry->word != &deleted;
}

// Освобождает память слов и таблицы.
void hash_clear(hash_t *table)
{
    if (table->method == CHAINS)
    {
        for (size_t i = 0; i < table->capacity; ++i)
        {
            hash_link_t *node = table->data.buckets[i];
            while (node)
            {
                hash_link_t *next = node->next;
                free(node->entry.word);
                free(node);
                node = next;
            }
        }
        free(table->data.buckets);
    }
    else
    {
        for (size_t i = 0; i < table->capacity; ++i)
            if (occupied(&table->data.slots[i]))
                free(table->data.slots[i].word);
        free(table->data.slots);
    }
    *table = (hash_t){0};
}

// Добавляет слово с заданным числом вхождений или увеличивает счётчик.
static int insert_count(hash_t *table, const char *word, size_t count, size_t *comparisons)
{
    position_t pos = locate(table, word);
    if (comparisons)
        *comparisons += pos.comparisons;
    if (pos.entry)
    {
        pos.entry->count += count;
        return OK;
    }
    if (pos.index == table->capacity)
        return TABLE_FULL;

    size_t bytes = strlen(word) + 1;
    char *copy = malloc(bytes);
    if (!copy)
        return MEMORY_ERROR;
    memcpy(copy, word, bytes);
    hash_entry_t entry = {.word = copy, .count = count, .insert_comparisons = pos.comparisons};

    if (table->method == CHAINS)
    {
        hash_link_t *node = malloc(sizeof(*node));
        if (!node)
        {
            free(copy);
            return MEMORY_ERROR;
        }
        *node = (hash_link_t){.entry = entry};
        *pos.link = node;
    }
    else
        table->data.slots[pos.index] = entry;

    ++table->size;
    table->collisions += pos.comparisons;
    return OK;
}

// Добавляет одно вхождение слова.
int hash_insert(hash_t *table, const char *word, size_t *comparisons)
{
    return insert_count(table, word, 1, comparisons);
}

// Возвращает число вхождений слова и учитывает сравнения.
size_t hash_find(const hash_t *table, const char *word, size_t *comparisons)
{
    position_t pos = locate(table, word);
    if (comparisons)
        *comparisons += pos.comparisons;
    return pos.entry ? pos.entry->count : 0;
}

// Возвращает максимум сравнений при успешном поиске слова.
size_t hash_max_search_comparisons(const hash_t *table)
{
    size_t maximum = 0;
    for (size_t i = 0; i < table->capacity; ++i)
    {
        size_t comparisons = 0;
        if (table->method == CHAINS)
        {
            for (const hash_link_t *node = table->data.buckets[i]; node; node = node->next)
                ++comparisons;
        }
        else if (occupied(&table->data.slots[i]))
            comparisons = locate(table, table->data.slots[i].word).comparisons;

        if (comparisons > maximum)
            maximum = comparisons;
    }
    return maximum;
}

// Удаляет слово из цепочки либо оставляет пометку для открытой адресации.
size_t hash_remove(hash_t *table, const char *word, int all, size_t *comparisons)
{
    position_t pos = locate(table, word);
    if (comparisons)
        *comparisons += pos.comparisons;
    if (!pos.entry)
        return 0;
    if (!all && pos.entry->count > 1)
    {
        --pos.entry->count;
        return 1;
    }

    size_t removed = pos.entry->count;
    free(pos.entry->word);
    if (table->method == CHAINS)
    {
        hash_link_t *node = *pos.link;
        *pos.link = node->next;
        free(node);
    }
    else
        *pos.entry = (hash_entry_t){.word = &deleted};

    --table->size;
    return removed;
}

// Переносит слова в новую таблицу и сохраняет исходную при ошибке.
int hash_rebuild(const hash_t *table, hash_t *next, size_t capacity, hash_function_t function)
{
    if (table->method == LINEAR && capacity < table->size)
        return CAPACITY_ERROR;
    int rc = hash_init(next, capacity, table->method, function);
    if (rc != OK)
        return rc;
    for (size_t i = 0; i < table->capacity && rc == OK; ++i)
    {
        if (table->method == CHAINS)
        {
            for (const hash_link_t *node = table->data.buckets[i]; node && rc == OK; node = node->next)
                rc = insert_count(next, node->entry.word, node->entry.count, NULL);
        }
        else
        {
            const hash_entry_t *entry = &table->data.slots[i];
            if (occupied(entry))
                rc = insert_count(next, entry->word, entry->count, NULL);
        }
    }
    if (rc != OK)
        hash_clear(next);
    return rc;
}

// Считает объём памяти таблицы в байтах.
size_t hash_memory(const hash_t *table)
{
    size_t bytes = sizeof(*table);
    if (table->method == CHAINS)
    {
        bytes += table->capacity * sizeof(hash_link_t *);
        for (size_t i = 0; i < table->capacity; ++i)
            for (const hash_link_t *node = table->data.buckets[i]; node; node = node->next)
                bytes += sizeof(*node) + strlen(node->entry.word) + 1;
    }
    else
    {
        bytes += table->capacity * sizeof(hash_entry_t);
        for (size_t i = 0; i < table->capacity; ++i)
            if (occupied(&table->data.slots[i]))
                bytes += strlen(table->data.slots[i].word) + 1;
    }
    return bytes;
}

// Возвращает название метода разрешения коллизий.
const char *hash_method_name(hash_method_t method)
{
    return method == CHAINS ? "Цепочки" : "Линейные пробы";
}

// Возвращает название хеш-функции.
const char *hash_function_name(hash_function_t function)
{
    return function == BYTE_SUM ? "Сумма байтов" : "Полиномиальная";
}

// Печатает содержимое корзин или ячеек таблицы.
void hash_print(const hash_t *table)
{
    printf("%s. Ячеек: %zu, ключей: %zu, хеш-функция: %s.\n",
           hash_method_name(table->method), table->capacity, table->size,
           hash_function_name(table->function));
    for (size_t i = 0; i < table->capacity; ++i)
    {
        printf("%5zu |", i);
        if (table->method == CHAINS)
        {
            const hash_link_t *node = table->data.buckets[i];
            if (!node)
                printf(" —");
            for (; node; node = node->next)
            {
                printf(" %s (%zu)", node->entry.word, node->entry.count);
                if (node->next)
                    printf(" ->");
            }
        }
        else
        {
            const hash_entry_t *entry = &table->data.slots[i];
            if (occupied(entry))
                printf(" %s (%zu), начальный индекс: %zu; сравнений: %zu",
                       entry->word, entry->count, hash_index(table, entry->word),
                       entry->insert_comparisons);
            else
                printf("%s", entry->word == &deleted ? " удалено" : " —");
        }
        putchar('\n');
    }
}
