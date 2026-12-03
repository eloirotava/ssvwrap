# ssvwrap: SSV6051 + SSV6x5x (drivers originais Icomm) num so .ko.
#
#   make KDIR=/arvore/do/kernel ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-
#   make ... MINIMO=1        # build de uso: -Os, sem CLI/USB, strip --strip-unneeded
#   make ... EMBUTIR=1 FWDIR=/pasta/com/firmware
#                            # embute ssv6051-sw.bin, ssv6x5x-sw.bin e os .cfg
#                            # (zstd); o .ko resultante NAO e redistribuivel
#
# O .ko final fica em $(OUT)/mod/ssvwrap-s.ko. Sem EMBUTIR (o padrao) ele so
# tem codigo GPL e le firmware/.cfg de /lib/firmware, como os originais.
#
# As fontes dos dois wrappers (codigo da Icomm + compat) vem dos commits
# fixados abaixo (git archive); nada do fabricante e copiado para ca.
#   https://github.com/eloirotava/ssv6051-wrapper   (REV51)
#   https://github.com/eloirotava/ssv6x5x-wrapper   (REV65)
SRC51 ?= ../ssv6051-wrapper
REV51 ?= 96fbc43
SRC65 ?= ../ssv6x5x-wrapper
REV65 ?= 22e9a99
EMBUTIR ?= 0
FWDIR ?=

KDIR ?= /lib/modules/$(shell uname -r)/build
ARCH ?= arm
CROSS_COMPILE ?= arm-linux-gnueabihf-
OUT ?= $(CURDIR)/out/$(notdir $(KDIR))$(if $(MINIMO),-min)$(if $(filter 1,$(EMBUTIR)),-fw)

# Opcoes do kernel real que a arvore de headers perdeu e que mudam a struct
# module (sem elas o rmmod falha: exit nulo). Kernels Armbian meson64 (S905X)
# tem BTF de modulos; sem pahole, o make scripts/syncconfig reescreve .config
# e autoconf.h sem ele, mesmo quando os headers do pacote vieram com ele.
KREL := $(shell cat $(KDIR)/include/config/kernel.release 2>/dev/null)
ifneq ($(findstring meson64,$(KREL))$(findstring linux-6.18.38,$(KDIR)),)
KBTF := -DCONFIG_DEBUG_INFO_BTF=1 -DCONFIG_DEBUG_INFO_BTF_MODULES=1
endif
# Build minimo: codigo menor; o despachante troca o USB do 6x5x por stubs.
ifneq ($(MINIMO),)
KMIN := -Os -DSSVWRAP_MINIMO
STRIP_FLAGS := --strip-unneeded
else
STRIP_FLAGS := --strip-debug
endif
ifeq ($(EMBUTIR),1)
ifeq ($(FWDIR),)
$(error EMBUTIR=1 precisa de FWDIR com ssv6051-sw.bin, ssv6051-wifi.cfg, ssv6x5x-sw.bin e ssv6x5x-wifi.cfg)
endif
KEMB := -DSSVWRAP_EMBUTIR
FWS := ssv6051-sw.bin ssv6051-wifi.cfg ssv6x5x-sw.bin ssv6x5x-wifi.cfg
FWDEPS := $(addprefix $(FWDIR)/,$(FWS))
endif
KCFLAGS += $(KBTF) $(KMIN) $(KEMB)
KMAKE = $(MAKE) -C $(KDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) KBUILD_MODPOST_WARN=1 KCFLAGS="$(KCFLAGS)"

# Build minimo: tira da copia de build a opcao de CLI e o USB. O codigo do
# fabricante nao muda (CLI, debugfs e WAPI nao saem: ele depende deles).
define reduz
	$(if $(MINIMO),sed -i -E '/-DCONFIG_SSV6200_CLI_ENABLE/d' $(1)/*.mak)
	$(if $(MINIMO),sed -i -E 's#hwif/usb/usb\.c##g' $(1)/Kbuild)
endef

all: $(OUT)/mod/ssvwrap-s.ko

# 1. cada wrapper compila do jeito dele (patches, compat) ate o objeto combinado
$(OUT)/w51/build/ssv6051_original.o:
	rm -rf $(OUT)/w51; mkdir -p $(OUT)/w51
	git -C $(SRC51) archive $(REV51) | tar -x -C $(OUT)/w51
	$(MAKE) -C $(OUT)/w51 $(OUT)/w51/build/.stamp
	set -e; for p in $$(ls patches/w51/*.patch 2>/dev/null | sort); do \
		echo "patch $$p"; patch -s -p1 -d $(OUT)/w51/build < $$p; done
	$(call reduz,$(OUT)/w51/build)
	$(KMAKE) M=$(OUT)/w51/build ssv6051_original.o

$(OUT)/w65/build/ssv6x5x_original.o:
	rm -rf $(OUT)/w65; mkdir -p $(OUT)/w65
	git -C $(SRC65) archive $(REV65) | tar -x -C $(OUT)/w65
	$(MAKE) -C $(OUT)/w65 $(OUT)/w65/build/.stamp
	set -e; for p in $$(ls patches/w65/*.patch 2>/dev/null | sort); do \
		echo "patch $$p"; patch -s -p1 -d $(OUT)/w65/build < $$p; done
	$(call reduz,$(OUT)/w65/build)
	$(KMAKE) M=$(OUT)/w65/build ssv6x5x_original.o

# 2. firmware comprimido (so EMBUTIR=1)  3. simbolos renomeados  4. link
$(OUT)/mod/ssvwrap.ko: $(OUT)/w51/build/ssv6051_original.o $(OUT)/w65/build/ssv6x5x_original.o src/dispatch.c src/regs.h src/moderno.c src/espia.c src/firmware.c src/blobs.S src/Kbuild prefixa.sh $(FWDEPS)
	mkdir -p $(OUT)/mod/fw
	cp src/dispatch.c src/regs.h src/moderno.c src/espia.c src/firmware.c src/blobs.S src/Kbuild $(OUT)/mod/
ifeq ($(EMBUTIR),1)
	set -e; for f in $(FWS); do zstd -19 -q -f $(FWDIR)/$$f -o $(OUT)/mod/fw/$$f.zst; done
	{ echo '/* gerado pelo Makefile */'; \
	  echo "#define TAM_B51 $$(stat -c %s $(FWDIR)/ssv6051-sw.bin)"; \
	  echo "#define TAM_C51 $$(stat -c %s $(FWDIR)/ssv6051-wifi.cfg)"; \
	  echo "#define TAM_B65 $$(stat -c %s $(FWDIR)/ssv6x5x-sw.bin)"; \
	  echo "#define TAM_C65 $$(stat -c %s $(FWDIR)/ssv6x5x-wifi.cfg)"; } > $(OUT)/mod/fw/tamanhos.h
endif
	sh prefixa.sh $(CROSS_COMPILE)objcopy $(CROSS_COMPILE)nm $(OUT)/w51/build/ssv6051_original.o w51_ $(OUT)/mod/w51.o_shipped
	sh prefixa.sh $(CROSS_COMPILE)objcopy $(CROSS_COMPILE)nm $(OUT)/w65/build/ssv6x5x_original.o w65_ $(OUT)/mod/w65.o_shipped
	$(KMAKE) M=$(OUT)/mod $(if $(filter 1,$(EMBUTIR)),SSVWRAP_EMBUTIR=1) modules

$(OUT)/mod/ssvwrap-s.ko: $(OUT)/mod/ssvwrap.ko
	$(CROSS_COMPILE)strip $(STRIP_FLAGS) -o $@ $<

clean:
	rm -rf out

.PHONY: all clean
