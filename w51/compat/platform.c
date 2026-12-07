// SPDX-License-Identifier: GPL-2.0
/*
 * platform.c - substitui vendor/ssv6051-generic-wlan.c, que liga o
 * chip por funcoes do kernel Amlogic (extern_wifi_set_enable,
 * sdio_reinit). No mainline quem liga o chip e o device tree
 * (mmc-pwrseq) e o cartao ja aparece no barramento: so registramos.
 */
#include <linux/module.h>
#include <linux/semaphore.h>

struct semaphore icomm_chipup_sem;
char ssvcabrio_fw_name[50] = "ssv6051-sw.bin";

int ssvdevice_init(void);
void ssvdevice_exit(void);

static int __init ssv_wrapper_init(void)
{
	sema_init(&icomm_chipup_sem, 0);
	return ssvdevice_init();
}

static void __exit ssv_wrapper_exit(void)
{
	ssvdevice_exit();
}

module_init(ssv_wrapper_init);
module_exit(ssv_wrapper_exit);
MODULE_LICENSE("Dual BSD/GPL");
MODULE_DESCRIPTION("SSV6051 (original iComm driver) with a compatibility layer");
