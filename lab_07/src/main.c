#define _POSIX_C_SOURCE 200809L

#include "catalog.h"
#include "io.h"

#include <time.h>

// Печатает команды меню.
static void print_menu(void)
{
    puts("\n1. Загрузить слова из файла");
    puts("2. Показать оба дерева");
    puts("3. Показать обе хеш-таблицы");
    puts("\n4. Добавить слово");
    puts("5. Найти точное слово во всех структурах");
    puts("6. Удалить одно вхождение слова");
    puts("7. Удалить все слова на заданную букву");
    puts("\n8. Настроить хеш-таблицы");
    puts("9. Сохранить оба дерева в PNG");
    printf("0. Выход\n> ");
}

// Возвращает длительность интервала в микросекундах.
static double elapsed_us(struct timespec start, struct timespec end)
{
    return (end.tv_sec - start.tv_sec) * 1e6 + (end.tv_nsec - start.tv_nsec) / 1e3;
}

// Печатает результат, число сравнений и время поиска.
static void print_search(const char *name, size_t count, size_t comparisons, double time)
{
    printf("%s: %s, вхождений %zu, сравнений %zu, время %.3f мкс.\n",
           name, count ? "найдено" : "не найдено", count, comparisons, time);
}

// Выполняет один и тот же поиск во всех структурах и проверяет пороги таблиц.
static int find_word(catalog_t *catalog, const char *word)
{
    const node_t *roots[] = {catalog->bst, catalog->avl};
    const char *names[] = {"ДДП", "АВЛ"};
    struct timespec start, end;

    for (size_t i = 0; i < 2; ++i)
    {
        size_t comparisons = 0;
        if (clock_gettime(CLOCK_MONOTONIC, &start) != 0)
            return TIME_ERROR;
        const node_t *found = tree_find(roots[i], word, &comparisons);
        if (clock_gettime(CLOCK_MONOTONIC, &end) != 0)
            return TIME_ERROR;
        print_search(names[i], found ? found->count : 0, comparisons, elapsed_us(start, end));
    }

    for (size_t i = 0; i < 2; ++i)
    {
        hash_t *table = &catalog->tables[i];
        size_t comparisons = 0;
        if (clock_gettime(CLOCK_MONOTONIC, &start) != 0)
            return TIME_ERROR;
        size_t count = hash_find(table, word, &comparisons);
        if (clock_gettime(CLOCK_MONOTONIC, &end) != 0)
            return TIME_ERROR;
        print_search(hash_method_name(table->method), count, comparisons, elapsed_us(start, end));
        catalog_tune(table, catalog->limit, 1);
    }
    return OK;
}

// Читает слово или букву и выполняет выбранную команду.
static int word_command(catalog_t *catalog, int choice)
{
    char word[WORD_CAPACITY];
    int rc = read_key(word, choice == '7');
    if (rc != OK)
        return rc;

    if (choice == '4')
    {
        rc = catalog_insert(catalog, word, 1);
        if (rc == OK)
            puts("Вхождение добавлено во все структуры.");
        return rc;
    }
    if (choice == '5')
        return find_word(catalog, word);
    if (choice == '6')
    {
        if (!catalog_remove(catalog, word, 0))
            return NOT_FOUND;
        puts("Одно вхождение удалено из всех структур.");
        return OK;
    }

    size_t removed = catalog_remove_prefix(catalog, word);
    printf("Удалено вхождений на «%s»: %zu. Оба дерева и обе таблицы обновлены.\n", word, removed);
    return OK;
}

// Читает новые параметры хеш-таблиц и применяет их.
static int configure(catalog_t *catalog)
{
    printf("Текущие размеры: цепочки %zu, пробы %zu. Порог сравнений: %zu.\n",
           catalog->tables[CHAINS].capacity, catalog->tables[LINEAR].capacity, catalog->limit);

    size_t capacity, function, limit;
    int rc = read_number("Новый размер обеих таблиц", 1, MAX_CAPACITY, &capacity);
    if (rc == OK)
        rc = read_number("Хеш-функция: 1 — сумма байтов, 2 — полиномиальная", 1, 2, &function);
    if (rc == OK)
        rc = read_number("Максимум сравнений до реструктуризации", 1, MAX_COMPARISON_LIMIT, &limit);
    if (rc == OK)
        rc = catalog_configure(catalog, capacity, function == 1 ? BYTE_SUM : POLYNOMIAL, limit);
    if (rc == OK)
    {
        size_t actual = catalog->tables[LINEAR].capacity;
        if (actual != capacity)
            printf("Для шага 2 выбран нечётный размер: %zu.\n", actual);
        puts("Таблицы перестроены.");
    }
    return rc;
}

// Экспортирует оба дерева и сообщает, какие файлы доступны.
static int show_png(const catalog_t *catalog)
{
    int bst = export_tree_png(catalog->bst, 0);
    int avl = export_tree_png(catalog->avl, 1);
    if (bst == OK)
        puts("Сохранено bst.png.");
    else if (bst == GRAPHVIZ_MISSING || bst == GRAPHVIZ_ERROR)
        puts("Доступна схема bst.dot.");
    if (avl == OK)
        puts("Сохранено avl.png.");
    else if (avl == GRAPHVIZ_MISSING || avl == GRAPHVIZ_ERROR)
        puts("Доступна схема avl.dot.");
    return bst != OK ? bst : avl;
}

// Запускает меню и обрабатывает команды до выхода.
int main(void)
{
    catalog_t catalog;
    int rc = catalog_init(&catalog);
    if (rc != OK)
    {
        print_error(rc);
        return rc;
    }

    puts("Деревья и хеш-таблицы слов из UTF-8. Регистр букв учитывается.");
    for (;;)
    {
        print_menu();
        int choice = read_choice();
        if (choice == '0')
            break;

        rc = OK;
        switch (choice)
        {
            case '1':
            {
                char path[PATH_CAPACITY];
                rc = read_file_path(path);
                if (rc == OK)
                    rc = catalog_load(&catalog, path);
                if (rc == OK)
                    printf("Загружено различных слов: %zu.\n", catalog.tables[LINEAR].size);
                break;
            }
            case '2':
                puts("Двоичное дерево поиска");
                print_tree(catalog.bst, 0);
                puts("АВЛ-дерево");
                print_tree(catalog.avl, 1);
                break;
            case '3':
                hash_print(&catalog.tables[CHAINS]);
                hash_print(&catalog.tables[LINEAR]);
                break;
            case '4':
            case '5':
            case '6':
            case '7':
                rc = word_command(&catalog, choice);
                break;
            case '8':
                rc = configure(&catalog);
                break;
            case '9':
                rc = show_png(&catalog);
                break;
            default:
                rc = INPUT_ERROR;
        }
        if (rc != OK)
            print_error(rc);
    }

    catalog_clear(&catalog);
    return OK;
}
