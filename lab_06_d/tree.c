#define _POSIX_C_SOURCE 200809L

#include <string.h>

#include "tree.h"
#include "return_codes.h"

static int node_create(node_t **link, node_t *parent, const char *word)
{
    node_t *node = malloc(sizeof(*node));
    if (!node)
        return ERROR_ALLOC_MEMORY;

    node->word = strdup(word);
    if (!node->word)
    {
        free(node);
        return ERROR_ALLOC_MEMORY;
    }

    node->quantity = 1;
    node->parent = parent;
    node->left = NULL;
    node->right = NULL;
    *link = node;
    return SUCCESS;
}

int tree_add(node_t **root, const char *word)
{
    node_t **link = root;
    node_t *parent = NULL;
    while (*link)
    {
        node_t *cur = *link;
        int cmp = strcmp(cur->word, word);
        if (cmp == 0)
        {
            cur->quantity++;
            return SUCCESS;
        }
        parent = cur;
        link = cmp < 0 ? &cur->right : &cur->left;
    }
    return node_create(link, parent, word);
}

int tree_clone(const node_t *root, node_t **copy)
{
    *copy = NULL;
    node_t *parent = NULL;
    node_t **link = copy;
    while (root)
    {
        int rc = node_create(link, parent, root->word);
        if (rc != SUCCESS)
        {
            tree_clear(*copy);
            *copy = NULL;
            return rc;
        }
        parent = *link;
        parent->quantity = root->quantity;
        if (root->left)
        {
            root = root->left;
            link = &parent->left;
        }
        else
        {
            if (!root->right)
            {
                while (root->parent && (root->parent->right == root || !root->parent->right))
                {
                    root = root->parent;
                    parent = parent->parent;
                }
                root = root->parent;
                parent = parent->parent;
            }
            if (!root)
                break;
            root = root->right;
            link = &parent->right;
        }
    }
    return SUCCESS;
}

int tree_del(node_t **root, const char *word)
{
    if (*root == NULL)
        return ERROR_NO_DATA;

    node_t *cur = *root;
    int prev_cmp = 0;
    int cmp = strcmp(cur->word, word);
    while (cmp != 0)
    {
        if (cmp < 0)
        {
            if (cur->right)
                cur = cur->right;
            else
                break;
        }
        else
        {
            if (cur->left)
                cur = cur->left;
            else
                break;
        }
        prev_cmp = cmp;
        cmp = strcmp(cur->word, word);
    }
    if (cmp != 0)
        return ERROR_NO_DATA;

    if (cur->right == NULL && cur->left == NULL)
    {
        free(cur->word);
        if (!cur->parent)
            *root = NULL;
        else
            if (prev_cmp < 0)
                cur->parent->right = NULL;
            else
                cur->parent->left = NULL;
        free(cur);
    }
    else
    if (cur->right == NULL)
    {
        free(cur->word);
        if (!cur->parent)
            *root = cur->left;
        else
            if (prev_cmp < 0)
                cur->parent->right = cur->left;
            else
                cur->parent->left = cur->left;
        cur->left->parent = cur->parent;
        free(cur);
    }
    else
    if (cur->left == NULL)
    {
        free(cur->word);
        if (!cur->parent)
            *root = cur->right;
        else
            if (prev_cmp < 0)
                cur->parent->right = cur->right;
            else
                cur->parent->left = cur->right;
        cur->right->parent = cur->parent;
        free(cur);
    }
    else
    {
        free(cur->word);
        node_t *smallest_right = cur->right;
        for (; smallest_right->left != NULL; smallest_right = smallest_right->left);
        cur->word = smallest_right->word;
        cur->quantity = smallest_right->quantity;
        if (smallest_right->parent == cur)
        {
            if (smallest_right->right != NULL)
            {
                smallest_right->parent->right = smallest_right->right;
                smallest_right->right->parent = smallest_right->parent;
            }
            else
            {
                smallest_right->parent->right = NULL;
            }
        }
        else
        {
            if (smallest_right->right != NULL)
            {
                smallest_right->parent->left = smallest_right->right;
                smallest_right->right->parent = smallest_right->parent;
            }
            else
            {
                smallest_right->parent->left = NULL;
            }
        }
        free(smallest_right);
    }
    return SUCCESS;
}

const node_t *tree_find(const node_t *root, const char *word, size_t *comparisons)
{
    *comparisons = 0;
    while (root)
    {
        (*comparisons)++;
        int cmp = strcmp(root->word, word);
        if (cmp == 0)
            return root;
        root = cmp < 0 ? root->right : root->left;
    }
    return NULL;
}

const node_t *tree_first(const node_t *root)
{
    while (root && root->left)
        root = root->left;
    return root;
}

const node_t *tree_next(const node_t *node)
{
    if (node->right)
        return tree_first(node->right);
    while (node->parent && node->parent->right == node)
        node = node->parent;
    return node->parent;
}

void tree_traverse(const node_t *root, tree_order order, void (*visit)(const node_t *))
{
    if (!root)
        return;

    const node_t *boundary = root->parent;
    const node_t *previous = boundary;
    const node_t *node = root;
    while (node != boundary)
    {
        const node_t *next;
        if (previous == node->parent)
        {
            if (order == TREE_PREORDER)
                visit(node);
            if (node->left)
                next = node->left;
            else
            {
                if (order == TREE_INORDER)
                    visit(node);
                if (node->right)
                    next = node->right;
                else
                {
                    if (order == TREE_POSTORDER)
                        visit(node);
                    next = node->parent;
                }
            }
        }
        else if (previous == node->left)
        {
            if (order == TREE_INORDER)
                visit(node);
            if (node->right)
                next = node->right;
            else
            {
                if (order == TREE_POSTORDER)
                    visit(node);
                next = node->parent;
            }
        }
        else
        {
            if (order == TREE_POSTORDER)
                visit(node);
            next = node->parent;
        }
        previous = node;
        node = next;
    }
}

void tree_clear(node_t *root)
{
    while (root)
    {
        if (root->left)
            root = root->left;
        else if (root->right)
            root = root->right;
        else
        {
            node_t *parent = root->parent;
            if (parent)
            {
                if (parent->left == root)
                    parent->left = NULL;
                else
                    parent->right = NULL;
            }
            free(root->word);
            free(root);
            root = parent;
        }
    }
}
