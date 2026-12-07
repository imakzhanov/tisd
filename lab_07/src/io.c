#include "io.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

// Возвращает длину русской или латинской буквы в байтах UTF-8 либо ноль
static size_t letter_size(const unsigned char *text)
{
    unsigned char first = text[0];
    if ((first >= 'A' && first <= 'Z') || (first >= 'a' && first <= 'z'))
        return 1;
    if (first == 0xD0 && (text[1] == 0x81 || (text[1] >= 0x90 && text[1] <= 0xBF)))
        return 2;
    if (first == 0xD1 && ((text[1] >= 0x80 && text[1] <= 0x8F) || text[1] == 0x91))
        return 2;
    return 0;
}

// Читает строку и дочитывает её остаток при превышении длины
static int read_line(char *line, int capacity)
{
    if (!fgets(line, capacity, stdin))
        return ferror(stdin) ? -1 : 0;

    size_t length = strlen(line);
    if (length && line[length - 1] == '\n')
        line[--length] = '\0';
    else if (!feof(stdin))
    {
        int ch = getchar();
        if (ch != '\n' && ch != EOF)
        {
            while ((ch = getchar()) != '\n' && ch != EOF)
                ;
            return -1;
        }
        if (ferror(stdin))
            return -1;
    }

    if (length && line[length - 1] == '\r')
        line[length - 1] = '\0';
    return 1;
}

// Читает один символ команды меню и проверяет формат ввода
int read_choice(void)
{
    char line[32], choice, extra;
    int rc = read_line(line, sizeof(line));
    if (rc == 0 || ferror(stdin))
        return '0';
    if (rc < 0 || sscanf(line, " %c %c", &choice, &extra) != 1)
        return -1;
    return choice;
}

// Запрашивает непустой путь к входному файлу
int read_file_path(char path[PATH_CAPACITY])
{
    printf("Путь к текстовому файлу UTF-8: ");
    if (read_line(path, PATH_CAPACITY) != 1 || !path[0])
        return INPUT_ERROR;
    return OK;
}

// Читает и проверяет слово или одну букву
int read_key(char word[WORD_CAPACITY], int single_letter)
{
    if (single_letter)
        printf("Буква: ");
    else
        printf("Слово (русские и латинские буквы, до %d байт): ", WORD_CAPACITY - 1);

    if (read_line(word, WORD_CAPACITY) != 1 || !word[0])
        return INPUT_ERROR;

    const unsigned char *text = (const unsigned char *)word;
    while (*text)
    {
        size_t length = letter_size(text);
        if (!length || (single_letter && text[length]))
            return INPUT_ERROR;
        text += length;
    }
    return OK;
}

// Читает следующее слово из текстового файла UTF-8
int file_read_word(FILE *file, char word[WORD_CAPACITY], int *has_word)
{
    size_t used = 0;
    int ch;
    *has_word = 0;

    while ((ch = fgetc(file)) != EOF)
    {
        unsigned char text[2] = {(unsigned char)ch, 0};
        if (ch == 0xD0 || ch == 0xD1)
        {
            int next = fgetc(file);
            if (next >= 0x80 && next <= 0xBF)
                text[1] = (unsigned char)next;
            else if (next != EOF && ungetc(next, file) == EOF)
                return FILE_ERROR;
        }

        size_t length = letter_size(text);
        if (!length)
        {
            if (used)
                break;
            continue;
        }
        if (used + length >= WORD_CAPACITY)
            return WORD_TOO_LONG;

        memcpy(word + used, text, length);
        used += length;
    }

    if (ferror(file))
        return FILE_ERROR;
    word[used] = '\0';
    *has_word = used != 0;
    return OK;
}

// Читает целое число в указанном диапазоне.
int read_number(const char *prompt, size_t min, size_t max, size_t *number)
{
    char line[64];
    char extra;
    unsigned long value;
    printf("%s (%zu–%zu): ", prompt, min, max);
    if (read_line(line, sizeof(line)) != 1)
        return INPUT_ERROR;

    char *start = line + strspn(line, " \t");
    if (*start < '0' || *start > '9')
        return INPUT_ERROR;
    errno = 0;
    char *end;
    value = strtoul(start, &end, 10);
    if (errno || value < min || value > max || sscanf(end, " %c", &extra) == 1)
        return INPUT_ERROR;

    *number = (size_t)value;
    return OK;
}

// Рекурсивно печатает ветвь дерева с отступами.
static void print_branch(const node_t *node, int avl, size_t depth, const char *side)
{
    if (!node)
        return;

    for (size_t i = 0; i < depth; ++i)
        printf("   ");
    printf("%s: %s (%zu)", side, node->word, node->count);
    if (avl)
        printf(" h=%d", node->height - 1);
    putchar('\n');

    print_branch(node->left, avl, depth + 1, "L");
    print_branch(node->right, avl, depth + 1, "R");
}

// Печатает дерево в консоли.
void print_tree(const node_t *root, int avl)
{
    if (root)
        print_branch(root, avl, 0, "root");
    else
        puts("Дерево пусто.");
}

// Записывает узлы и рёбра поддерева в формате DOT.
static int write_dot_branch(FILE *file, const node_t *node, size_t id, size_t *next_id, int avl)
{
    if (fprintf(file, "    n%zu [label=\"%s (%zu)", id, node->word, node->count) < 0 ||
        (avl && fprintf(file, "\\nh=%d", node->height - 1) < 0) ||
        fputs("\"];\n", file) == EOF)
        return FILE_ERROR;

    const node_t *children[] = {node->left, node->right};
    const char *labels[] = {"L", "R"};
    for (size_t i = 0; i < 2; ++i)
    {
        if (!children[i])
            continue;
        size_t child_id = (*next_id)++;
        if (fprintf(file, "    n%zu -> n%zu [label=\"%s\"];\n", id, child_id, labels[i]) < 0)
            return FILE_ERROR;
        int rc = write_dot_branch(file, children[i], child_id, next_id, avl);
        if (rc != OK)
            return rc;
    }
    return OK;
}

// Сохраняет описание дерева в DOT-файл.
int export_tree_dot(const node_t *root, const char *path, int avl)
{
    if (!root)
        return EMPTY_TREE;

    FILE *file = fopen(path, "w");
    if (!file)
        return FILE_ERROR;

    size_t next_id = 1;
    int rc = FILE_ERROR;
    if (fputs("digraph Tree {\n    graph [charset=\"UTF-8\", ordering=out];\n"
              "    node [shape=box, fontname=\"sans-serif\"];\n", file) != EOF)
        rc = write_dot_branch(file, root, 0, &next_id, avl);
    if (rc == OK && fputs("}\n", file) == EOF)
        rc = FILE_ERROR;
    if (fclose(file) == EOF)
        rc = FILE_ERROR;
    return rc;
}

// Печатает сообщение по коду ошибки.
void print_error(int rc)
{
    const char *messages[] = {
        "", "Не удалось выделить память.", "Дерево пусто.", "Некорректный ввод.",
        "Ошибка открытия, чтения или записи файла.", "В файле нет слов.",
        "Слишком длинное слово.", "Слово не найдено.", "Таблица заполнена.",
        "Недопустимый размер таблицы.", "Команда dot не найдена.",
        "Graphviz не смог создать изображение PNG.", "Расхождение при проверке результатов.",
        "Не удалось измерить время."
    };
    fprintf(stderr, "%s\n", messages[rc]);
}
