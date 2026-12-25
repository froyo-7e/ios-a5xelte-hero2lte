#!/bin/sh
# Host-side test of the kernel's H4 framer (xnu patch 0416). Builds the real
# file out of the patch with the kernel includes stubbed, then runs checks
# under ASan/UBSan. Usage: tools/tests/bt_hci_framer_test.sh
set -e
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
# the new file is the '+' lines of the patch, minus the '+++' header
sed -n '/^+++ b\/bsd\/dev\/herolte_bt_hci.c/,$p' "$repo/xnu/patches/0416-herolte-bt-hci-framer.patch" \
  | sed '1d;/^@@/d;s/^+//' > "$tmp/herolte_bt_hci.c"
printf '#include <stdint.h>\n#include <string.h>\n#define bzero(p,n) memset((p),0,(n))\n' > "$tmp/stub_sys.h"
sed -e 's|#include <sys/param.h>|#include "stub_sys.h"|' -e '/#include <sys\/systm.h>/d' \
    -e '/#include <kern\/debug.h>/d' "$tmp/herolte_bt_hci.c" > "$tmp/framer_host.c"
cp "$here/bt_hci_framer_test.c" "$tmp/test.c"
cc -Wall -Wextra -fsanitize=address,undefined -g -I"$tmp" "$tmp/test.c" -o "$tmp/t"
"$tmp/t"
