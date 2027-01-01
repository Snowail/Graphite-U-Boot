#!/bin/sh
# SPDX-License-Identifier: GPL-2.0+
set -eu
root=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
mkdir -p "$tmp/include/net" "$tmp/include/linux" "$tmp/include/u-boot"
cp "$root/include/net/graphite-handoff.h" "$tmp/include/net/"
cat >"$tmp/include/linux/kernel.h" <<'EOF'
#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#define min_t(t,a,b) ((t)(a)<(t)(b)?(t)(a):(t)(b))
#define DIV_ROUND_UP(x,y) (((x)+(y)-1)/(y))
EOF
printf '#define malloc_cache_aligned malloc\n' >"$tmp/include/memalign.h"
printf 'static inline void schedule(void){}\n' >"$tmp/include/u-boot/schedule.h"
cat >"$tmp/include/u-boot/sha256.h" <<'EOF'
#include <openssl/sha.h>
#define SHA256_SUM_LEN 32
typedef SHA256_CTX sha256_context;
#define sha256_starts SHA256_Init
#define sha256_update SHA256_Update
#define sha256_finish(c,b) SHA256_Final(b,c)
EOF
cat >"$tmp/include/ubi_uboot.h" <<'EOF'
#include <stdbool.h>
#include <stddef.h>
#define UBI_DYNAMIC_VOLUME 3
#define UBI_STATIC_VOLUME 4
struct mtd_info{const char*name;unsigned long long size,offset;unsigned erasesize,writesize,oobsize;struct mtd_info*parent;};
#define mtd_is_partition(m) ((m)->parent!=NULL)
struct ubi_volume{const char*name;unsigned vol_type,vol_id,reserved_pebs,usable_leb_size;unsigned long long used_bytes;bool corrupted,upd_marker,updating,changing_leb;};
struct ubi_device{unsigned ro_mode,leb_size,vtbl_slots;struct mtd_info*mtd;struct ubi_volume*volumes[128];};
extern struct ubi_device *ubi_devices[];
int ubi_volume_read_quiet(char*,char*,long long,size_t);
int ubi_volume_write(char*,void*,long long,size_t);
EOF
cc -std=gnu11 -O2 -Wno-deprecated-declarations -I"$tmp/include" "$root/test/graphite-recovery/durable.c" -lcrypto -o "$tmp/durable"
"$tmp/durable"
