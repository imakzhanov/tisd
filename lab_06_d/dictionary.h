#ifndef DICTIONARY_H
#define DICTIONARY_H

#include <stdio.h>
#include "tree.h"

#define WORD_MAX 127

int word_read(FILE *file, char word[WORD_MAX + 1]);
int dictionary_import(const char *path, node_t **root, size_t *added);
int file_search(FILE *file, const char *word, size_t *comparisons);
int dictionary_save(const char *path, const node_t *root);
int dictionary_save_dot(const char *path, const node_t *root);
int dictionary_render_png(const char *dot_path, const char *png_path);

#endif
