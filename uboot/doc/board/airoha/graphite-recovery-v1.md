# Graphite Recovery v1 (phase 1)

Source baseline: pbs05/uboot-an758x 4686fb7f71d7a5f22a223b854fb0e5c291b48b48.
This protocol is intended for Graphite Flasher on an isolated, directly
connected maintenance Ethernet network. Recovery HTTP is **not authenticated
or encrypted**. Full Flash and board-data backups contain confidential data.
Do not expose this listener to the WAN or an untrusted LAN.

## Read-only discovery and status

Every v1 JSON response has api=1. Discovery and preflight GET never attach UBI
or invoke a NAND write. They show currently attached metadata only; an
unattached UBI is **unknown**, not automatically a stock/blank device.
The allowlist determines the compiled control-DT target, not the physical
unit's independently authenticated identity. No raw PON SN/MAC, credentials,
environment values, or legacy command output are returned by v1 status.

- GET /api/v1/capabilities: backup="physical-main-no-oob",
  backup_segment_max=4194304, system_upgrade=true,
  first_install="preflight-only", legacy_advanced=true,
  authentication="none-isolated-recovery-network-only".
- GET /api/v1/device: api, session_id (32 lower-case hex), board (exact primary
  compatible), layout_id (64 lower-case hex), busy (boolean), layout, model,
  version, identity_source="compiled-control-dt",
  individual_identity_verified=false.
- GET /api/v1/layout: same as device except the final model/version/identity
  fields. layout includes board, soc, variant, variant_known, supported, reason,
  nand (bytes/page/erase/oob/format/packed/bad_blocks), bl2 (offset/size),
  ubi (offset/size/attached/read_only/leb_size/free_pebs/rootfs_data_pebs/
  bad_pebs), board_data array (name/declared_size/declared_type/actual),
  volumes map (fip, ubootenv, ubootenv2, fit, rootfs_data, fit.new),
  system_upgrade_ready, first_install_execute=false. A volume or device whose
  metadata is unavailable is null. Volume actual contains type/id/
  reserved_pebs/usable_leb_size/used_bytes/corrupted/update_marker/updating.
  The declaration size is not a measured length or proof of valid calibration.
- Layout identifier hashes canonical cached metadata, not an individual's
  identity or storage contents. Any detected change invalidates the receipt.
  The current control DTs generally do not distinguish standard and USB-SFP
  variants: variant="unspecified", variant_known=false. Require independent
  operator identification of the hardware variant; do not auto-pick firmware.
  Strict system-upgrade currently only supports a manually identified standard
  variant and an exact standard OpenWrt FIT configuration. Other variants
  remain unverified and are not accepted by v1 system-upgrade.
- GET /api/v1/status: common api/session_id/board/layout_id/busy plus id
  (numeric task ID), state (idle/queued/running/done/receiving/downloading),
  phase, code, download_id/download_size, backup_id/backup_sha256/backup_size/
  backup_streamed, upload_id/upload_size/upload_sha256, preflight_id (all
  numeric except text digests/state/phase). A nonzero ID is only meaningful
  in the current RAM session. A missing receipt has zero ID/size and empty
  digest. No console output.
- GET /api/v1/preflight: status plus backup_supported, system_upgrade_ready,
  first_install_execute=false, reason, system_upgrade_acknowledge,
  first_install_acknowledge, first_install_review_only=true,
  staging_free_pebs/rootfs_data_pebs/leb_size.

The server accepts strict flat JSON requests using the exact fields below:
no duplicate/unknown keys, nondecimal numeric representations, nested
objects or escaped aliases. All POSTs reject busy devices; malformed requests
return HTTP 400. 409 means conflict/busy. Never retry destructive requests
blindly. Refresh status instead.

## Full physical backup receipt

POST /api/v1/task with:

    {"operation":"backup","session_id":"<session>","board":"<exact-board>","layout_id":"<layout>"}

It queues a read-only full NAND main-area backup from offset zero. A unique
whole NAND and exact BL2/UBI same-parent geometry and board declarations must
match the allowlist. No arbitrary target, path, offsets, or partial-range
requests are accepted for v1 backup. Poll /api/v1/status for the returned id,
state done and code 0; obtain download_id==id and total download_size. Busy
stays true until the complete stream is closed. Download only from:

    GET /api/v1/download/<download_id>/<offset>/<length>

Begin at offset 0, sequential non-overlapping ranges, 1..4194304 bytes each.
Every range must be completely delivered before the next starts. No parallel
requests, retransmitted ranges, or mixing with legacy /api/download. Aborted
or failed reads invalidate the receipt; idle unfinished transfers expire
after 30 seconds between ranges. Restart a new backup after invalidation.

The backup is physical NAND **main area**, with existing bad eraseblocks
filled with FF and their positions retained; NAND OOB, ECC parity and
factory markers are not included. Corrected ECC reads are accepted; other
read failures abort. Packed dumps and arbitrary raw restores remain legacy
manual procedures, not v1 operations. This does not promise complete
factory reconstruction or compatibility across devices or NAND geometries.

After the final close, poll status for busy=false, code=0,
backup_id==download_id, backup_size==whole NAND bytes,
backup_streamed==whole NAND bytes, backup_sha256 (64 lowercase hex). The
server hashes the **payload bytes it supplied to the HTTP transport**, never
headers. This is not proof that the client stored them: Flasher must stream
to an independently named local file, check exact lengths, flush/close,
reopen and independently hash it, compare the receipt and save the
source/layout metadata. Do not use a partial or mismatching file.

