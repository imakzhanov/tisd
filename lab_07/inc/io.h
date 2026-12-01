#ifndef IO_H
#define IO_H

#include <stdio.h>
#include "tree.h"

int read_choice(void);
int read_file_path(char path[PATH_CAPACITY]);
int read_key(char word[WORD_CAPACITY], int single_letter);
int read_number(const char *prompt, size_t min, size_t max, size_t *number);
int file_read_word(FILE *file, char word[WORD_CAPACITY], int *has_word);
void print_tree(const node_t *root, int avl);
int export_tree_dot(const node_t *root, const char *path, int avl);
int export_tree_png(const node_t *root, int avl);
void print_error(int rc);

#endif
