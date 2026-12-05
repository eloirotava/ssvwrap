#!/bin/sh
# prefixa.sh OBJCOPY NM entrada.o prefixo saida.o
# Renomeia todo simbolo global definido no objeto combinado de um driver
# (ld -r do Kbuild) para PREFIXO+nome, tira exports (nomes repetidos entre
# os dois drivers) e passa __init/__exit para secoes normais: o init do
# driver pode rodar depois do carregamento, quando .init.text ja foi liberado.
# Nomes com o prefixo de cada driver: com ARM_UNWIND (kernels meson32) as
# tabelas .ARM.exidx.* dos dois drivers colidiam e o insmod dava EEXIST.
set -eu
OBJCOPY=$1 NM=$2 IN=$3 P=$4 OUT=$5
MAP=$OUT.syms
$NM -g --defined-only "$IN" | awk -v p="$P" '$3 != "" { print $3, p $3 }' | sort -u > "$MAP"
# chamadas ao mac80211 que passam por src/moderno.c (PMF, EAPOL)
printf "ieee80211_alloc_hw_nm ssvwrap_alloc_hw_nm\nieee80211_register_hw ssvwrap_register_hw\n" >> "$MAP"
# arquivos: firmware e .cfg embutidos como reserva (src/firmware.c)
printf "sdio_memcpy_toio ssvwrap_sdio_memcpy_toio\n" >> "$MAP"
printf "filp_open ssvwrap_filp_open\nrequest_firmware ssvwrap_request_firmware\nrelease_firmware ssvwrap_release_firmware\n" >> "$MAP"
$OBJCOPY --redefine-syms="$MAP" \
	--remove-section=.export_symbol --remove-section='.rel*.export_symbol' --remove-section='___ksymtab*' --remove-section='__ksymtab*' \
	--remove-section='__kstrtab*' --remove-section='__kcrctab*' \
	--rename-section .init.text=.text.${P}init \
	--rename-section .exit.text=.text.${P}exit --rename-section .exit.data=.data.${P}exit \
	--rename-section .init.data=.data.${P}init \
	--rename-section .init.rodata=.rodata.${P}init \
	--rename-section .ARM.exidx.init.text=.ARM.exidx.text.${P}init \
	--rename-section .ARM.exidx.exit.text=.ARM.exidx.text.${P}exit \
	"$IN" "$OUT"
echo "$P: $(wc -l < "$MAP") simbolos renomeados"
