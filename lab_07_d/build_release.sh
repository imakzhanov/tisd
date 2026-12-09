#!/bin/bash
set -eu
cd "$(dirname "$0")"
cc *.c -std=c99 -Wall -Werror -Wextra -Wpedantic -Wvla -O2 -o app.exe -lm
