// SPDX-License-Identifier: GPL-2.0
/*
 * Diagnostico: as escritas SDIO do driver 6051 (sdio_memcpy_toio) passam por
 * aqui (prefixa.sh). Com espia_tx=1, pacotes que levam EAPOL (0x888e) tem o
 * descritor de TX e o comeco do quadro registrados no dmesg, para comparar
 * com o descritor que a reescrita monta para o mesmo quadro. A escrita segue
 * sem mudanca.
 */
#include <linux/module.h>
#include <linux/mmc/sdio_func.h>
#include <linux/printk.h>

static bool espia_tx;
module_param(espia_tx, bool, 0644);
MODULE_PARM_DESC(espia_tx, "Registra o descritor de TX dos quadros EAPOL (diagnostico)");

int ssvwrap_sdio_memcpy_toio(struct sdio_func *f, unsigned int addr,
			     void *src, int count)
{
	if (espia_tx && count > 40) {
		const u8 *p = src;
		int i;

		for (i = 0; i + 1 < count && i < 200; i++)
			if (p[i] == 0x88 && p[i + 1] == 0x8e) {
				pr_info("ssvwrap-tx addr=0x%x len=%d eapol@%d\n",
					addr, count, i);
				print_hex_dump(KERN_INFO, "ssvwrap-tx ", DUMP_PREFIX_OFFSET,
					       16, 4, p, min(count, 96), false);
				break;
			}
	}
	return sdio_memcpy_toio(f, addr, src, count);
}
