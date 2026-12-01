#include <assert.h>
#include <string.h>

#include "dictionary.h"
#include "return_codes.h"

static void expect(const node_t *node, const node_t *parent, const char *word, size_t quantity)
{
    assert(node && node->parent == parent);
    assert(strcmp(node->word, word) == 0 && node->quantity == quantity);
}

static void check_tree(void)
{
    node_t *root = NULL;
    size_t count;
    assert(tree_del(&root, "m") == ERROR_NO_DATA);
    assert(!tree_find(root, "m", &count) && count == 0);
    assert(tree_add(&root, "m") == SUCCESS);
    assert(tree_add(&root, "a") == SUCCESS);
    assert(tree_add(&root, "t") == SUCCESS);
    assert(tree_add(&root, "t") == SUCCESS);
    assert(tree_add(&root, "z") == SUCCESS);
    assert(tree_del(&root, "x") == ERROR_NO_DATA);
    assert(tree_del(&root, "m") == SUCCESS);
    expect(root, NULL, "t", 2);
    expect(root->left, root, "a", 1);
    expect(root->right, root, "z", 1);
    const node_t *node = tree_first(root);
    assert(node == root->left);
    assert(tree_next(node) == root);
    assert(tree_next(root) == root->right);
    assert(!tree_next(root->right));
    assert(tree_del(&root, "a") == SUCCESS && !root->left);
    assert(tree_del(&root, "t") == SUCCESS);
    expect(root, NULL, "z", 1);
    assert(tree_del(&root, "z") == SUCCESS && !root);

    assert(tree_add(&root, "m") == SUCCESS);
    assert(tree_add(&root, "a") == SUCCESS);
    assert(tree_add(&root, "z") == SUCCESS);
    assert(tree_add(&root, "s") == SUCCESS);
    assert(tree_add(&root, "u") == SUCCESS);
    assert(tree_del(&root, "m") == SUCCESS);
    expect(root, NULL, "s", 1);
    expect(root->right->left, root->right, "u", 1);
    assert(tree_find(root, "u", &count) == root->right->left && count == 3);
    tree_clear(root);
}

static void check_file(void)
{
    FILE *file = tmpfile();
    assert(file);
    fputs("  alpha\nbeta\talpha   gamma", file);
    rewind(file);
    size_t comparisons;
    assert(file_search(file, "beta", &comparisons) == SUCCESS && comparisons == 2);
    rewind(file);
    assert(file_search(file, "z", &comparisons) == ERROR_NO_DATA && comparisons == 4);
    fclose(file);

    file = tmpfile();
    assert(file);
    for (size_t i = 0; i < WORD_MAX; i++)
        fputc('a', file);
    fputc(' ', file);
    for (size_t i = 0; i <= WORD_MAX; i++)
        fputc('b', file);
    fputs(" end", file);
    rewind(file);
    char word[WORD_MAX + 1];
    assert(word_read(file, word) == SUCCESS && strlen(word) == WORD_MAX);
    assert(word_read(file, word) == ERROR_INVALID_INPUT);
    assert(word_read(file, word) == SUCCESS && strcmp(word, "end") == 0);
    assert(word_read(file, word) == END_OF_FILE);
    fclose(file);
}

int main(void)
{
    check_tree();
    check_file();
    return 0;
}
