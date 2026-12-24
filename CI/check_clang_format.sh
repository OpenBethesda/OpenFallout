#!/bin/bash -ex

set -o pipefail

# The pinned version (CI/clang-format-version.txt) through uvx, as hk.pkl does; CLANG_FORMAT=<path> overrides it.
CLANG_FORMAT="${CLANG_FORMAT:-$(uvx --quiet --from "clang-format==$(cat "$(dirname "$0")/clang-format-version.txt")" python -c 'import shutil; print(shutil.which("clang-format"))')}"
git ls-files -- ':(exclude)extern/' '*.cpp' '*.hpp' '*.h' |
    xargs -I '{}' -P "$(sysctl -n hw.logicalcpu)" bash -ec "\"${CLANG_FORMAT:?}\" --dry-run -Werror \"\${0:?}\" &> /dev/null || \"${CLANG_FORMAT:?}\" \"\${0:?}\" | git diff --color=always --no-index \"\${0:?}\" -" '{}' ||
    ( echo "clang-format differences detected"; exit -1 )
