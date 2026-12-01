#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dictionary.h"
#include "catalog.h"
#include "return_codes.h"
#include "time_measure.h"

#define DEFAULT_CAPACITY 29
#define DEFAULT_COMPARISON_LIMIT 5
#define SEARCH_REPEATS 512
#define PATH_SIZE 1024
#define RECOVERY_PATH "recovery.txt"

static int read_line(const char *prompt, char *line, int size)
{
    puts(prompt);
    if (!fgets(line, size, stdin))
        return END_OF_FILE;
    size_t len = strlen(line);
    if (len == (size_t)size - 1 && line[len - 1] != '\n')
    {
        int ch = getchar();
        if (ch != '\n' && ch != EOF)
        {
            while (ch != '\n' && ch != EOF)
                ch = getchar();
            return ERROR_INVALID_INPUT;
        }
    }
    line[strcspn(line, "\r\n")] = '\0';
    return SUCCESS;
}

static int read_word(char word[WORD_MAX + 1])
{
    char input[WORD_MAX + 3];
    int rc = read_line("Введите слово (до 127 байт, без пробелов):", input, sizeof(input));
    if (rc != SUCCESS)
        return rc;
    if (!*input || strlen(input) > WORD_MAX)
        return ERROR_INVALID_INPUT;
    for (const unsigned char *ch = (const unsigned char *)input; *ch; ch++)
        if (isspace(*ch))
            return ERROR_INVALID_INPUT;
    strcpy(word, input);
    return SUCCESS;
}

