#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
test_dir=$(mktemp -d)
trap 'rm -rf "$test_dir"' EXIT
cc -std=c99 -Wall -Wextra -Werror -Wpedantic -g -fsanitize=address,undefined \
    -I . tree.c hash.c catalog.c dictionary.c func_tests/check.c -o "$test_dir/check"
"$test_dir/check"
echo "Проверки деревьев, хеш-таблиц, чтения слов и памяти пройдены."
