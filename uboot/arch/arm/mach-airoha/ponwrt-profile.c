// SPDX-License-Identifier: GPL-2.0+
/* Source-only experimental handoff. Do not program the CPU PLL in U-Boot. */
#include <asm/global_data.h>
#include <env.h>
#include <fdt_support.h>
#include <linux/libfdt.h>
#include <stdio.h>
#include <string.h>
#include "ponwrt-profile.h"
#include <net/graphite-handoff.h>

/* Volatile only: never env_save, console output, or persistent storage. */
static char handoff[GRAPHITE_HANDOFF_LEN + 1];
void graphite_handoff_clear(void) { memset(handoff, 0, sizeof(handoff)); }
int graphite_handoff_arm(const char *value)
{
    graphite_handoff_clear();
    if (!graphite_handoff_valid(value)) return -1;
    memcpy(handoff, value, sizeof(handoff));
    return 0;
}

DECLARE_GLOBAL_DATA_PTR;

static const char *profile_board(const void *blob)
{
	const char *compat;
	int len;

	if (!blob || fdt_check_header(blob))
		return NULL;
	compat = fdt_getprop(blob, 0, "compatible", &len);
	if (!compat || len < 1 || !memchr(compat, '\0', len))
		return NULL;
#if defined(CONFIG_TARGET_AN7581)
	if (!strcmp(compat, "nokia,xg-040g-md-ubi") &&
	    !fdt_node_check_compatible(blob, 0, "airoha,an7581"))
		return "nokia,xg-040g-md-ubi";
#elif defined(CONFIG_TARGET_AN7583)
	if (!strcmp(compat, "nokia,xg-040g-mf-ubi") &&
	    !fdt_node_check_compatible(blob, 0, "airoha,an7583"))
		return "nokia,xg-040g-mf-ubi";
#endif
	return NULL;
}

static int consume_profile(const struct ponwrt_profile *p, void *ctx)
{
	char value[PONWRT_PROFILE_LEN + 8];

	snprintf(value, sizeof(value), "v1:inflight:%u:%s", p->mhz, p->nonce);
	/* Never change bootcmd, board identity, or any calibration volume.
	 * env_save() alternates the stock ubootenv/ubootenv2 UBI volumes.
	 */
	if (env_set(PONWRT_PROFILE_KEY, value))
		return 1;
	return env_save();
}

static bool graphite_build_source_valid(const char *source)
{
	unsigned int i;

	if (strlen(source) != 40)
		return false;
	for (i = 0; i < 40; i++)
		if (!((source[i] >= '0' && source[i] <= '9') ||
		      (source[i] >= 'a' && source[i] <= 'f')))
			return false;
	return true;
}

static bool graphite_release_valid(const char *release)
{
	unsigned int component, digits;

	for (component = 0; component < 3; component++) {
		digits = 0;
		if (*release == '0' && release[1] >= '0' && release[1] <= '9')
			return false;
		while (*release >= '0' && *release <= '9') {
			if (++digits > 4)
				return false;
			release++;
		}
		if (!digits)
			return false;
		if (component < 2 && *release++ != '.')
			return false;
	}
	return !*release;
}

int ft_board_setup(void *blob, struct bd_info *bd)
{
	const char *board = profile_board(gd->fdt_blob);
	const char *osboard = profile_board(blob);
	struct ponwrt_profile p;
	char request[PONWRT_PROFILE_LEN + 8];
	int chosen;

	chosen = fdt_path_offset(blob, "/chosen");
	if (chosen >= 0) {
		char durable_sha[65];
		/* Only a standard MD can nominate a first-install handoff.
		 * Reject inherited markers. Persistent record wins over RAM. */
		bool standard = board && osboard &&
			!strcmp(board, "nokia,xg-040g-md-ubi") &&
			!strcmp(board, osboard) &&
			!fdt_getprop(blob, 0, "variant", NULL) &&
			!fdt_getprop(gd->fdt_blob, 0, "ponwrt,variant", NULL);

		fdt_delprop(blob, chosen, "ponwrt,install-handoff-v2");
		fdt_delprop(blob, chosen, "ponwrt,install-handoff");
		fdt_delprop(blob, chosen, "ponwrt,uboot-build");
		fdt_delprop(blob, chosen, "ponwrt,uboot-release");
		if (standard && !graphite_durable_digest(durable_sha)) {
			if (!fdt_setprop_string(blob, chosen,
						"ponwrt,install-handoff-v2", durable_sha))
				puts("Graphite durable handoff: verified pending record supplied to kernel.\n");
			else
				puts("Graphite durable handoff: pending record retained; kernel marker publication failed.\n");
		} else if (standard && graphite_handoff_valid(handoff) &&
			 strcmp(graphite_durable_state(), "blocked"))
			fdt_setprop_string(blob, chosen,
					   "ponwrt,install-handoff", handoff);
	}
	graphite_handoff_clear();
	if (!board || !osboard || strcmp(board, osboard) || chosen < 0)
		return 0;
	/* The historic uboot-source marker below is the OC ABI, not the
	 * exact compiled revision. Publish build/release separately. */
	if (graphite_build_source_valid(CONFIG_GRAPHITE_UBOOT_BUILD_SOURCE) &&
	    !fdt_setprop_string(blob, chosen, "ponwrt,uboot-build",
				CONFIG_GRAPHITE_UBOOT_BUILD_SOURCE) &&
	    graphite_release_valid(CONFIG_GRAPHITE_UBOOT_RELEASE))
		fdt_setprop_string(blob, chosen, "ponwrt,uboot-release",
				   CONFIG_GRAPHITE_UBOOT_RELEASE);

	/* Clear an inherited request before exposing capability. A FDT error
	 * is not a boot failure: Linux remains on its normal safe path.
	 */
	if (fdt_setprop_string(blob, chosen, "ponwrt,oc-request", "safe") ||
	    fdt_setprop_string(blob, chosen, "ponwrt,oc-profile-abi", "1") ||
	    fdt_setprop_string(blob, chosen, "ponwrt,uboot-source",
			       "4686fb7f71d7a5f22a223b854fb0e5c291b48b48+ponwrt-oc-v1"))
		return 0;
	if (gd->env_valid == ENV_INVALID ||
	    strcmp(CONFIG_ENV_UBI_PART, "ubi") ||
	    strcmp(CONFIG_ENV_UBI_VOLUME, "ubootenv") ||
	    strcmp(CONFIG_ENV_UBI_VOLUME_REDUND, "ubootenv2") ||
	    CONFIG_ENV_SIZE != 0x1f000)
		return 0;
	/* No environment writes in the default/safe/inflight/confirmed case.
	 * A reset before consumation returns to a stock boot. A reset after
	 * durable consumation sees inflight and never replays the candidate.
	 */
	if (!ponwrt_profile_prepare(env_get(PONWRT_PROFILE_KEY), &p,
				    consume_profile, NULL))
		return 0;
	snprintf(request, sizeof(request), "v1:trial:%u:%s", p.mhz, p.nonce);
	/* Failed FDT publication only consumes the one-shot request. */
	fdt_setprop_string(blob, chosen, "ponwrt,oc-request", request);
	return 0;
}
