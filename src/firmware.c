// SPDX-License-Identifier: GPL-2.0
/*
 * Firmware e .cfg embutidos, como reserva. As chamadas dos drivers a
 * filp_open, request_firmware e release_firmware passam por aqui
 * (prefixa.sh). O arquivo de verdade sempre tem prioridade; so quando ele
 * nao existe e o nome e conhecido entra a copia embutida no .ko.
 *
 * Os quatro arquivos vao comprimidos com zstd (124,7 KB -> ~65 KB) e sao
 * descomprimidos uma vez, no primeiro uso, com o zstd do proprio kernel.
 *
 * Para filp_open devolvemos um arquivo real do tmpfs interno do kernel
 * (shmem), com o conteudo embedded: o codigo do fabricante usa
 * kernel_read, f_pos, f_path.dentry e filp_close sem saber da troca.
 *
 * O .cfg tem ajustes de placa (cristal, potencia, MAC): o embedded e o das
 * caixas validadas. Para outra placa, ponha o .cfg certo em
 * /lib/firmware/ssvwrap/ (ou passe stacfgpath=/tu_stacfgpath=).
 */
#include <linux/module.h>
#include <linux/fs.h>
#include <linux/err.h>
#include <linux/firmware.h>
#include <linux/shmem_fs.h>
#include <linux/slab.h>
#include <linux/vmalloc.h>
#include <linux/mutex.h>
#include <linux/string.h>
#include <linux/moduleparam.h>
#include <linux/zstd.h>

struct blob {
	const char *nome;	/* nome base do arquivo */
	const u8 *ini, *fim;	/* dados comprimidos (zstd) */
	size_t tam;		/* tamanho descomprimido */
	u8 *dados;		/* descomprimido, sob demanda */
};

#ifndef SSVWRAP_EMBUTIR
/*
 * Build sem firmware embedded (EMBUTIR=0, o padrao publico): o .ko so tem
 * codigo GPL. Os redirecionamentos seguem, mas so repassam ao arquivo do
 * disco; firmware e .cfg ficam em /lib/firmware, como nos drivers originais.
 */
static struct blob *acha(const char *caminho) { return NULL; }
static const u8 *dados(struct blob *e) { return NULL; }
void ssvwrap_fw_libera(void) { }
#else
#include "fw/tamanhos.h"	/* gerado pelo Makefile: tamanho original de cada um */

#define BLOB(sym)							\
	extern const u8 ssvfw_##sym##_ini[], ssvfw_##sym##_fim[]
BLOB(b51); BLOB(c51); BLOB(b65); BLOB(c65);

static struct blob blobs[] = {
	{ "ssv6051-sw.bin",   ssvfw_b51_ini, ssvfw_b51_fim, TAM_B51 },
	{ "ssv6051-wifi.cfg", ssvfw_c51_ini, ssvfw_c51_fim, TAM_C51 },
	{ "ssv6x5x-sw.bin",   ssvfw_b65_ini, ssvfw_b65_fim, TAM_B65 },
	{ "ssv6x5x-wifi.cfg", ssvfw_c65_ini, ssvfw_c65_fim, TAM_C65 },
};
static DEFINE_MUTEX(blobs_lock);

static bool embedded = true;
module_param(embedded, bool, 0444);
MODULE_PARM_DESC(embedded, "Use the embedded firmware/cfg when the file does not exist. Default: yes");

static struct blob *acha(const char *caminho)
{
	const char *b = caminho ? strrchr(caminho, '/') : NULL;
	int i;

	if (!embedded || !caminho)
		return NULL;
	b = b ? b + 1 : caminho;
	for (i = 0; i < ARRAY_SIZE(blobs); i++)
		if (!strcmp(b, blobs[i].nome))
			return &blobs[i];
	return NULL;
}

/* Descomprime na primeira vez; depois devolve a copia guardada. */
static const u8 *dados(struct blob *e)
{
	size_t ws_tam, r;
	zstd_dctx *dctx;
	void *ws;
	u8 *out;

	mutex_lock(&blobs_lock);
	if (e->dados)
		goto pronto;
	ws_tam = zstd_dctx_workspace_bound();
	ws = vmalloc(ws_tam);
	out = vmalloc(e->tam);
	dctx = ws ? zstd_init_dctx(ws, ws_tam) : NULL;
	if (!dctx || !out) {
		vfree(out);
		goto sai;
	}
	r = zstd_decompress_dctx(dctx, out, e->tam, e->ini, e->fim - e->ini);
	if (zstd_is_error(r) || r != e->tam) {
		pr_err("ssvwrap: failed to decompress %s\n", e->nome);
		vfree(out);
		goto sai;
	}
	e->dados = out;
sai:
	vfree(ws);
pronto:
	mutex_unlock(&blobs_lock);
	return e->dados;
}

