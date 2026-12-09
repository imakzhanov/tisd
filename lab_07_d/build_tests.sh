#!/bin/bash
set -eu
cd "$(dirname "$0")"
bash build_debug_asan.sh
