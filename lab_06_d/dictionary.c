#define _XOPEN_SOURCE 700

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <string.h>

#include "dictionary.h"
#include "return_codes.h"

int word_read(FILE *file, char word[WORD_MAX + 1])
{
    int ch;
    do
        ch = fgetc(file);
    while (ch != EOF && isspace(ch));

    if (ch == EOF)
        return ferror(file) ? ERROR_DATA : END_OF_FILE;

    size_t len = 0;
    int rc = SUCCESS;
    do
    {
        if (ch == 0 || len == WORD_MAX)
            rc = ERROR_INVALID_INPUT;
        else if (rc == SUCCESS)
            word[len++] = (char)ch;
        ch = fgetc(file);
    }
    while (ch != EOF && !isspace(ch));
    word[len] = '\0';
    return ferror(file) ? ERROR_DATA : rc;
}

int dictionary_import(const char *path, node_t **root, size_t *added)
{
    FILE *file = fopen(path, "r");
    if (!file)
        return ERROR_NO_FILE;

    *added = 0;
    char word[WORD_MAX + 1];
    int rc = word_read(file, word);
    if (rc != SUCCESS)
    {
        if (fclose(file) != 0)
            return ERROR_DATA;
        return rc == END_OF_FILE ? SUCCESS : rc;
    }

    node_t *loaded;
    rc = tree_clone(*root, &loaded);
    while (rc == SUCCESS)
    {
        rc = tree_add(&loaded, word);
        if (rc == SUCCESS)
        {
            (*added)++;
            rc = word_read(file, word);
        }
    }
    if (fclose(file) != 0 && rc == END_OF_FILE)
        rc = ERROR_DATA;
    if (rc != END_OF_FILE)
    {
        tree_clear(loaded);
        return rc;
    }

    tree_clear(*root);
    *root = loaded;
    return SUCCESS;
}

int file_search(FILE *file, const char *word, size_t *comparisons)
{
    *comparisons = 0;
    char current[WORD_MAX + 1];
    int rc;
    while ((rc = word_read(file, current)) == SUCCESS)
    {
        (*comparisons)++;
        if (strcmp(current, word) == 0)
            return SUCCESS;
    }
    return rc == END_OF_FILE ? ERROR_NO_DATA : rc;
}

static int write_tree(FILE *out, const node_t *node)
{
    while (node)
    {
        for (size_t i = 0; i < node->quantity; i++)
            if (fprintf(out, "%s\n", node->word) < 0)
                return ERROR_DATA;

        if (node->left)
            node = node->left;
        else if (node->right)
            node = node->right;
        else
        {
            while (node->parent && (node->parent->right == node || !node->parent->right))
                node = node->parent;
            node = node->parent ? node->parent->right : NULL;
        }
    }
    return SUCCESS;
}

int dictionary_save(const char *path, const node_t *root)
{
    FILE *file = fopen(path, "w");
    if (!file)
        return ERROR_NO_FILE;
    int rc = write_tree(file, root);
    if (fclose(file) != 0)
        rc = ERROR_DATA;
    return rc;
}

static int write_dot(FILE *out, const node_t *root)
{
    fputs("digraph tree {\n"
        "  graph [rankdir=TB, charset=\"UTF-8\", ordering=out];\n"
        "  node [shape=box, style=rounded, fontname=\"sans-serif\"];\n"
        "  edge [fontname=\"sans-serif\"];\n", out);
    for (const node_t *node = tree_first(root); node; node = tree_next(node))
    {
        fprintf(out, "  \"n%p\" [label=\"", (const void *)node);
        for (const char *ch = node->word; *ch; ch++)
        {
            if (*ch == '"' || *ch == '\\')
                fputc('\\', out);
            fputc(*ch, out);
        }
        fprintf(out, " (%zu)\"];\n", node->quantity);
        if (node->left)
            fprintf(out, "  \"n%p\" -> \"n%p\" [label=\"L\"];\n",
                (const void *)node, (const void *)node->left);
        if (node->right)
            fprintf(out, "  \"n%p\" -> \"n%p\" [label=\"R\"];\n",
                (const void *)node, (const void *)node->right);
    }
    fputs("}\n", out);
    return ferror(out) ? ERROR_DATA : SUCCESS;
}

int dictionary_save_dot(const char *path, const node_t *root)
{
    FILE *file = fopen(path, "w");
    if (!file)
        return ERROR_NO_FILE;
    int rc = write_dot(file, root);
    if (fclose(file) != 0)
        rc = ERROR_DATA;
    return rc;
}

static int render_dot(FILE *out, const char *dot_path)
{
    posix_spawn_file_actions_t actions;
    if (posix_spawn_file_actions_init(&actions) != 0)
        return ERROR_GRAPHVIZ;

    int rc = posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, dot_path, O_RDONLY, 0);
    if (rc == 0)
        rc = posix_spawn_file_actions_adddup2(&actions, fileno(out), STDOUT_FILENO);

    pid_t child;
    char *args[] = { "dot", "-Tpng", NULL };
    extern char **environ;
    if (rc == 0)
        rc = posix_spawnp(&child, args[0], &actions, NULL, args, environ);
    posix_spawn_file_actions_destroy(&actions);
    if (rc != 0)
        return rc == ENOENT ? ERROR_NO_GRAPHVIZ : ERROR_GRAPHVIZ;

    int status;
    pid_t waited;
    do
        waited = waitpid(child, &status, 0);
    while (waited == -1 && errno == EINTR);
    if (waited == -1 || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
        return ERROR_GRAPHVIZ;
    return SUCCESS;
}

int dictionary_render_png(const char *dot_path, const char *png_path)
{
    FILE *file = fopen(png_path, "wb");
    if (!file)
        return ERROR_NO_FILE;
    int rc = render_dot(file, dot_path);
    if (fclose(file) != 0)
        rc = ERROR_DATA;
    return rc;
}
