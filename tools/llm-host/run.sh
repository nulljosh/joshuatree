#!/usr/bin/env bash
# Builds the Pi's language model code for this computer: tools/llm-host/run.sh OUT   (run.c says how to use it)
set -euo pipefail
cd "$(dirname "$0")/../.."
clang -O2 -Wall -Wextra -DLLM_HOST ${CFLAGS:-} tools/llm-host/run.c arch/arm64/llm.c -lpthread -lm -o "$1"
