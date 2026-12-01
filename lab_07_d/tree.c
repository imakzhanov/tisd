#define _POSIX_C_SOURCE 200809L

#include <string.h>

#include "tree.h"
#include "return_codes.h"

typedef struct
{
    node_t base;
    int height;
} avl_node;

size_t avl_node_size(void)
{
    return sizeof(avl_node);
}

int avl_height(const node_t *node)
{
    return node ? ((const avl_node *)node)->height : 0;
}

static void update_height(node_t *node)
{
    int left = avl_height(node->left);
    int right = avl_height(node->right);
    ((avl_node *)node)->height = 1 + (left > right ? left : right);
}

static void replace_child(node_t **root, node_t *old, node_t *next)
{
    node_t *parent = old->parent;
    if (!parent)
        *root = next;
    else if (parent->left == old)
        parent->left = next;
    else
        parent->right = next;
    if (next)
        next->parent = parent;
}

static node_t *rotate(node_t **root, node_t *top, int left)
{
    node_t *pivot = left ? top->right : top->left;
    node_t *middle = left ? pivot->left : pivot->right;
    replace_child(root, top, pivot);
    if (left)
    {
        top->right = middle;
        pivot->left = top;
    }
    else
    {
        top->left = middle;
        pivot->right = top;
    }
    if (middle)
        middle->parent = top;
    top->parent = pivot;
    update_height(top);
    update_height(pivot);
    return pivot;
}

typedef struct
{
    uint64_t (*clock_ns)(void);
    avl_balance_sample sample;
} balance_timer;

static void rebalance(node_t **root, node_t *node, balance_timer *timer)
{
    uint64_t start = 0;
    int started = 0;
    size_t ancestors = 0, rotations = 0;
    while (node)
    {
        if (timer)
            ancestors++;
        int previous_height = avl_height(node);
        update_height(node);
        int balance = avl_height(node->right) - avl_height(node->left);
        if (timer && !started && (balance > 1 || balance < -1))
        {
            start = timer->clock_ns();
            started = 1;
        }
        if (balance > 1)
        {
            if (avl_height(node->right->left) > avl_height(node->right->right))
            {
                rotate(root, node->right, 0);
                if (timer)
                    rotations++;
            }
            node = rotate(root, node, 1);
            if (timer)
                rotations++;
        }
        else if (balance < -1)
        {
            if (avl_height(node->left->right) > avl_height(node->left->left))
            {
                rotate(root, node->left, 1);
                if (timer)
                    rotations++;
            }
            node = rotate(root, node, 0);
            if (timer)
                rotations++;
        }
        if (avl_height(node) == previous_height)
            break;
        node = node->parent;
    }
    if (started)
        timer->sample.elapsed = timer->clock_ns() - start;
    if (timer)
    {
        timer->sample.ancestors = ancestors;
        timer->sample.rotations = rotations;
    }
}

static int node_create(node_t **link, node_t *parent, const char *word, int balanced)
{
    node_t *node = malloc(balanced ? sizeof(avl_node) : sizeof(*node));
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
    if (balanced)
        ((avl_node *)node)->height = 1;
    *link = node;
    return SUCCESS;
}

static int insert(node_t **root, const char *word, int balanced, balance_timer *timer)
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
    int rc = node_create(link, parent, word, balanced);
    if (rc == SUCCESS && balanced)
        rebalance(root, parent, timer);
    return rc;
}

static int clone_nodes(const node_t *root, node_t **copy, int balanced)
{
    *copy = NULL;
    node_t *parent = NULL;
    node_t **link = copy;
    while (root)
    {
        int rc = node_create(link, parent, root->word, balanced);
        if (rc != SUCCESS)
        {
            tree_clear(*copy);
            *copy = NULL;
            return rc;
        }
        parent = *link;
        parent->quantity = root->quantity;
        if (balanced)
            ((avl_node *)parent)->height = avl_height(root);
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

int tree_clone(const node_t *root, node_t **copy)
{
    return clone_nodes(root, copy, 0);
}

int avl_clone(const node_t *root, node_t **copy)
{
    return clone_nodes(root, copy, 1);
}

int tree_add(node_t **root, const char *word)
{
    return insert(root, word, 0, NULL);
}

int avl_add(node_t **root, const char *word)
{
    return insert(root, word, 1, NULL);
}

int avl_add_timed(node_t **root, const char *word, uint64_t (*clock_ns)(void), avl_balance_sample *sample)
{
    balance_timer timer = { .clock_ns = clock_ns };
    int rc = insert(root, word, 1, &timer);
    *sample = timer.sample;
    return rc;
}

static int erase(node_t **root, const char *word, int balanced)
{
    node_t *node = *root;
    while (node)
    {
        int cmp = strcmp(node->word, word);
        if (!cmp)
            break;
        node = cmp < 0 ? node->right : node->left;
    }
    if (!node)
        return ERROR_NO_DATA;
    if (node->left && node->right)
    {
        node_t *successor = node->right;
        while (successor->left)
            successor = successor->left;
        char *removed = node->word;
        node->word = successor->word;
        node->quantity = successor->quantity;
        successor->word = removed;
        node = successor;
    }
    node_t *parent = node->parent;
    replace_child(root, node, node->left ? node->left : node->right);
    free(node->word);
    free(node);
    if (balanced)
        rebalance(root, parent, NULL);
    return SUCCESS;
}

int tree_del(node_t **root, const char *word)
{
    return erase(root, word, 0);
}

int avl_del(node_t **root, const char *word)
{
    return erase(root, word, 1);
}

const node_t *tree_find(const node_t *root, const char *word, size_t *comparisons)
{
    size_t count = 0;
    while (root)
    {
        count++;
        int cmp = strcmp(root->word, word);
        if (cmp == 0)
            break;
        root = cmp < 0 ? root->right : root->left;
    }
    *comparisons = count;
    return root;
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
