#include <assert.h>
#include <string.h>

#include "catalog.h"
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

static int check_avl(const node_t *node, const node_t *parent, const char *low, const char *high)
{
    if (!node)
        return 0;
    assert(node->parent == parent);
    assert(!low || strcmp(low, node->word) < 0);
    assert(!high || strcmp(node->word, high) < 0);
    int l = check_avl(node->left, node, low, node->word);
    int r = check_avl(node->right, node, node->word, high);
    assert(abs(l - r) <= 1);
    assert(avl_height(node) == 1 + (l > r ? l : r));
    return avl_height(node);
}

static void check_rotations(void)
{
    const char *orders[] = {"abc", "cba", "acb", "cab"};
    for (size_t i = 0; i < 4; i++)
    {
        node_t *root = NULL;
        for (size_t j = 0; j < 3; j++)
        {
            char word[] = {orders[i][j], 0};
            assert(avl_add(&root, word) == SUCCESS);
        }
        expect(root, NULL, "b", 1);
        assert(check_avl(root, NULL, NULL, NULL) == 2);
        tree_clear(root);
    }
    node_t *root = NULL;
    for (unsigned i = 0; i < 101; i++)
    {
        char word[8];
        snprintf(word, sizeof(word), "%03u", i);
        assert(avl_add(&root, word) == SUCCESS);
    }
    for (unsigned i = 0; i < 101; i++)
    {
        char word[8];
        snprintf(word, sizeof(word), "%03u", (19*i)%101);
        assert(avl_del(&root, word) == SUCCESS);
        check_avl(root, NULL, NULL, NULL);
    }
    assert(!root);
}

static void check_hash(hash_method method)
{
    hash_table t;
    size_t cmp;
    assert(hash_init(&t, 3, method, HASH_SUM) == SUCCESS);
    assert(hash_add(&t, "a", &cmp) == SUCCESS && cmp == 0);
    assert(hash_add(&t, "d", &cmp) == SUCCESS && cmp == 1);
    assert(hash_add(&t, "g", &cmp) == SUCCESS && cmp == 2);
    assert(hash_mean(&t) == 2.0);
    assert(!hash_find(&t, "j", &cmp) && cmp == 3);
    hash_remove(&t, "d", 0);
    assert(hash_add(&t, "g", &cmp) == SUCCESS && t.count == 2);
    assert(hash_find(&t, "g", &cmp) == 2);
    assert(hash_add(&t, "j", &cmp) == SUCCESS && t.count == 3);
    assert(hash_add(&t, "m", &cmp) == SUCCESS && t.count == 4);
    assert(t.capacity == (method == HASH_QUADRATIC ? 7u : 3u));
    hash_table copy;
    assert(hash_copy(&t, &copy) == SUCCESS);
    assert(hash_rebuild(&t, 11, HASH_WEIGHTED_SUM) == SUCCESS);
    hash_remove(&copy, "g", 0);
    assert(hash_find(&t, "g", &cmp) == 2);
    assert(!hash_find(&copy, "g", &cmp));
    hash_clear(&copy);
    hash_clear(&t);
}

static void check_word_addresses(void)
{
    hash_table t;
    size_t comparisons;
    assert(hash_init(&t, 11, HASH_QUADRATIC, HASH_SUM) == SUCCESS);
    assert(hash_add(&t, "ab", &comparisons) == SUCCESS && comparisons == 0);
    assert(hash_add(&t, "ba", &comparisons) == SUCCESS && comparisons == 1);
    assert(hash_add(&t, "c`", &comparisons) == SUCCESS && comparisons == 2);
    assert(hash_add(&t, "d_", &comparisons) == SUCCESS && comparisons == 3);
    assert(!strcmp(t.data.slots[8].word, "ab"));
    assert(!strcmp(t.data.slots[9].word, "ba"));
    assert(!strcmp(t.data.slots[7].word, "c`"));
    assert(!strcmp(t.data.slots[1].word, "d_"));
    assert(hash_rebuild(&t, 11, HASH_WEIGHTED_SUM) == SUCCESS);
    assert(!strcmp(t.data.slots[7].word, "ab"));
    assert(!strcmp(t.data.slots[6].word, "ba"));
    hash_clear(&t);

    assert(hash_init(&t, 11, HASH_LINEAR, HASH_SUM) == SUCCESS);
    assert(hash_add(&t, "ab", &comparisons) == SUCCESS && comparisons == 0);
    assert(hash_add(&t, "ba", &comparisons) == SUCCESS && comparisons == 1);
    assert(hash_add(&t, "c`", &comparisons) == SUCCESS && comparisons == 2);
    assert(!strcmp(t.data.slots[8].word, "ab"));
    assert(!strcmp(t.data.slots[9].word, "ba"));
    assert(!strcmp(t.data.slots[10].word, "c`"));
    hash_clear(&t);
}

static void check_catalog_rebuild(void)
{
    const size_t limits[] = {1, 1};
    catalog c;
    assert(catalog_init(&c, 3, 3, limits) == SUCCESS);
    assert(c.tables[0].function == HASH_DIVISION && c.tables[1].function == HASH_DIVISION);
    assert(catalog_add(&c, "a") == SUCCESS);
    assert(catalog_add(&c, "d") == SUCCESS);
    for (size_t i = 0; i < 2; i++)
    {
        size_t comparisons;
        assert(c.tables[i].capacity == 7 && c.tables[i].function == HASH_DIVISION);
        assert(hash_find(&c.tables[i], "a", &comparisons) == 1);
        assert(hash_find(&c.tables[i], "d", &comparisons) == 1);
    }
    catalog_clear(&c);
}

int main(void)
{
    check_tree();
    check_file();
    check_rotations();
    check_word_addresses();
    check_hash(HASH_CHAINS);
    check_hash(HASH_QUADRATIC);
    check_catalog_rebuild();
    return 0;
}
