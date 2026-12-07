// SPDX-License-Identifier: GPL-2.0
/*
 * Recursos atuais por cima dos drivers originais, sem mexer neles: as
 * chamadas que os objetos w51/w65 fazem a ieee80211_alloc_hw_nm e
 * ieee80211_register_hw sao redirecionadas (prefixa.sh) para ca.
 *
 * - PMF (802.11w), base do WPA3 e do OWE: os dois drivers ja deixam o
 *   mac80211 cifrar em software os quadros de gerenciamento do CCMP
 *   (KEY_FLAG_SW_MGMT_TX | RX_MGMT) e recusam AES-CMAC (BIP em software),
 *   mas nunca anunciam MFP_CAPABLE. Liga-se aqui. Parametro pmf=0 desliga.
 * - EAPOL (WPA2-Enterprise/eduroam, PEAP/TTLS): o mesmo tratamento do port
 *   ssv6051 no tx: fila VO, sem A-MPDU, com status de envio. Sem isso um
 *   fragmento TLS atrasado faz o AP repetir o EAP e a autenticacao cai.
 */
#include <linux/module.h>
#include <linux/if_ether.h>
#include <net/mac80211.h>

static bool pmf = true;
module_param(pmf, bool, 0444);
MODULE_PARM_DESC(pmf, "Advertise PMF/802.11w (WPA3, OWE). Default: yes");

static bool eapol_vo = true;
module_param(eapol_vo, bool, 0444);
MODULE_PARM_DESC(eapol_vo, "EAPOL on the VO queue, without A-MPDU (PEAP/eduroam). Default: yes");

bool ssvwrap_e6051;	/* dispatch.c: o driver ativo e o 6051 */

static bool eapol_1m = true;
module_param(eapol_1m, bool, 0444);
MODULE_PARM_DESC(eapol_1m, "6051: unprotected EAPOL at 1 Mbit/s, without station (eduroam on a weak signal). Default: yes");

static bool trace_tx_hook;
module_param(trace_tx_hook, bool, 0644);
MODULE_PARM_DESC(trace_tx_hook, "Log the data frames seen on TX (diagnostics)");

/* um driver original por vez (o despachante so inicia um) */
static struct ieee80211_ops ops_copia;
static void (*tx_original)(struct ieee80211_hw *hw,
			   struct ieee80211_tx_control *control,
			   struct sk_buff *skb);

static void ssvwrap_tx(struct ieee80211_hw *hw,
		       struct ieee80211_tx_control *control,
		       struct sk_buff *skb)
{
	if (trace_tx_hook) {
		struct ieee80211_tx_info *i2 = IEEE80211_SKB_CB(skb);
		struct ieee80211_hdr *h = (void *)skb->data;

		if (ieee80211_is_data(h->frame_control))
			pr_info("ssvwrap-txhook proto=0x%04x len=%u r2=%d/%d r3=%d/%d fl=0x%x\n",
				be16_to_cpu(skb->protocol), skb->len,
				i2->control.rates[2].idx, i2->control.rates[2].count,
				i2->control.rates[3].idx, i2->control.rates[3].count,
				i2->flags);
	}
	if (eapol_vo && skb->protocol == cpu_to_be16(ETH_P_PAE)) {
		struct ieee80211_tx_info *info = IEEE80211_SKB_CB(skb);

		skb_set_queue_mapping(skb, IEEE80211_AC_VO);
		info->flags &= ~IEEE80211_TX_CTL_AMPDU;
		info->flags |= IEEE80211_TX_CTL_REQ_TX_STATUS;
		/*
		 * 6051: o original le a taxa de hardware de rates[2].count (dados)
		 * e rates[3].count (controle), preenchidos pelo controle de taxa
		 * dele, que manda o EAPOL em HT (visto: MCS2 SGI). Com sinal fraco
		 * a resposta EAP nao chega ao AP (eduroam do lab, -70 dBm). Indice 0
		 * = CCK 1 Mbit/s, como faz a reescrita (ssv6051_low_rate).
		 */
		if (ssvwrap_e6051 && eapol_1m &&
		    !ieee80211_has_protected(((struct ieee80211_hdr *)skb->data)->frame_control)) {
			/*
			 * A taxa nao vem do mac80211: ssv6xxx_rc_hw_rate_update_check()
			 * grava rates[2] com a taxa da estacao na hora do envio, mas sai
			 * cedo quando o quadro nao tem estacao. Sem estacao e com
			 * rates[2..3].count = 0 o descritor leva CCK 1 Mbit/s, como a
			 * reescrita faz (wsid 0x0f, ssv6051_low_rate). So para EAPOL
			 * ainda sem protecao: o cifrado (rekey) precisa da estacao.
			 */
			struct ieee80211_tx_control c2 = *control;

			c2.sta = NULL;
			info->control.rates[2].count = 0;
			info->control.rates[3].count = 0;
			tx_original(hw, &c2, skb);
			return;
		}
	}
	tx_original(hw, control, skb);
}

struct ieee80211_hw *ssvwrap_alloc_hw_nm(size_t priv_data_len,
					 const struct ieee80211_ops *ops,
					 const char *requested_name)
{
	if (ops && ops->tx) {
		ops_copia = *ops;
		tx_original = ops->tx;
		ops_copia.tx = ssvwrap_tx;
		ops = &ops_copia;
	}
	return ieee80211_alloc_hw_nm(priv_data_len, ops, requested_name);
}

int ssvwrap_register_hw(struct ieee80211_hw *hw)
{
	if (pmf) {
		ieee80211_hw_set(hw, MFP_CAPABLE);
		pr_info("ssvwrap: PMF (802.11w) advertised\n");
	}
	return ieee80211_register_hw(hw);
}
