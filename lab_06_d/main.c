#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dictionary.h"
#include "return_codes.h"
#include "time_measure.h"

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
    size_t depth = 0;
    while (node)
    {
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
}

static int export_tree(const char *path, const node_t *root)
{
    char dot_path[PATH_SIZE + sizeof(".dot")];
    char png_path[PATH_SIZE + sizeof(".png")];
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
        case ERROR_NO_FILE: puts("Не удалось открыть файл."); break;
        case ERROR_NO_DATA: puts("Слово не найдено или дерево пусто."); break;
        case ERROR_ALLOC_MEMORY: puts("Не удалось выделить память."); break;
        case ERROR_NO_GRAPHVIZ: puts("Команда dot не найдена. Установите Graphviz (brew install graphviz)."); break;
        case ERROR_GRAPHVIZ: puts("Graphviz не смог создать PNG."); break;
        case ERROR_DATA: puts("Ошибка чтения, записи или проверки данных."); break;
        default: puts("Некорректные входные данные."); break;
    }
}

static int search_word(node_t **root, const char *path, int *dirty)
{
    char word[WORD_MAX + 1];
    int rc = read_word(word);
    if (rc != SUCCESS)
        return rc;
    size_t in_tree, in_file;
    double start = now_us();
    const node_t *found = tree_find(*root, word, &in_tree);
    double tree_us = now_us() - start;

    printf("Дерево: %s, сравнений %zu, %.3f мкс.\n",
        found ? "найдено" : "не найдено", in_tree, tree_us);
    if (found)
        printf("Частота: %zu.\n", found->quantity);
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

    rc = tree_add(root, word);
    if (rc != SUCCESS)
        return rc;
    *dirty = 1;
    puts("Слово добавлено.");
    return SUCCESS;
}

int main(void)
{
    node_t *root = NULL;
    char path[PATH_SIZE] = "";
    int dirty = 0;
    int rc;
    do
    {
        char command[8];
        rc = read_line("\n1. Добавить слово вручную\n2. Добавить слова из файла\n"
            "3. Найти слово\n4. Удалить узел из дерева\n5. Очистить дерево\n\n"
            "6. Показать дерево\n7. Обход дерева\n"
            "8. Сохранить изображение дерева (PNG)\n9. Сохранить дерево в файл\n\n"
            "10. Замеры\n0. Выход",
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
                    rc = tree_add(&root, word);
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
                    rc = *input ? dictionary_import(input, &root, &added) : ERROR_INVALID_INPUT;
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
                rc = search_word(&root, path, &dirty);
            else if (!strcmp(command, "4"))
            {
                char word[WORD_MAX + 1];
                rc = read_word(word);
                if (rc == SUCCESS)
                    rc = tree_del(&root, word);
                if (rc == SUCCESS)
                {
                    dirty = 1;
                    puts("Узел удалён из дерева.");
                }
            }
            else if (!strcmp(command, "5"))
            {
                tree_clear(root);
                root = NULL;
                dirty = 1;
                puts("Дерево очищено.");
            }
            else if (!strcmp(command, "6"))
                print_tree(root);
            else if (!strcmp(command, "7"))
                rc = print_traversal(root);
            else if (!strcmp(command, "8"))
                rc = export_tree(*path ? path : "tree", root);
            else if (!strcmp(command, "9"))
            {
                char output[PATH_SIZE];
                rc = read_line("Введите путь для сохранения дерева:", output, sizeof(output));
                if (rc == SUCCESS)
                    rc = *output ? dictionary_save(output, root) : ERROR_INVALID_INPUT;
                if (rc == SUCCESS)
                    printf("Дерево сохранено в %s.\n", output);
            }
            else if (!strcmp(command, "10"))
                rc = run_measurements();
            else
                rc = ERROR_INVALID_INPUT;
        }
        if (dirty)
        {
            if (dictionary_save(RECOVERY_PATH, root) == SUCCESS)
                dirty = 0;
            else
                fprintf(stderr, "Не удалось сохранить дерево в %s.\n", RECOVERY_PATH);
        }
        if (rc != SUCCESS && rc != END_OF_FILE)
            print_error(rc);
    }
    while (rc != END_OF_FILE);

    int exit_code = SUCCESS;
    if (dirty && dictionary_save(RECOVERY_PATH, root) != SUCCESS)
    {
        fprintf(stderr, "Не удалось сохранить дерево в %s перед выходом.\n", RECOVERY_PATH);
        exit_code = ERROR_DATA;
    }
    tree_clear(root);
    return exit_code;
}
