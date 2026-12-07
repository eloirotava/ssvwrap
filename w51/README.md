# ssv6051-wrapper: driver da Icomm, intocado, em kernel atual (6.18 / 7.2)

Wrapper fino para rodar o driver **original** do SSV6051 (o que o LibreELEC
usava) num kernel atual. Ele serve de **referência** para comparar com o
`ssv6xxx` (o driver escrito do zero): se o original for melhor numa medida, a
diferença é do driver novo; se for igual, o limite é do chip.

## Como está organizado

| caminho | o que é |
|---|---|
| `vendor/` | código da Icomm **sem alteração**: `chewitt/ssv6051`, commit `fdcfaa0` ("import current driver"), antes de qualquer patch do LibreELEC |
| `compat/compat.h` | incluído à força (`-include`) antes de cada arquivo: refaz a API de 2015 em cima do 7.2 |
| `compat/compat.c` | traduções que não cabem em macro: callbacks do mac80211, controle de taxa, procfs, notificador de CPU, crypto |
| `compat/platform.c` | substitui `ssv6051-generic-wlan.c`, que ligava o chip por funções do kernel Amlogic. No mainline quem liga é o device tree |
| `compat/include/` | headers que saíram do kernel (`net/lib80211.h`, `linux/pci-aspm.h`, `asm/segment.h`) |
| `patches/` | o que não dá para fazer sem mexer no fonte. São 9 patches mecânicos, ~100 linhas no total |
| `Kbuild` | usa as flags do próprio fabricante (`vendor/platform-config.mak`) e troca só as de plataforma |
| `config/` | `.cfg` do fabricante com caminhos de Linux e um exemplo para `modprobe.d` |

O `make` copia `vendor/` para `build/`, aplica os patches e compila. O
`vendor/` nunca é editado.

### Os patches

| patch | por quê |
|---|---|
| 0001 `sta-deflink` | `sta->ht_cap`/`supp_rates` foram para `sta->deflink` (MLO) |
| 0002 `vif-cfg` | `bss_conf->assoc`/`aid` foram para `vif->cfg`; `chandef` → `chanreq.oper` |
| 0003 `hw-flags` | `hw->flags` virou bitmap: `ieee80211_hw_set()` |
| 0004 `timer-setup` | `init_timer`/`.data` → `timer_setup`/`timer_container_of` |
| 0005 `platform-remove` | `.remove` do platform_driver agora retorna `void` |
| 0006 `task-state` | `task->state` → `task->__state` |
| 0007 `rx-status` | `RX_FLAG_HT`/`SHORT_GI`/`SHORTPRE` → `encoding`/`enc_flags` |
| 0008 `deauth-toself` | o fabricante deixou essa função dentro do bloco só-Android, mas `dev.c` usa sempre. Sem isso o módulo nem linka |
| 0009 `file-read-write` | `fp->f_op->read` é NULL no ext4 de hoje (só tem `read_iter`). O driver travaria ao ler o `.cfg` |

### Configuração de compilação

São as flags do fabricante (`platform-config.mak`) mais as do `ssv6051.cfg`
original (s905), trocando só:
- **sem** `CONFIG_SSV_SUPPORT_ANDROID` (wakelock, early suspend);
- **com** `CONFIG_SSV_BUILD_AS_ONE_KO` (um `.ko` só, como no Android);
- **sem** o caminho de SDHCI em PCI (`CONFIG_PCIEASPM`), que é de notebook x86.

HT, AMPDU de RX e TX, SGI-20, crypto local multi-thread e controle de taxa
próprio continuam como o fabricante deixou.

## Compilar e instalar (na própria caixa)

