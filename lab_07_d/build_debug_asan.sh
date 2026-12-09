#!/bin/bash
set -eu
cd "$(dirname "$0")"
cc *.c -std=c99 -Wall -Werror -Wextra -Wpedantic -Wvla -O0 -g -fsanitize=address,undefined -fno-omit-frame-pointer -o app.exe -lm
