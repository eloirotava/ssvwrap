# Kbuild do wrapper. Usa as flags originais do fabricante
# (vendor/platform-config.mak) e troca so o que e de plataforma.
KMODULE_NAME := ssv6051_original

include $(src)/platform-config.mak
# Flags do fabricante, menos as que um compilador novo nao aguenta.
ccflags-y := $(filter-out -Werror -g,$(ccflags-y))

# Plataforma: Linux generico (no lugar do s905/Android de ssv6051.cfg).
ccflags-y += -DCONFIG_SSV_BUILD_AS_ONE_KO
ccflags-y += -DCONFIG_FW_ALIGNMENT_CHECK
ccflags-y += -DCONFIG_PLATFORM_SDIO_OUTPUT_TIMING=3
ccflags-y += -DCONFIG_PLATFORM_SDIO_BLOCK_SIZE=128
ccflags-y += -DMULTI_THREAD_ENCRYPT
ccflags-y += -DCONFIG_SSV_OPENFILE_LOADFW
ccflags-y += -DCONFIG_SSV_RSSI
# Dispara o envio ao enfileirar (mmc_signal_sdio_irq). O kernel da Amlogic
# tinha IRQ de SDIO de verdade; no mainline muitos hosts (meson-gx-mmc sem
# cap-sdio-irq) so fazem polling, e sem isto cada pacote espera um tick.
ccflags-y += -DENABLE_WAKE_IO_ISR_WHEN_HCI_ENQUEUE

ccflags-y += -I$(src) -I$(src)/include -I$(src)/compat/include
ccflags-y += -include $(src)/compat/compat.h
CFLAGS_compat/compat.o := -DSSV_COMPAT_IMPL
# Codigo de 2015: avisos de compilador novo nao sao erro aqui.
ccflags-y += -Wno-error

$(shell env ccflags="$(ccflags-y)" bash $(src)/parser-conf.sh $(src)/include/ssv_conf_parser.h)

KERN_SRCS := ssvdevice/ssvdevice.c ssvdevice/ssv_cmd.c hci/ssv_hci.c
KERN_SRCS += smac/init.c smac/dev.c smac/ssv_rc.c smac/ssv_ht_rc.c smac/ap.c
KERN_SRCS += smac/ampdu.c smac/ssv6xxx_debugfs.c smac/sec_ccmp.c
KERN_SRCS += smac/sec_tkip.c smac/sec_wep.c smac/wapi_sms4.c smac/sec_wpi.c
KERN_SRCS += smac/efuse.c smac/ssv_pm.c hwif/sdio/sdio.c
KERN_SRCS += compat/platform.c compat/compat.c

$(KMODULE_NAME)-y := $(KERN_SRCS:.c=.o)
obj-m := $(KMODULE_NAME).o
