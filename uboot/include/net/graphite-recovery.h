/* SPDX-License-Identifier: GPL-2.0+ */
#ifndef __GRAPHITE_RECOVERY_H
#define __GRAPHITE_RECOVERY_H

/* Control-DT board allowlist. This identifies the compiled recovery target,
 * not a factory-authenticated individual device. */
struct graphite_board {
	const char *board;
	const char *soc;
	unsigned int board_size;
	unsigned int ubi_size; /* zero means all NAND after BL2 */
	bool pair;
	bool dynamic;
};

static const struct graphite_board graphite_boards[] = {
	{ "nokia,xg-040g-md-ubi", "airoha,an7581", 0x40000, 0xffe0000, true, true },
	{ "nokia,xg-040g-tf-ubi", "airoha,an7581", 0x40000, 0xffe0000, true, true },
	{ "nokia,xg-040g-mf-ubi", "airoha,an7583", 0x40000, 0xffe0000, true, true },
	{ "fiberhome,hg5380a-ubi", "airoha,an7583", 0x40000, 0xe6e0000, true, true },
	{ "fiberhome,hg5580a-ubi", "airoha,an7583", 0x40000, 0xe6e0000, true, true },
	{ "fiberhome,an4475-g2", "airoha,an7581", 0x200000, 0, false, true },
	{ "fiberhome,hg5382a", "airoha,an7581", 0x100000, 0, false, false },
	{ "fiberhome,hg5585f-ct", "airoha,an7581", 0x100000, 0, false, false },
	{ "fiberhome,hg5585f-cu", "airoha,an7581", 0x100000, 0, false, false },
	{ "gemtek,xg2010g", "airoha,an7581", 0x200000, 0, false, false },
	{ "gemtek,xr1710g", "airoha,an7581", 0x200000, 0, false, false },
	{ "h3c,hm2004-du", "airoha,an7581", 0x100000, 0, false, true },
	{ "unionman,ung00a", "airoha,an7581", 0x240000, 0, false, true },
	{ "znxt,zn504xg-d", "airoha,an7581", 0x240000, 0, false, true },
	{ "znxt,zn515xg-d", "airoha,an7581", 0x240000, 0, false, true },
};

static const struct graphite_board *graphite_board_find(const char *board)
{
	unsigned int i;

	if (!board)
		return NULL;
	for (i = 0; i < sizeof(graphite_boards) / sizeof(graphite_boards[0]); i++)
		if (!strcmp(board, graphite_boards[i].board))
			return &graphite_boards[i];
	return NULL;
}

static bool graphite_geometry(unsigned long long size, unsigned int page,
			      unsigned int erase, unsigned long long bl2_offset,
			      unsigned long long bl2_size,
			      unsigned long long ubi_offset,
			      unsigned long long ubi_size)
{
	return page && erase && size && erase >= page && !(erase % page) &&
	       !(size % erase) && !bl2_offset && bl2_size == erase &&
	       ubi_offset == bl2_size && ubi_size && !(ubi_size % erase) &&
	       ubi_offset <= size && ubi_size <= size - ubi_offset;
}

/* Overflow-safe capacity estimate. Old FIT is not counted as free. */
static bool graphite_partition(const struct graphite_board *board,
			      unsigned long long nand, unsigned long long bl2,
			      unsigned long long ubi)
{
	return board && bl2 == 0x20000 && nand > bl2 &&
	       ubi == (board->ubi_size ? board->ubi_size : nand - bl2);
}

/* OpenWrt FIT configuration identifies its precise image profile. The caller
 * supplies a signed image digest independently; the string itself is not an
 * authentication credential. Do not accept a generic or USB-SFP profile. */
static bool graphite_standard_profile(const char *board, const char *profile)
{
	const char *prefix = "OpenWrt ";

	if (!board || !profile || strncmp(profile, prefix, strlen(prefix)))
		return false;
	profile += strlen(prefix);
	while (*board && *profile) {
		if ((*board == ',' ? '_' : *board) != *profile)
			return false;
		board++;
		profile++;
	}
	return !*board && !*profile;
}

/* Overflow-safe capacity estimate. Old FIT is not counted as free. */
static bool graphite_space(unsigned long long image, unsigned int leb,
			   unsigned int free, unsigned int overlay)
{
	return image && leb && (image - 1) / leb + 1 <=
	       (unsigned long long)free + overlay;
}

/* A physical main-area receipt is contiguous. OOB is not returned. */
static bool graphite_range(unsigned long long total, unsigned long long done,
			   unsigned long long offset, unsigned long long size,
			   unsigned int limit)
{
	return size && size <= limit && done == offset && offset < total &&
	       size <= total - offset;
}
#endif
