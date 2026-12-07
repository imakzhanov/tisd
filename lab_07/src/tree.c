#include "tree.h"

#include <stdlib.h>
#include <string.h>

// Возвращает сохранённую высоту узла или ноль для пустой ветви.
static int height(const node_t *node)
{
    return node ? node->height : 0;
}

// Пересчитывает высоту узла по высотам его детей.
static void update_height(node_t *node)
{
    int left = height(node->left);
    int right = height(node->right);
    node->height = 1 + (left > right ? left : right);
}

// Поворачивает поддерево вправо и возвращает его новый корень.
static node_t *rotate_right(node_t *root)
{
    node_t *left = root->left;
    root->left = left->right;
    left->right = root;
    update_height(root);
    update_height(left);
    return left;
}

// Поворачивает поддерево влево и возвращает его новый корень.
static node_t *rotate_left(node_t *root)
{
    node_t *right = root->right;
    root->right = right->left;
    right->left = root;
    update_height(root);
    update_height(right);
    return right;
}

// Восстанавливает баланс АВЛ после изменения поддерева.
static node_t *rebalance(node_t *root)
{
    update_height(root);
    int balance = height(root->left) - height(root->right);
    if (balance > 1)
    {
        if (height(root->left->right) > height(root->left->left))
            root->left = rotate_left(root->left);
        return rotate_right(root);
    }
    if (balance < -1)
    {
        if (height(root->right->left) > height(root->right->right))
            root->right = rotate_right(root->right);
        return rotate_left(root);
    }
    return root;
}

// Создаёт узел с копией слова и записывает его адрес в ссылку.
static int new_node(node_t **link, const char *word)
{
    node_t *node = malloc(sizeof(*node));
    if (!node)
        return MEMORY_ERROR;
    size_t bytes = strlen(word) + 1;
    char *copy = malloc(bytes);
    if (!copy)
    {
        free(node);
        return MEMORY_ERROR;
    }
    memcpy(copy, word, bytes);
    *node = (node_t){.word = copy, .count = 1, .height = 1};
    *link = node;
    return OK;
}

// Либо производит обычную вставку в бинарное дерево поиска, либо рекурсивную с балансировкой для авл
int tree_insert(node_t **root, const char *word, int avl)
{
    if (!avl)
    {
        while (*root)
        {
            int cmp = strcmp(word, (*root)->word);
            if (!cmp)
            {
                ++(*root)->count;
                return OK;
            }
            root = cmp < 0 ? &(*root)->left : &(*root)->right;
        }
    }

    node_t *node = *root;
    if (!node)
        return new_node(root, word);

    int cmp = strcmp(word, node->word);
    if (!cmp)
    {
        ++node->count;
        return OK;
    }

    int rc = tree_insert(cmp < 0 ? &node->left : &node->right, word, 1);
    if (rc == OK)
        *root = rebalance(node);
    return rc;
}

// Ищет точное слово и считает количество сравнений 
const node_t *tree_find(const node_t *root, const char *word, size_t *comparisons)
{
    while (root)
    {
        int cmp = strcmp(word, root->word);
        if (comparisons)
            ++*comparisons;
        if (!cmp)
            return root;
        root = cmp < 0 ? root->left : root->right;
    }
    return NULL;
}

// Находит любое слово с заданным началом
const node_t *tree_find_prefix(const node_t *root, const char *letter, size_t length)
{
    while (root)
    {
        int cmp = strncmp(letter, root->word, length);
        if (!cmp)
            return root;
        root = cmp < 0 ? root->left : root->right;
    }
    return NULL;
}

// Отсоединяет и возвращает узел с наименьшим словом.
static node_t *detach_min(node_t **root, int avl)
{
    if (!avl)
        while ((*root)->left)
            root = &(*root)->left;

    node_t *node = *root;
    if (!node->left)
    {
        *root = node->right;
        return node;
    }

    node_t *minimum = detach_min(&node->left, 1);
    *root = rebalance(node);
    return minimum;
}

// удаляет найденный узел
static size_t remove_node(node_t **root, int avl, int all)
{
    node_t *node = *root;
    if (!all && node->count > 1)
    {
        --node->count;
        return 1;
    }

    if (!node->left)
        *root = node->right;
    else if (!node->right)
        *root = node->left;
    else
    {
        node_t *successor = detach_min(&node->right, avl);
        successor->left = node->left;
        successor->right = node->right;
        *root = avl ? rebalance(successor) : successor;
    }

    size_t removed = node->count;
    free(node->word);
    free(node);
    return removed;
}

// Удаляет одно вхождение или все вхождения и обновляет баланс АВЛ.
size_t tree_remove(node_t **root, const char *word, int avl, int all, size_t *comparisons)
{
    while (*root)
    {
        node_t *node = *root;
        int cmp = strcmp(word, node->word);
        if (comparisons)
            ++*comparisons;
        if (!cmp)
            return remove_node(root, avl, all);

        node_t **child = cmp < 0 ? &node->left : &node->right;
        if (avl)
        {
            size_t removed = tree_remove(child, word, 1, all, comparisons);
            if (removed)
                *root = rebalance(node);
            return removed;
        }
        root = child;
    }
    return 0;
}

// Рекурсивно считает размер узлов и строк поддерева.
static size_t branch_memory(const node_t *root)
{
    return root ? sizeof(*root) + strlen(root->word) + 1 +
                  branch_memory(root->left) + branch_memory(root->right) : 0;
}

// Считает память дерева вместе с указателем на корень.
size_t tree_memory(const node_t *root)
{
    return sizeof(root) + branch_memory(root);
}

// Рекурсивно освобождает поддеревья, затем строку и сам узел.
void tree_clear(node_t **root)
{
    node_t *node = *root;
    if (!node)
        return;

    tree_clear(&node->left);
    tree_clear(&node->right);
    free(node->word);
    free(node);
    *root = NULL;
}
