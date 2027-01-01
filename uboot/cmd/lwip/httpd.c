// SPDX-License-Identifier: GPL-2.0+

#include <command.h>
#include <net/httpd.h>
#include <string.h>

static int do_httpd(struct cmd_tbl *cmdtp, int flag, int argc,
		    char *const argv[])
{
	bool with_dhcp = argc >= 2 && !strcmp(argv[1], "dhcp");
	bool serial_current = argc >= 2 && !strcmp(argv[argc - 1], "current");

	if (argc > 3 || (argc == 2 && !with_dhcp && !serial_current) ||
	    (argc == 3 && (!with_dhcp || !serial_current)))
		return CMD_RET_USAGE;

	if (uboot_httpd_is_running())
		return CMD_RET_SUCCESS;

	return uboot_httpd_start_port(with_dhcp, serial_current) ? CMD_RET_FAILURE : CMD_RET_SUCCESS;
}

U_BOOT_CMD(httpd, 3, 0, do_httpd,
	   "start the browser management and recovery service",
	   "[dhcp] [current]\n"
	   "    - use board recovery LAN; 'dhcp' also leases one address; 'current' uses serial-selected ethact");
