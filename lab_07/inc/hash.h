#ifndef HASH_H
#define HASH_H

#include <stddef.h>

#include "config.h"
#include "errors.h"

typedef enum { CHAINS, LINEAR } hash_method_t;
typedef enum { BYTE_SUM, POLYNOMIAL } hash_function_t;

typedef struct
{
    char *word;                 // Указатель на копию слова.
    size_t count;               // Число вхождений слова.
    size_t insert_comparisons;  // Число сравнений при вставке новой записи.
} hash_entry_t;

typedef struct hash_link
{
    hash_entry_t entry;      // Запись со словом и его счётчиком.
    struct hash_link *next;  // Следующий узел цепочки или NULL в конце списка.
} hash_link_t;

typedef struct
{
    union
    {
        hash_link_t **buckets;  // Массив указателей на начала цепочек.
        hash_entry_t *slots;    // Массив ячеек для линейных проб.
    } data;                    // Вариант хранения выбирается по полю method.
    size_t capacity;           // Число корзин или ячеек.
    size_t size;               // Число различных слов в таблице.
    size_t collisions;         // Сумма сравнений при вставке новых слов.
    hash_method_t method;      // Способ разрешения коллизий.
    hash_function_t function;  // Способ вычисления начального индекса.
} hash_t;

int hash_init(hash_t *table, size_t capacity, hash_method_t method, hash_function_t function);
void hash_clear(hash_t *table);
int hash_insert(hash_t *table, const char *word, size_t *comparisons);
size_t hash_find(const hash_t *table, const char *word, size_t *comparisons);
size_t hash_max_search_comparisons(const hash_t *table);
size_t hash_remove(hash_t *table, const char *word, int all, size_t *comparisons);
int hash_rebuild(const hash_t *table, hash_t *next, size_t capacity, hash_function_t function);
size_t hash_memory(const hash_t *table);
const char *hash_method_name(hash_method_t method);
const char *hash_function_name(hash_function_t function);
void hash_print(const hash_t *table);

#endif
