// SPDX-License-Identifier: GPL-2.0+
/*
 * Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
 */

#include <asm/io.h>
#include <string.h>
#include <stdlib.h>
#include <mach/ipq.h>
#include <fdtdec.h>
#include <config.h>
#include <mtd_node.h>
#include <jffs2/load_kernel.h>
#include <cpu_func.h>
#include <irq_func.h>
#include <hang.h>

#include <dm/lists.h>
#include <dm/root.h>

/* External declarations for SPL functions */
extern u8 get_boot_mode(void);

#define IM_SLEEP_CLK				0x1834020
/* MACH IDs for various RDPs */
#define MACH_TYPE_IPQ5610_EMULATION		0xF050000

struct dts_fixup ipq5610_mmc_fixup [] = {
	{ "/soc@0/nand@79b0000/", {"/soc@0/nand@79b0000/%status%?disabled"},1},
	{ "/soc@0/mmc@7804000/", {"/soc@0/mmc@7804000/%status%?okay"}, 1},
	{ "/soc/nand@79b0000/", {"/soc/nand@79b0000/%status%?disabled"},1},
	{ "/soc/sdhci@7804000/", {"/soc/sdhci@7804000/%status%?okay"}, 1},
	{}
};

struct dts_fixup *mmc_fixup = ipq5610_mmc_fixup;

struct dts_fixup ipq5610_usb_fixup [] = {
	{ "/soc@0/usb3@8a00000/dwc3@8a00000/",
		{"/soc@0/usb3@8a00000/dwc3@8a00000%dr_mode%?peripheral",
		"/soc@0/usb3@8a00000/dwc3@8a00000%maximum-speed%?high-speed"},
		2},
	{ "/soc/usb3@8A00000/dwc3@8A00000/",
		{ "/soc/usb3@8A00000/dwc3@8A00000%dr_mode%?peripheral",
		"/soc/usb3@8A00000/dwc3@8A00000%maximum-speed%?high-speed"},
		2},
	{}
};

struct dts_fixup *usb_fixup = ipq5610_usb_fixup;

#if CONFIG_FDT_FIXUP_PARTITIONS
struct node_info ipq_fnodes[] = {
	{ "n25q128a11", MTD_DEV_TYPE_NOR},
	{ "micron,n25q128a11", MTD_DEV_TYPE_NOR},
	{ "spansion,s25fs128s1", MTD_DEV_TYPE_NOR},
	{ "qcom,ipq5610-nand", MTD_DEV_TYPE_NAND},
};

int ipq_fnode_entires = ARRAY_SIZE(ipq_fnodes);

struct node_info * fnodes = ipq_fnodes ;
int * fnode_entires = &ipq_fnode_entires;
#endif

struct machid_dts_map machid_dts[] = {
	{
		MACH_TYPE_IPQ5610_EMULATION,
		"ipq5610-emulation",
		"1",
		"emulation-fbc"
	},
};

struct multidtb_config ipq5610_dtb_info = {
	.list = machid_dts,
	.ncount = ARRAY_SIZE(machid_dts),
	.index = 0,
};

struct multidtb_config *g_board_dtb_info = &ipq5610_dtb_info;

#ifdef CONFIG_DTB_RESELECT
void ipq_update_board_name(int machid, struct multidtb_config *dtb)
{
	switch(machid) {
	default:
		strlcpy(dtb->dts_name, dtb->dts_base, BOARD_DTS_MAX_NAMELEN);
	}

}
#endif /* CONFIG_DTB_RESELECT */

#if defined(CONFIG_SPL)
void ipq_spl_board_early_init_f(void)
{
	/*
	 * Enable the IM_SLEEP clock
	 * This clk require for Block control reset
	 */
	writel((readl(IM_SLEEP_CLK) | BIT(0)), IM_SLEEP_CLK);
}
#endif

const u8 comm_type_map[FUNC_MAX] = {
	[FUNC_LIST_FUSE]	 = COMM_TYPE_TME,
	[FUNC_DUMP_FUSE]	 = COMM_TYPE_TME,
	[FUNC_CHECK_SECURE_BOOT] = COMM_TYPE_TME,
	[FUNC_IMAGE_AUTH]	 = COMM_TYPE_TME,
	[FUNC_AUTH_ROOTFS_ELF]	 = COMM_TYPE_TME,
	[FUNC_AES_ENCRYPT]	 = COMM_TYPE_TME,
	[FUNC_AES_DECRYPT]	 = COMM_TYPE_TME,
	[FUNC_AES_DERIVE_KEY]	 = COMM_TYPE_TME,
	[FUNC_AES_CLEAR_KEY]	 = COMM_TYPE_TME,
	[FUNC_FUSEIPQ]		 = COMM_TYPE_OPTEE,
};

void ipq_update_comm_type(void)
{
	struct ipq_board_info *bdinfo = ipq_get_bdinfo();

	if (bdinfo)
		bdinfo->comm_type_map = comm_type_map;
}

uint32_t is_board_support_image_auth(void)
{
	u32 board_type = gd->board_type;
	u32 ret = 0;

	switch (gd->ram_size) {
	case SZ_128M:
		break;
	default:
		ret = (board_type & SECURE_BOARD);
		break;
	}

	return ret;
}

void ipq_board_early_init_f(void)
{
	/*
	 * Enable the IM_SLEEP clock
	 * This clk require for Block control reset
	 */
	writel((readl(IM_SLEEP_CLK) | BIT(0)), IM_SLEEP_CLK);
}

void ipq_bind_optee_driver(void)
{
	struct udevice *dev;
	ofnode node = ofnode_path("/firmware/optee");
	int ret;

	ret = device_bind_driver_to_node(dm_root(), "optee", "optee", node, &dev);
	if (ret)
		printf("optee: bind failed (%d)\n", ret);
}

#if !defined(CONFIG_SPL)
void reset_cpu(void)
{
#ifdef CONFIG_IPQ_CRASHDUMP
	reset_crashdump(RESET_V1);
#endif
	psci_sys_reset(SYSRESET_COLD);
}
#endif /* !CONFIG_SPL */
#if defined(CONFIG_SPL_BUILD)
void ipq_spl_pre_reset_seq(void)
{
	static int exception_count;
	u8 boot_mode;

	/**
	 * Disable interrupts to prevent race conditions
	 */
	disable_interrupts();

	/**
	 * Flush all caches to ensure data consistency
	 */
	flush_dcache_all();

	/**
	 * Increment exception counter
	 */
	exception_count++;

	/**
	 * Check for nested exceptions
	 */
	if (exception_count > 1) {
		printf("Nested exception detected (count=%d)\n", exception_count);
		hang();
	} else {
		boot_mode = get_boot_mode();
		switch (boot_mode) {
		case IPQ_SPL_BOOT_MODE_FORCE_INACIVE:
		case IPQ_SPL_BOOT_MODE_FAILOVER_EN:
			break;

		default:
			IPQ_SPL_SET_TCSR_EDL();
		}
	}
}
#endif /* CONFIG_SPL_BUILD */
