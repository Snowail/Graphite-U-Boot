#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# This script does not fetch or redistribute the objects.
# Supply an independently obtained, licensed copy of the pinned upstream checkout.
set -euo pipefail
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
src=$(CDPATH= cd -- "$here/../uboot" && pwd)
upstream=${1:?usage: restore-vendor-inputs.sh LICENSED_UPSTREAM_CHECKOUT}
upstream=$(CDPATH= cd -- "$upstream" && pwd)
[[ "$(git -C "$upstream" rev-parse HEAD)" == 4686fb7f71d7a5f22a223b854fb0e5c291b48b48 ]]
(cd "$upstream"; sha256sum -c "$here/TF-A-upstream-opaque-object-SHA256SUMS")
while read -r digest path; do
    case "$path" in tf-a/plat/ecnt/*) ;; *) exit 2;; esac
    [[ -f "$upstream/$path" ]]
    install -D -m 0644 "$upstream/$path" "$src/$path"
done < "$here/TF-A-upstream-opaque-object-SHA256SUMS"
(cd "$src"; sha256sum -c "$here/TF-A-upstream-opaque-object-SHA256SUMS")
