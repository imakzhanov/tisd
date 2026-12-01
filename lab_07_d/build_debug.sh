#!/bin/bash
set -eu
cd "$(dirname "$0")"
cc *.c -std=c99 -Wall -Werror -Wextra -Wpedantic -Wvla -O0 -g -o app.exe -lm
