// SPDX-License-Identifier: GPL-2.0
/*
 * ssvwrap: um .ko com os dois drivers originais da Icomm.
 *
 * SSV6051 e SSV6x5x (6256) usam o mesmo ID SDIO (0x3030:0x3030); so o ID
 * do chip, lido nos registradores 0xc0000008..14, separa os dois. Este
 * despachante registra o ID, le o chip no probe, devolve o cartao livre
 * (-ENODEV) e chama o init do driver certo, que registra o seu proprio
 * sdio_driver e faz o probe normal. Os drivers (w51_*, w65_*) entram como
 * objetos com os simbolos renomeados; o codigo deles nao muda.
 */
#include <linux/module.h>
#include <linux/mmc/sdio_func.h>
#include <linux/mmc/sdio_ids.h>
#include <linux/mmc/card.h>
#include <linux/slab.h>
#include <linux/workqueue.h>

#define SSV_ID		0x3030
#define REG_IO_PORT_0	0x70	/* sdio_def.h: REG_REG_IO_PORT_0..2 */
#define ADR_CHIP_ID_0	0xc0000008

/* init/exit dos drivers originais (module_init/module_exit renomeados) */
extern int w51_init_module(void);
extern void w51_cleanup_module(void);
extern int w65_init_module(void);
extern void w65_cleanup_module(void);
void ssvwrap_padrao_cfg(bool e6051);	/* firmware.c */
extern bool ssvwrap_e6051;		/* moderno.c */
void ssvwrap_fw_libera(void);		/* firmware.c */

#ifdef SSVWRAP_MINIMO
/*
 * Build minimo: sem hwif/usb/usb.c. O 6x5x chama ssv6xxx_usb_init/exit no
 * init/exit (ssvdevice.c) mesmo so com SDIO; as caixas nao tem 6x5x USB.
 */
int ssv6xxx_usb_init(void);
void ssv6xxx_usb_exit(void);
int ssv6xxx_usb_init(void) { return 0; }
void ssv6xxx_usb_exit(void) { }
#endif

enum { CHIP_NONE, CHIP_6051, CHIP_6X5X };
static const char *const chip_nome[] = { "nenhum", "ssv6051", "ssv6x5x" };

static int force;	/* 0 auto, 1 forca 6051, 2 forca 6x5x */
module_param(force, int, 0444);
MODULE_PARM_DESC(force, "0 = detecta pelo ID do chip, 1 = SSV6051, 2 = SSV6x5x");

static DEFINE_MUTEX(lock);
static int escolhido = CHIP_NONE;	/* driver ja iniciado */
static int detectado = CHIP_NONE;
static bool registrado;

static int le_reg(struct sdio_func *f, u32 port, u32 addr, u32 *val)
{
	u8 *b = kmalloc(4, GFP_KERNEL);	/* fora da pilha: DMA */
	int ret;

	if (!b)
		return -ENOMEM;
	b[0] = addr; b[1] = addr >> 8; b[2] = addr >> 16; b[3] = addr >> 24;
	ret = sdio_memcpy_toio(f, port, b, 4);
	if (!ret)
		ret = sdio_memcpy_fromio(f, b, port, 4);
	if (!ret)
		*val = b[0] | b[1] << 8 | b[2] << 16 | (u32)b[3] << 24;
	kfree(b);
	return ret;
}

/* Mesma leitura de _read_chip_id() do fabricante: 16 bytes, maior primeiro. */
static int le_chip_id(struct sdio_func *f, char *id)
{
	u32 port = 0, v;
	int i, ret = 0;
	char *c;

	/*
	 * Mesmo preparo que o probe do 6051 faz antes do primeiro registrador
	 * (o do 6x5x tambem aceita): quirks do cartao e bloco de 128 bytes.
	 */
	f->card->quirks |= MMC_QUIRK_LENIENT_FN0 | MMC_QUIRK_BLKSZ_FOR_BYTE_MODE;
	sdio_claim_host(f);
	ret = sdio_enable_func(f);
	if (ret)
		goto out;
	ret = sdio_set_block_size(f, 128);
	if (ret)
		goto off;
	for (i = 0; i < 3; i++) {
		u8 b = sdio_readb(f, REG_IO_PORT_0 + i, &ret);

		if (ret)
			goto off;
		port |= (u32)b << (8 * i);
	}
	for (i = 0; i < 4; i++) {
		ret = le_reg(f, port, ADR_CHIP_ID_0 + 4 * (3 - i), &v);
		if (ret)
			goto off;
		v = be32_to_cpu((__force __be32)v);
		memcpy(id + 4 * i, &v, 4);
	}
	id[16] = 0;
off:
	sdio_disable_func(f);
out:
	sdio_release_host(f);
	if (ret)
		return ret;
	for (c = id; c < id + 16 && !*c; c++)
		;
	memmove(id, c, id + 17 - c);
	return 0;
}

/*
 * Diagnostico: estado dos registradores de PHY/RF/PMU como o driver anterior
 * deixou, antes de o original reconfigurar o chip. Linhas
 * "ssvwrap-reg <endereco> <valor>" no dmesg, para comparar com o "reg r"
 * do original depois da carga.
 */
#include "regs.h"
static bool dump_regs;
module_param(dump_regs, bool, 0444);
MODULE_PARM_DESC(dump_regs, "Despeja PHY/RF/PMU antes de iniciar o driver (diagnostico)");