void ssvwrap_fw_libera(void)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(blobs); i++) {
		vfree(blobs[i].dados);
		blobs[i].dados = NULL;
	}
}
#endif /* SSVWRAP_EMBUTIR */

struct file *ssvwrap_filp_open(const char *nome, int flags, umode_t modo)
{
	struct file *f = filp_open(nome, flags, modo);
	struct blob *e;
	const u8 *d;
	loff_t pos = 0;
	ssize_t w;

	if (!IS_ERR(f) || (flags & O_ACCMODE) != O_RDONLY)
		return f;
	e = acha(nome);
	if (!e || !(d = dados(e)))
		return f;
#ifdef EMPTY_VMA_FLAGS
	f = shmem_file_setup("ssvwrap", e->tam, EMPTY_VMA_FLAGS);
#else
	f = shmem_file_setup("ssvwrap", e->tam, 0);
#endif
	if (IS_ERR(f))
		return f;
	w = kernel_write(f, d, e->tam, &pos);
	if (w != e->tam) {
		fput(f);
		return ERR_PTR(w < 0 ? w : -EIO);
	}
	f->f_pos = 0;
	pr_info("ssvwrap: %s missing, using the embedded %s (%zu bytes)\n",
		nome, e->nome, e->tam);
	return f;
}

/*
 * struct firmware nossas: cada uma leva a propria copia (a copia guardada
 * em blobs[] e liberada depois do init do driver). Marcadas pelo cabecalho.
 */
struct fw_nosso {
	struct firmware fw;
	u32 marca;
	u8 dados[];
};
#define FW_MARCA 0x55565257	/* "SSVW" */

int ssvwrap_request_firmware(const struct firmware **fw, const char *nome,
			     struct device *dev)
{
	int ret = firmware_request_nowarn(fw, nome, dev);
	struct fw_nosso *n;
	struct blob *e;
	const u8 *d;

	if (!ret)
		return 0;
	e = acha(nome);
	if (!e || !(d = dados(e)))
		return ret;
	n = kvmalloc(sizeof(*n) + e->tam, GFP_KERNEL);
	if (!n)
		return -ENOMEM;
	memset(&n->fw, 0, sizeof(n->fw));
	memcpy(n->dados, d, e->tam);
	n->marca = FW_MARCA;
	n->fw.data = n->dados;
	n->fw.size = e->tam;
	*fw = &n->fw;
	pr_info("ssvwrap: firmware %s missing, using the embedded one (%zu bytes)\n",
		nome, e->tam);
	return 0;
}

void ssvwrap_release_firmware(const struct firmware *fw)
{
	struct fw_nosso *n = fw ? container_of(fw, struct fw_nosso, fw) : NULL;

	/*
	 * Dado logo depois do cabecalho (so compara enderecos; nao le alem de
	 * uma struct firmware do kernel), priv nulo e marca: so as nossas.
	 */
	if (n && fw->data == n->dados && !fw->priv && n->marca == FW_MARCA)
		kvfree(n);
	else
		release_firmware(fw);
}

/*
 * Caminho padrao do .cfg de cada driver, ajustado antes do init dele:
 * o 6051 nao tem padrao (sem .cfg ele nem tenta), e o do 6x5x
 * (/lib/firmware/ssv6x5x-wifi.cfg) costuma ser de outro driver (a
 * reescrita ssv6xxx usa o mesmo nome). Parametro passado pelo usuario
 * nao e tocado.
 */
void ssvwrap_padrao_cfg(bool e6051)
{
	static char p51[] = "/lib/firmware/ssvwrap/ssv6051-wifi.cfg";
	static char p65[] = "/lib/firmware/ssvwrap/ssv6x5x-wifi.cfg";
	const char *nome = e6051 ? "stacfgpath" : "tu_stacfgpath";
	unsigned int i;

	for (i = 0; i < THIS_MODULE->num_kp; i++) {
		const struct kernel_param *kp = &THIS_MODULE->kp[i];
		char **v = kp->arg;

		if (strcmp(kp->name, nome))
			continue;
		if (e6051 && !*v)
			*v = p51;
		else if (!e6051 && *v && !strcmp(*v, "/lib/firmware/ssv6x5x-wifi.cfg"))
			*v = p65;
		pr_info("ssvwrap: %s=%s\n", nome, *v ? *v : "(none)");
		return;
	}
}
