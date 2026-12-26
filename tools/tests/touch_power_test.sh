#!/bin/sh
# Host-side test of herolte_touch_power() (xnu patch 0418) against a mock PMIC
# and a mock poll thread; the code is taken from the patch itself.
set -e
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
sed -n '/herotouchsleep-begin/,/herotouchsleep-end/s/^+//p' \
    "$repo/xnu/patches/0418-herolte-touch-sleep-bt-framer-fixes.patch" > "$tmp/touch_fn.c"
[ -s "$tmp/touch_fn.c" ]
cp "$here/touch_power_test.c" "$tmp/test.c"
if command -v clang >/dev/null; then
    clang -fsyntax-only $(cat "$here/xnu_warnflags") -Wno-unused-function "$tmp/test.c" -DKERNEL_PART_ONLY -I"$tmp"
fi
cc -Wall -Wextra -fsanitize=address,undefined -g -I"$tmp" "$tmp/test.c" -o "$tmp/t"
"$tmp/t"