```sh
sudo apt install build-essential linux-headers-$(uname -r)
make                      # usa /lib/modules/$(uname -r)/build
sudo install -D -m644 build/ssv6051_original.ko /lib/modules/$(uname -r)/updates/ssv6051_original.ko
sudo install -D -m644 vendor/firmware/ssv6051-sw.bin /lib/firmware/ssv6051-original/ssv6051-sw.bin
sudo install -D -m644 config/ssv6051-wifi.cfg   /lib/firmware/ssv6051-original/ssv6051-wifi.cfg
sudo install -m644 config/ssv6051-original.conf /etc/modprobe.d/
sudo depmod -a
sudo rmmod ssv6xxx ssv6051 2>/dev/null; sudo modprobe ssv6051_original
```

Compilação cruzada: `make KDIR=/caminho/do/kernel ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf-`.

## Para a comparação ser justa

- **Firmware:** o driver original vem com `ssv6051-sw.bin` de **7/set/2016**
  (80.208 B). O `ssv6xxx` e o `6051` usam o de **6/nov/2017** (81.176 B).
  Firmware e driver conversam por um protocolo próprio, então use cada driver
  com o seu firmware. Teste o original com o de 2017 só como experimento à
  parte.
- **Um driver por vez:** os três atendem o mesmo cartão SDIO (0x3030:0x3030).
  O módulo se chama `ssv6051_original` para não colidir com o teu `ssv6051`.
- O resto igual: caixa, kernel, AP, canal, posição e `sdio_clock`.

## O que foi verificado e o que não foi

- Compila sem erro contra o **7.2.15** em `arm` (multi_v7) e em `arm64`, com
  GCC 14, sem nenhum aviso de tipo de ponteiro, conversão ou função implícita.
- Todos os símbolos que o módulo usa são exportados pelo 7.2.15. Confira com o
  `modpost` real ao compilar contra os headers da caixa.
- **Roda em hardware**: S905X (arm64, Armbian, 6.18.38) e RK3229 (arm, 6.18.44).

### Três correções de plataforma (o `vendor/` continua intocado)

| onde | o que | por quê |
|---|---|---|
| `compat.h` | buffers de pilha passados a `sdio_memcpy_*` vão por `kmalloc` | com `CONFIG_VMAP_STACK` (arm64) a pilha fica em vmalloc; o `meson-gx-mmc` derrubava o kernel |
| `Kbuild` | `-DENABLE_WAKE_IO_ISR_WHEN_HCI_ENQUEUE` | o envio esperava a IRQ do chip; o `meson-gx-mmc` não tem IRQ de SDIO e faz polling: um pacote por tick (225 pacotes/s) |
| `compat.h` | `sdio_signal_irq()` em hosts `MMC_CAP2_SDIO_IRQ_NOTHREAD` | `mmc_signal_sdio_irq()` desliga a IRQ e conta com o `ksdioirqd`, que o `dw_mmc` não tem |

### Vazão medida (S905X, 6.18.38)

Mesma caixa e mesmo AP (2,4 GHz, 20 MHz, −26 dBm, BSSID travado), boot
limpo por driver, `iperf3` TCP de 10 s por sentido, conferido pelos
contadores de bytes do `wlan0` (subida / descida, Mbit/s):

| driver | vazão |
|---|---|
| port do fabricante corrigido (`6051`, associa em legacy) | 9,0 / 8,5 |
| reescrita `ssv6xxx` (legacy) | 12,4 / 8,5 |
| **este wrapper (HT, MCS 7)** | **23,9 / 28,4** |

O procedimento de medição (scripts parametrizados) está em
[`ssv6x5x-wrapper/bench`](https://github.com/eloirotava/ssv6x5x-wrapper).

### Limitações conhecidas

- Herda o comportamento do driver original, defeitos incluídos: no RK3229,
  WPA2-Enterprise (PEAP) associa mas o EAP não completa.
- O módulo recusa `rmmod` (*busy*); para trocar de driver, reinicie.
- Os drivers atendem o mesmo cartão SDIO (0x3030:0x3030): bloqueie o
  carregamento automático dos outros (`install ssv6051 /bin/false`) antes de
  carregar este, ou os dois módulos colidem.
