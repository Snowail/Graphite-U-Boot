#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Local, offline reproduction for standard Nokia XG-040G-MD (AN7581).
# This never touches a device or signs an update. It is intentionally board-exact.
set -euo pipefail
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
src=$(CDPATH= cd -- "$here/../uboot" && pwd)
mbed=$(CDPATH= cd -- "$here/../mbedtls" && pwd)
(cd "$src"; sha256sum -c "$here/TF-A-upstream-opaque-object-SHA256SUMS") || { echo "Supply the pinned externally licensed vendor inputs using restore-vendor-inputs.sh before building." >&2; exit 3; }
out=${1:?usage: build-md-1.0.0.sh NEW_OUTPUT_DIR [--with-unqualified-preloader]}
mode=${2:-}
[[ -z "$mode" || "$mode" == --with-unqualified-preloader ]] || exit 2
mkdir -- "$out"
out=$(CDPATH= cd -- "$out" && pwd)
export LC_ALL=C TZ=UTC SOURCE_DATE_EPOCH=1798734762
cross=${CROSS_COMPILE:-aarch64-linux-gnu-}
arm32=${ARM32_CROSS_COMPILE:-arm-none-eabi-}
jobs=${BUILD_JOBS:-4}
tools="$out/host-tools"
ub="$out/u-boot"
tfa="$out/tf-a"
mkdir -p "$tools" "$ub"
cp -a "$src/tools/lzma-sdk-4.65" "$tools/"
make -C "$tools/lzma-sdk-4.65/CPP/7zip/Compress/LZMA_Alone" -f makefile.gcc lzma_alone
cp "$tools/lzma-sdk-4.65/CPP/7zip/Compress/LZMA_Alone/lzma_alone" "$tools/lzma"
cp "$here/nokia-md-1.0.0.config" "$ub/.config"
make -C "$src" O="$ub" CROSS_COMPILE="$cross" olddefconfig
cmp "$here/nokia-md-1.0.0.config" "$ub/.config"
make -C "$src" O="$ub" CROSS_COMPILE="$cross" -j"$jobs"
"$tools/lzma" e "$ub/u-boot.bin" "$out/u-boot.lzma"
cp -a "$src/tf-a" "$tfa"
atf=(PLAT=en7523 CONFIG_ECNT=1 TCSUPPORT_OPENWRT=1 TCSUPPORT_ATF_UNOPEN=0 TCSUPPORT_CPU_EN7581=1 TCSUPPORT_CPU_EN7523=1 TCSUPPORT_CPU_ARMV8=1 TCSUPPORT_UBOOT_64BIT=1 TCSUPPORT_UBOOT=1 TCSUPPORT_BL2_OPTIMIZATION=1 "MBEDTLS_DIR=$mbed" "TOOLS_DIR=$tools" BUILD_STRING=Graphite-1.0.0-8b7cb4ea7e91)
make -C "$tfa" -j"$jobs" CROSS_COMPILE="$cross" ARCH=aarch64 "${atf[@]}" bl31
cp "$tfa/build/en7523/release/bl31.bin" "$out/bl31.bin"
"$tools/lzma" e "$out/bl31.bin" "$out/bl31.lzma"
cat "$here/EthMD32.dm.bin" "$here/EthMD32.DSP.bin" > "$out/phy.bin"
python3 "$here/pack-stage2.py" "$out/bl31.lzma" "$out/u-boot.lzma" "$out/phy.bin" "$out/an7581-nokia-xg-040g-md-bl31-u-boot.fip"
(cd "$out"; printf '%s  %s\n' 0e750f568259549d4cd8acba6a270f748f8051fcda468c26731171f85ee6ebad an7581-nokia-xg-040g-md-bl31-u-boot.fip | sha256sum -c -)
# Reproduce the raw UBI bootstrap offline; unqualified, not an updater FIP.
rustc --edition=2021 -O "$here/build-bootstrap.rs" -o "$tools/build-bootstrap"
"$tools/build-bootstrap" "$out/an7581-nokia-xg-040g-md-bl31-u-boot.fip" "$out/bootstrap.ubi"
python3 "$here/verify-bootstrap.py" --bootstrap "$out/bootstrap.ubi" --fip "$out/an7581-nokia-xg-040g-md-bl31-u-boot.fip" --bootstrap-sha256 854f5b177003cec59fe5341518950824b31842731601b959b7e829668a29799d --fip-sha256 0e750f568259549d4cd8acba6a270f748f8051fcda468c26731171f85ee6ebad
if [[ "$mode" == --with-unqualified-preloader ]]; then
    make -C "$tfa" CROSS_COMPILE="$cross" ARCH=aarch64 "${atf[@]}" clean
    for stage in 21 22 23; do
        flag="IMAGE_BL$stage=1"
        make -C "$tfa" -j"$jobs" CROSS_COMPILE="$cross" ARM32TOOLCHAIN_BASE="$arm32" ARCH=aarch32 "$flag" "${atf[@]}" bl2
        if [[ "$stage" != 23 ]]; then
            make -C "$tfa" CROSS_COMPILE="$cross" ARM32TOOLCHAIN_BASE="$arm32" ARCH=aarch32 "$flag" "${atf[@]}" clean
        fi
    done
    cc -DFLASH_TABLE_OPEN -DTCSUPPORT_BL2_OPTIMIZATION -I"$tfa/plat/ecnt/en7523/include" -o "$tools/airoha-atf-gen-flash-table" "$tfa/plat/ecnt/common/drivers/flash/spi_nand_flash_table.c"
    (cd "$tfa"; "$tools/airoha-atf-gen-flash-table")
    "$tools/lzma" e "$tfa/flash_table.bin" "$tfa/flash_table.lzma"
    sh "$src/scripts/airoha_pack_bl2.sh" "$tfa/bl21.bin" "$tfa/bl22.lzma" "$tfa/bl23.lzma" "$tfa/flash_table.lzma" "$out/bl2.bin"
    make -C "$tfa/tools/fiptool" -j"$jobs"
    "$tfa/tools/fiptool/fiptool" create --align 1024 --tb-fw "$out/bl2.bin" "$out/source-built-unsigned-preloader.bin"
    sh "$src/scripts/airoha_pack_firstblock.sh" "$out/source-built-unsigned-preloader.bin" "$out/source-built-unsigned-firstblock.bin"
    (cd "$out"; printf '%s  %s\n' 189614dee8b384829bf6c6df9b0d0723a5b6332b78e3594838dc11d1c4648d09 bl2.bin 01fcf4f19761198387f2125de19eec10b16fa41c9ef05c7ec32d01183dc99972 source-built-unsigned-preloader.bin 81c86733e9922ab54def5d5e6a69885805792cdff4824871c4b3a6765cd6e84c source-built-unsigned-firstblock.bin | sha256sum -c -)
fi
