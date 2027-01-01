# Graphite U-Boot 1.0.0 — corresponding source (standard Nokia MD candidate)

This is a source and build-reproduction package, not an authorized installation/update bundle. The exact board is **Nokia XG-040G-MD (AN7581, standard UBI layout)**; USB-SFP and related variants are distinct boards and must not use this FIP.

## Source and licensing

- U-Boot and Graphite changes at source snapshot `8b7cb4ea7e9186ecf7551ada7b84393cb396be19`, derived from [pbs05/uboot-an758x](https://github.com/pbs05/uboot-an758x/tree/4686fb7f71d7a5f22a223b854fb0e5c291b48b48). Retain the upstream U-Boot GPL-2.0 source, license notices, test fixtures, configs, scripts, and any applicable individual-file licenses. Standard upstream test-suite key fixtures are publicly known and are not release-signing keys.
- TF-A is the upstream-derived tree in `uboot/tf-a`, with its BSD-3-Clause and applicable individual-file notices (see `tf-a/docs/license.rst` and `tf-a/licenses/`). Original Airoha fork attribution is in U-Boot's upstream README.
- The build also needs 104 exact, opaque Airoha platform objects supplied by the upstream TF-A integration (DRAM/efuse/NPU). These are **not Graphite source**, and no claim is made that they are open source. The general TF-A BSD notice alone does not establish the vendor objects' individual rights; no separate explicit grant for those objects was found in the local pinned upstream tree. They are intentionally omitted from this source archive. Obtain an independently licensed copy of the pinned upstream checkout if authorized, and use `restore-vendor-inputs.sh` to copy only the expected hash-pinned files. Do not redistribute these objects (or linked TF-A FIP binaries) without establishing the applicable permission.
- Public EN8811 PHY firmware `EthMD32.dm.bin` and `EthMD32.DSP.bin` are the standalone Airoha firmware files from [linux-firmware](https://gitlab.com/kernel-firmware/linux-firmware), distributed separately under their accompanying `LICENSE.airoha`. Concatenation is DM first, DSP second; SHA-256 of 147456 bytes: `bc239d2258605e5fa188415eeb1b5c2a19563b3e86d817db3a8ace111ef10ec1`. These blobs are not relicensed under GPL.
- Mbed TLS 3.4.1 source from [Mbed-TLS/mbedtls](https://github.com/Mbed-TLS/mbedtls/tree/72718dd87e087215ce9155a826ee5a66cfbe9631), with its original license. The LZMA SDK 4.65 is the copy already tracked by upstream U-Boot, with its original notices.
- Bootstrap packer/UBI implementation and source helpers are distributed with their GPL-2.0 notice. No original-device flash data, device identifiers, private credentials, build logs, or production private signing keys are included.

## Reproducing the standard-MD candidate

Use Linux with GNU make, GCC/G++ and common U-Boot host prerequisites (Python 3, flex, bison, dtc, OpenSSL development headers), AArch64 GCC 13.3.0 (Ubuntu 13.3.0-6ubuntu2~24.04.2), GNU binutils 2.42, ARM-none-eabi GCC 13.2.1 (only for optional preloader), and Rust with `usize::div_ceil` support. Use the fixed source revision, exact config and `SOURCE_DATE_EPOCH=1798734762`. The source snapshot has `.scmversion=-g8b7cb4ea7e91` so an archive reproduces the original Git version suffix. The script verifies the exact FIP SHA; any mismatch is a build failure, not an acceptable substitute. Run on an existing parent directory and choose a new output directory.

```sh
cd graphite-release
./restore-vendor-inputs.sh /path/to/licensed-pinned-upstream
./build-md-1.0.0.sh /path/to/new-output
```

The optional second argument `--with-unqualified-preloader` independently builds the first-install BL2/preloader/firstblock. It is a development reproduction target, **not** an instruction to flash. The default only creates local candidate FIP and offline bootstrap. Both are unsigned and their use remains gated by exact physical qualification and release enrollment.

## Expected artifact identities (no binary release implied)

| Component | Bytes | SHA-256 |
| --- | ---: | --- |
| Standard MD FIP | 529408 | `0e750f568259549d4cd8acba6a270f748f8051fcda468c26731171f85ee6ebad` |
| Raw UBI bootstrap (first installation only) | 1048576 | `854f5b177003cec59fe5341518950824b31842731601b959b7e829668a29799d` |
| Unsigned packed preloader (first installation only) | 111616 | `01fcf4f19761198387f2125de19eec10b16fa41c9ef05c7ec32d01183dc99972` |
| Unsigned firstblock (first installation only) | 131072 | `81c86733e9922ab54def5d5e6a69885805792cdff4824871c4b3a6765cd6e84c` |

The exact 1.0.0 FIP SHA listed above has now booted on the standard Nokia XG-040G-MD through its existing first-stage preloader. The isolated LAN1 recovery page returned HTTP 200 and all five documented read-only v1 API endpoints responded, then the system booted normally. This was a FIP-only physical trial; BL2, identity/calibration and other volumes were untouched. Two independent source builds of BL31 and BL33 and their packed FIP/bootstrap matched byte-for-byte. The first-install BL2/preloader/firstblock still has one source-build record and no physical qualification, and the linked vendor-object redistribution permission remains unresolved. These results do not qualify other variants.