A receipt is RAM-only, valid only in this HTTP recovery session. It is
invalidated by reboot, any accepted legacy task, a new backup, an interrupted
backup, detected layout drift and a queued upgrade's completion. Uploading a
new image preserves the backup receipt but invalidates its image preflight
token. If necessary, use legacy board-data extraction *before* starting the
v1 backup; a raw NAND image taken today does not establish that BOSA/RI are
the original calibrated and registered identity of the particular unit.

## Existing-layout system upgrade

Upload the independently authenticated exact firmware to the existing
POST /api/upload (binary). Verify upload_id, upload_size and SHA256 via
/api/v1/status. The server checks FIT bounds, image hashes, boot config
rootfs, exact primary compatible, standard profile description and any
explicit variant marker. FIT integrity is not a release signature; the
Flasher must independently verify trusted manifest provenance and digest.

POST /api/v1/preflight using exactly:

    {"operation":"system-upgrade","session_id":"<session>","board":"<exact-board>","layout_id":"<layout>","backup_id":123,"backup_sha256":"<local-reopened-sha256>","backup_saved":1,"acknowledge":"erase-rootfs-data","upload_id":124,"upload_sha256":"<trusted-image-sha256>","target_variant":"standard"}

Preflight must confirm an existing attached matching UBI with healthy
declared typed/capacity board-data volumes, FIP, environment, FIT, optional
overlay; no stale staging FIT, no updating/corrupted volumes, no read-only
UBI. It does not attach an unrecognized UBI. It estimates staging capacity
using free PEBs + rootfs_data's reserved PEBs, **not** the old FIT. A successful
response contains nonzero preflight_id. POST /api/v1/task with precisely the
same fields plus preflight_id (number) consumes that single-use token. The
queued operation rechecks layout and actual RAM image hash immediately
before any write.

This upgrade **deletes rootfs_data (settings/data)** in order to allocate
fit.new. The existing FIT is retained until the new FIT's written bytes are
read back and checked by CRC and SHA-256. Existing fit.new is never deleted
by the strict path. The final old-FIT removal and rename is not atomic; a
power loss, NAND failure, allocation failure, failed readback, or failed
rename is not automatically recoverable. If readback fails, the old FIT
remains but overlay may already be gone. If rename fails the verified
fit.new may remain. Stop and use authorized recovery; never auto-retry a
write or erase original board-data. Existing fip/env/calibration volumes
are not intentionally modified by this operation.

## First installation

The first-install path is intentionally review only (no v1 destructive job
or execution token). POST /api/v1/preflight with:

    {"operation":"first-install-rebuild","session_id":"<session>","board":"<exact-board>","layout_id":"<layout>","backup_id":123,"backup_sha256":"<local-reopened-sha256>","backup_saved":1,"acknowledge":"erase-ubi-including-fip","original_board_data_saved":1}

The user separately attests that their original calibration and identity are
backed up, not merely that today's Flash was read. Server cannot establish
provenance. Response preflight_id=0, first_install_execute=false; posting
this operation to /api/v1/task is rejected. Existing upstream rebuild erases
the whole UBI, including FIP and board data, before creating new volumes,
not an atomic migration. The manual legacy advanced paths are explicitly
labeled, remain unchanged in backend behavior and bypass the v1 gate; only
use them for authorized recovery with correct device originals. Default
embedded overview and backup provide read-only review, whole backup and
preflight; actual v1 installation is delegated to the Flasher.

## Verification boundary

Run test/graphite-recovery/run.sh (host gcc, libcrypto, Python). It includes
the production parser, layout policy and SHA stream state machine with
synthetic 256-MiB physical NAND and Nokia MD UBI metadata. Negative controls
cover unknown board/variant, malformed schema, duplicate NAND, exact range
mismatch, unattached UBI, interrupted or out-of-order stream, missing
original-backup attestation, forbidden first-install execution, fit.new,
bad volume type/update marker, RO UBI, upload tampering, stale layout and
single-use preflight. It substitutes the write/MTD and FIT validator
boundaries; it never accesses hardware or performs destructive operations.
The embedded UI check verifies destructive controls stay in Advanced.
Actual Nokia MD AArch64 compile, TF-A packaging and size verification are
additional independent gates. Actual recovery HTTP transfers and UBI writes
on physical hardware, power-cut behavior, individual calibration provenance,
and non-MD model runtime behavior require separate isolated validation.

## Graphite recovery UI and board backup catalog

The local dark recovery dashboard reads the detected model, running version,
RAM, NAND, SoC, UBI and board-data metadata from the live recovery APIs. Full
backup and both preflight paths run the v1 session/receipt checks. Automated
writes belong to Graphite Flasher. The web Advanced tab retains the original
manual recovery controls. No remote fonts, scripts or styles are fetched.

GET /api/v1/capabilities includes optional board_backup="catalog-v1" only
when the exact Nokia MD compiled board and healthy existing UBI match the
qualified layout. Confirm the physical variant independently. Cross-check
board_data against both /api/device and /api/storage, back up individual
volumes through the legacy read-only backup operation before starting v1
physical backup, and recheck v1 session and layout. Save unmodified bytes
and sizes/digests in a separate manifest. Never infer original-device
provenance or permission to restore from a hash or this capability.