static void despeja_regs(struct sdio_func *f)
{
	u32 port = 0, v;
	int i, ret, ok = 0;

	f->card->quirks |= MMC_QUIRK_LENIENT_FN0 | MMC_QUIRK_BLKSZ_FOR_BYTE_MODE;
	sdio_claim_host(f);
	ret = sdio_enable_func(f);
	if (!ret)
		ret = sdio_set_block_size(f, 128);
	for (i = 0; !ret && i < 3; i++)
		port |= (u32)sdio_readb(f, REG_IO_PORT_0 + i, &ret) << (8 * i);
	for (i = 0; !ret && i < ARRAY_SIZE(regs_comparar); i++) {
		if (le_reg(f, port, regs_comparar[i], &v)) {
			pr_info("ssvwrap-reg 0x%08x erro\n", regs_comparar[i]);
			continue;
		}
		pr_info("ssvwrap-reg 0x%08x 0x%08x\n", regs_comparar[i], v);
		ok++;
	}
	sdio_disable_func(f);
	sdio_release_host(f);
	pr_info("ssvwrap: %d de %zu registradores lidos (ret %d)\n",
		ok, ARRAY_SIZE(regs_comparar), ret);
}

static int inicia(int chip)
{
	int ret;

	if (escolhido != CHIP_NONE)
		return escolhido == chip ? 0 : -EBUSY;
	ssvwrap_padrao_cfg(chip == CHIP_6051);
	ssvwrap_e6051 = chip == CHIP_6051;
	ret = chip == CHIP_6051 ? w51_init_module() : w65_init_module();
	/* firmware/cfg ja foram lidos; se precisar de novo, descomprime outra vez */
	ssvwrap_fw_libera();
	pr_info("ssvwrap: driver original %s iniciado (%d)\n", chip_nome[chip], ret);
	if (!ret)
		escolhido = chip;
	return ret;
}

static void inicia_work(struct work_struct *w)
{
	mutex_lock(&lock);
	if (detectado != CHIP_NONE)
		inicia(detectado);
	mutex_unlock(&lock);
}
static DECLARE_WORK(work, inicia_work);

static int ssvwrap_probe(struct sdio_func *f, const struct sdio_device_id *id)
{
	char chip[17];
	int c = force;

	if (f->num != 1)
		return -ENODEV;
	/*
	 * 1o: nome do produto no CIS do cartao (info2): "Cabrio" no 6051,
	 * "Turismo" no 6006/6256. Nao toca no chip, entao serve em qualquer
	 * estado em que o driver anterior o tenha deixado (PMU dormindo etc.).
	 */
	if (!c && f->card->num_info > 1 && f->card->info[1]) {
		const char *p = f->card->info[1];

		if (!strncmp(p, "Cabrio", 6))
			c = CHIP_6051;
		else if (!strncmp(p, "Turismo", 7))
			c = CHIP_6X5X;
		if (c)
			dev_info(&f->dev, "ssvwrap: CIS '%s' -> %s\n", p, chip_nome[c]);
	}
	/* 2o: ID nos registradores do chip, como faz o driver 6x5x */
	if (!c) {
		int r = le_chip_id(f, chip);

		if (r) {
			dev_err(&f->dev, "ssvwrap: CIS desconhecido e ID do chip ilegivel (%d); use force=1 ou 2\n", r);
			return -ENODEV;
		}
		c = (strstr(chip, "SSV6200A0") || strstr(chip, "RSV6200A0")) ?
		    CHIP_6051 : CHIP_6X5X;
		dev_info(&f->dev, "ssvwrap: chip '%s' -> %s\n", chip, chip_nome[c]);
	}
	if (dump_regs)
		despeja_regs(f);
	detectado = c;
	/*
	 * O cartao fica livre e o init do driver escolhido registra o
	 * sdio_driver dele. Fora do probe, porque registrar driver no mesmo
	 * barramento aqui dentro trava no lock do device.
	 */
	schedule_work(&work);
	return -ENODEV;
}

static const struct sdio_device_id ssvwrap_ids[] = {
	{ SDIO_DEVICE(SSV_ID, SSV_ID) },
	{ }
};
MODULE_DEVICE_TABLE(sdio, ssvwrap_ids);

static struct sdio_driver ssvwrap_drv = {
	.name = "ssvwrap",
	.id_table = ssvwrap_ids,
	.probe = ssvwrap_probe,
};

static int __init ssvwrap_init(void)
{
	int ret = sdio_register_driver(&ssvwrap_drv);

	if (ret)
		return ret;
	registrado = true;
	/* o probe roda aqui dentro se o cartao ja existe */
	flush_work(&work);
	if (escolhido != CHIP_NONE) {
		/* deixa o barramento so com o driver original */
		sdio_unregister_driver(&ssvwrap_drv);
		registrado = false;
	}
	return 0;
}

static void __exit ssvwrap_exit(void)
{
	if (registrado)
		sdio_unregister_driver(&ssvwrap_drv);
	cancel_work_sync(&work);
	if (escolhido == CHIP_6051)
		w51_cleanup_module();
	else if (escolhido == CHIP_6X5X)
		w65_cleanup_module();
	ssvwrap_fw_libera();
}

module_init(ssvwrap_init);
module_exit(ssvwrap_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Drivers originais Icomm SSV6051 e SSV6x5x num so modulo");