static void print_tree(const node_t *root)
{
    if (!root)
        puts("Дерево пусто.");
    const node_t *node = root;
    size_t depth = 0, count = 0;
    double total = 0;
    while (node)
    {
        count++;
        total += depth + 1;
        for (size_t i = 0; i < depth; i++)
            fputs("  ", stdout);
        const char *branch = !node->parent ? "root" : node->parent->left == node ? "L" : "R";
        printf("%s: %s (%zu)\n", branch, node->word, node->quantity);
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
    printf("Среднее сравнений при успешном поиске: %.2f.\n", count ? total / count : 0.0);
}

static int export_tree(const char *path, const node_t *root)
{
    char dot_path[PATH_SIZE + sizeof(".avl.dot")];
    char png_path[PATH_SIZE + sizeof(".avl.png")];
    snprintf(dot_path, sizeof(dot_path), "%s.dot", path);
    snprintf(png_path, sizeof(png_path), "%s.png", path);

    int rc = dictionary_save_dot(dot_path, root);
    if (rc != SUCCESS)
        return rc;
    rc = dictionary_render_png(dot_path, png_path);
    if (rc == SUCCESS)
        printf("Изображение Graphviz сохранено в %s.\n", png_path);
    else
        printf("Файл DOT сохранён в %s.\n", dot_path);
    return rc;
}

static void print_word(const node_t *node)
{
    printf("%s (%zu)\n", node->word, node->quantity);
}

static int print_traversal(const node_t *root)
{
    char choice[8];
    int rc = read_line("Выберите обход:\n1. Прямой (префиксный)\n2. Обратный (постфиксный)\n"
        "3. Симметричный (инфиксный)\n0. Назад",
        choice, sizeof(choice));
    if (rc != SUCCESS)
        return rc;
    if (!strcmp(choice, "0"))
        return SUCCESS;

    tree_order order;
    if (!strcmp(choice, "1"))
        order = TREE_PREORDER;
    else if (!strcmp(choice, "2"))
        order = TREE_POSTORDER;
    else if (!strcmp(choice, "3"))
        order = TREE_INORDER;
    else
        return ERROR_INVALID_INPUT;

    if (!root)
        puts("Дерево пусто.");
    tree_traverse(root, order, print_word);
    return SUCCESS;
}

static void print_error(int rc)
{
    switch (rc)
    {
        case ERROR_SIZE: puts("Размер таблицы слишком мал для этих данных."); break;
        case ERROR_NO_FILE: puts("Не удалось открыть файл."); break;
        case ERROR_NO_DATA: puts("Слово не найдено или дерево пусто."); break;
        case ERROR_ALLOC_MEMORY: puts("Не удалось выделить память."); break;
        case ERROR_NO_GRAPHVIZ: puts("Команда dot не найдена. Установите Graphviz (brew install graphviz)."); break;
        case ERROR_GRAPHVIZ: puts("Graphviz не смог создать PNG."); break;
        case ERROR_DATA: puts("Ошибка чтения, записи или проверки данных."); break;
        default: puts("Некорректные входные данные."); break;
    }
}

static int search_word(catalog *c, const char *path, int *dirty)
{
    char word[WORD_MAX + 1];
    int rc = read_word(word);
    if (rc != SUCCESS)
        return rc;
    size_t in_tree, in_file;
    double start = now_us();
    const node_t *found = NULL;
    for (size_t repeat = 0; repeat < SEARCH_REPEATS; repeat++)
        found = tree_find(c->bst, word, &in_tree);
    double tree_us = (now_us() - start) / SEARCH_REPEATS;

    printf("Дерево: %s, сравнений %zu, %.3f мкс.\n",
        found ? "найдено" : "не найдено", in_tree, tree_us);
    if (found)
        printf("Частота: %zu.\n", found->quantity);
    start = now_us();
    const node_t *balanced = NULL;
    for (size_t repeat = 0; repeat < SEARCH_REPEATS; repeat++)
        balanced = tree_find(c->avl, word, &in_tree);
    double elapsed = (now_us() - start) / SEARCH_REPEATS;
    printf("АВЛ: %s, сравнений %zu, %.3f мкс.\n",
        balanced ? "найдено" : "не найдено", in_tree, elapsed);
    for (size_t i = 0; i < 2; i++)
    {
        size_t comparisons;
        start = now_us();
        size_t quantity = 0;
        for (size_t repeat = 0; repeat < SEARCH_REPEATS; repeat++)
            quantity = hash_find(&c->tables[i], word, &comparisons);
        elapsed = (now_us() - start) / SEARCH_REPEATS;
        printf("%s: %s, сравнений %zu, %.3f мкс.\n", i ? "Пробы" : "Цепочки",
            quantity ? "найдено" : "не найдено", comparisons, elapsed);
    }
    if (!*path)
        return SUCCESS;

    start = now_us();
    FILE *file = fopen(path, "r");
    if (!file)
        return ERROR_NO_FILE;
    rc = file_search(file, word, &in_file);
    fclose(file);
    double file_us = now_us() - start;
    if (rc != SUCCESS && rc != ERROR_NO_DATA)
        return rc;

    printf("Файл: %s, сравнений %zu, %.3f мкс.\n",
        rc == SUCCESS ? "найдено" : "не найдено", in_file, file_us);

    if (found || rc == SUCCESS)
        return SUCCESS;

    char choice[8];
    rc = read_line("Добавить слово в дерево? 1 - да, 0 - нет:", choice, sizeof(choice));
    if (rc != SUCCESS)
        return rc;
    if (!strcmp(choice, "0"))
        return SUCCESS;
    if (strcmp(choice, "1"))
        return ERROR_INVALID_INPUT;

    rc = catalog_add(c, word);
    if (rc != SUCCESS)
        return rc;
    *dirty = 1;
    puts("Слово добавлено.");
    return SUCCESS;
}

static int number(const char *prompt, size_t max, int allow_empty, size_t *result)
{
    char line[32];
    int rc = read_line(prompt, line, sizeof(line));
    if (rc != SUCCESS)
        return rc;
    if (!*line && allow_empty)
    {
        *result = 0;
        return SUCCESS;
    }
    if (!*line || strspn(line, "0123456789") != strlen(line))
        return ERROR_INVALID_INPUT;
    unsigned long value = strtoul(line, NULL, 10);
    if (!value || value > max)
        return ERROR_INVALID_INPUT;
    *result = value;
    return SUCCESS;
}

static int settings(const catalog *c, size_t *capacity, size_t limits[2])
{
    if (c->tables[0].capacity == c->tables[1].capacity)
        printf("Текущий размер хеш-таблиц: %zu.\n", c->tables[0].capacity);
    else
        printf("Текущие размеры: цепочки %zu, пробы %zu.\n",
            c->tables[0].capacity, c->tables[1].capacity);
    int rc;
    for (;;)
    {
        rc = number("Введите новый размер (1..1000000) или нажмите Enter, чтобы оставить текущий:",
            1000000, 1, capacity);
        if (rc != SUCCESS || !*capacity)
            break;
        size_t actual = hash_probe_capacity(*capacity);
        if (actual >= c->tables[1].count)
            break;
        printf("Для %zu разных слов нужно не меньше %zu ячеек в таблице проб. "
            "Выбранный размер после округления: %zu.\n",
            c->tables[1].count, c->tables[1].count, actual);
    }
    const char *const methods[] = {"цепочки", "пробы"};
    for (size_t i = 0; i < 2 && rc == SUCCESS; i++)
    {
        char prompt[192];
        snprintf(prompt, sizeof(prompt), "Порог коллизий (%s, сейчас %zu). Enter сохраняет порог:",
            methods[i], c->limits[i]);
        rc = number(prompt, 1000000, 1, &limits[i]);
        if (rc == SUCCESS && !limits[i])
            limits[i] = c->limits[i];
    }
    return rc;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--bench"))
        return run_measurements();
    if (argc != 1)
        return ERROR_ARGS;
    catalog c = {0};
    char path[PATH_SIZE];
    size_t words = 0;
    int setup;
    do
    {
        setup = read_line("Введите путь к начальному текстовому файлу:", path, sizeof(path));
        if (setup == END_OF_FILE)
            return SUCCESS;
        if (setup == SUCCESS)
            setup = *path ? catalog_load_initial(&c, path, &words) : ERROR_INVALID_INPUT;
        if (setup != SUCCESS)
            print_error(setup);
    }
    while (setup != SUCCESS);
    printf("Слов в файле: %zu. Цепочки: %zu ячеек, порог %zu. Пробы: %zu ячеек, порог %zu.\n",
        words, c.tables[0].capacity, c.limits[0], c.tables[1].capacity, c.limits[1]);
    int dirty = 0;
    int rc;
    do
    {
        char command[8];
        rc = read_line("\n1. Добавить слово вручную\n2. Добавить слова из файла\n"
            "3. Найти слово\n4. Удалить слово из словаря\n5. Очистить словарь\n\n"
            "6. Показать ДДП, АВЛ и хеш-таблицы\n7. Обход ДДП\n"
            "8. Сохранить изображения обоих деревьев (PNG)\n9. Сохранить дерево в файл\n\n"
            "10. Таблицы замеров времени, памяти и сравнений\n11. Настроить хеш-таблицы (размер, порог перестройки и функция)\n0. Выход",
            command, sizeof(command));
        if (rc == END_OF_FILE)
            break;
        if (rc == SUCCESS)
        {
            if (!strcmp(command, "0"))
                break;
            if (!strcmp(command, "1"))
            {
                char word[WORD_MAX + 1];
                rc = read_word(word);
                if (rc == SUCCESS)
                    rc = catalog_add(&c, word);
                if (rc == SUCCESS)
                {
                    dirty = 1;
                    puts("Слово добавлено.");
                }
            }
            else if (!strcmp(command, "2"))
            {
                char input[PATH_SIZE];
                size_t added;
                rc = read_line("Введите путь к текстовому файлу:", input, sizeof(input));
                if (rc == SUCCESS)
                    rc = *input ? catalog_import(&c, input, &added) : ERROR_INVALID_INPUT;
                if (rc == SUCCESS)
                {
                    strcpy(path, input);
                    dirty = 1;
                    if (added)
                        printf("Добавлено слов из файла: %zu.\n", added);
                    else
                        puts("Файл пуст.");
                }
            }
            else if (!strcmp(command, "3"))
                rc = search_word(&c, path, &dirty);
            else if (!strcmp(command, "4"))
            {
                char word[WORD_MAX + 1];
                rc = read_word(word);
                if (rc == SUCCESS)
                    rc = catalog_delete(&c, word);
                if (rc == SUCCESS)
                {
                    dirty = 1;
                    puts("Слово удалено из всех структур.");
                }
            }
            else if (!strcmp(command, "5"))
            {
                catalog empty;
                rc = catalog_init(&empty, c.tables[0].capacity, c.tables[1].capacity, c.limits);
                if (rc != SUCCESS)
                {
                    print_error(rc);
                    continue;
                }
                empty.tables[0].function = c.tables[0].function;
                empty.tables[1].function = c.tables[1].function;
                catalog_clear(&c);
                c = empty;
                dirty = 1;
                puts("Словарь очищен.");
            }
            else if (!strcmp(command, "6"))
            {
                puts("Двоичное дерево поиска");
                print_tree(c.bst);
                puts("АВЛ-дерево");
                print_tree(c.avl);
                hash_print(&c.tables[0]);
                hash_print(&c.tables[1]);
            }
            else if (!strcmp(command, "7"))
                rc = print_traversal(c.bst);
            else if (!strcmp(command, "8"))
            {
                const char *base = *path ? path : "tree";
                char avl_path[PATH_SIZE + sizeof(".avl")];
                snprintf(avl_path, sizeof(avl_path), "%s.avl", base);
                rc = export_tree(base, c.bst);
                if (rc == SUCCESS)
                    rc = export_tree(avl_path, c.avl);
            }
            else if (!strcmp(command, "9"))
            {
                char output[PATH_SIZE];
                rc = read_line("Введите путь для сохранения дерева:", output, sizeof(output));
                if (rc == SUCCESS)
                    rc = *output ? dictionary_save(output, c.bst) : ERROR_INVALID_INPUT;
                if (rc == SUCCESS)
                    printf("Дерево сохранено в %s.\n", output);
            }
            else if (!strcmp(command, "10"))
                rc = run_measurements();
            else if (!strcmp(command, "11"))
            {
                size_t size, thresholds[2], function;
                rc = settings(&c, &size, thresholds);
                if (rc == SUCCESS)
                    rc = number("Выбор хеш-функции\n"
                        "1. Сумма кодов (h = S % M)\n"
                        "2. Сумма с учётом позиции (h = Σ(i × bᵢ) % M, позиции с 1)\n"
                        "3. Метод умножения (h = ⌊M × {S × 0,6180339887498949}⌋)\n"
                        "4. Метод деления (начать с h = 0, для каждого байта b: h = (256 × h + b) % M)\n"
                        "M — число ячеек, bᵢ — байт на позиции i, S — сумма байтов слова.\n"
                        "{x} — дробная часть, ⌊x⌋ — округление вниз.\n"
                        "Введите номер (1–4) или нажмите Enter, чтобы сохранить текущие функции:", 4, 1, &function);
                if (rc == SUCCESS)
                {
                    hash_function selected = function ? (hash_function)(function - 1) : HASH_DIVISION;
                    rc = catalog_configure(&c, size, function ? &selected : NULL, thresholds);
                }
                if (rc == SUCCESS)
                    puts("Настройки хеш-таблиц применены.");
            }
            else
                rc = ERROR_INVALID_INPUT;
        }
        if (dirty)
        {
            if (dictionary_save(RECOVERY_PATH, c.bst) == SUCCESS)
                dirty = 0;
            else
                fprintf(stderr, "Не удалось сохранить дерево в %s.\n", RECOVERY_PATH);
        }
        if (rc != SUCCESS && rc != END_OF_FILE)
            print_error(rc);
    }
    while (rc != END_OF_FILE);

    int exit_code = SUCCESS;
    if (dirty && dictionary_save(RECOVERY_PATH, c.bst) != SUCCESS)
    {
        fprintf(stderr, "Не удалось сохранить дерево в %s перед выходом.\n", RECOVERY_PATH);
        exit_code = ERROR_DATA;
    }
    catalog_clear(&c);
    return exit_code;
}
