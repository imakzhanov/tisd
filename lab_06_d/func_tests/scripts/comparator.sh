#!/bin/bash
set -eu
filter()
{
    sed -E '/^[[:space:]]*$/d; /^([0-9]|10)\. /d; s/, [0-9]+\.[0-9]+ мкс\././' "$1"
}
diff -u <(filter "$1") <(filter "$2")
