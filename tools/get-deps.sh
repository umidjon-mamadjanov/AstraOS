#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEPS_DIR="$ROOT_DIR/build/deps"
LIMINE_DIR="$DEPS_DIR/limine"
HEADER="$DEPS_DIR/limine.h"

mkdir -p "$DEPS_DIR"

if [[ ! -d "$LIMINE_DIR/.git" ]]; then
    git clone --depth=1 --branch=v9.x-binary \
        https://github.com/limine-bootloader/limine.git "$LIMINE_DIR"
fi

# The binary branch contains the boot images and source for the host-side
# 'limine' installer utility, but does not include that utility prebuilt.
if [[ ! -x "$LIMINE_DIR/limine" ]]; then
    make -C "$LIMINE_DIR" CC=clang
fi

if [[ ! -x "$LIMINE_DIR/limine" ]]; then
    echo "Failed to build the Limine host utility." >&2
    exit 1
fi

if [[ ! -f "$HEADER" ]]; then
    curl --fail --location --silent --show-error \
        https://raw.githubusercontent.com/limine-bootloader/limine-protocol/trunk/include/limine.h \
        --output "$HEADER"
fi

echo "AstraOS build dependencies are ready."
