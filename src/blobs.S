/* Firmware e .cfg da Icomm comprimidos com zstd no build, a partir de $(FWDIR) (fora do repo). */
	.section .rodata.ssvfw, "a"
	.balign 8
	.global ssvfw_b51_ini, ssvfw_b51_fim
ssvfw_b51_ini:	.incbin "fw/ssv6051-sw.bin.zst"
ssvfw_b51_fim:
	.balign 8
	.global ssvfw_c51_ini, ssvfw_c51_fim
ssvfw_c51_ini:	.incbin "fw/ssv6051-wifi.cfg.zst"
ssvfw_c51_fim:
	.balign 8
	.global ssvfw_b65_ini, ssvfw_b65_fim
ssvfw_b65_ini:	.incbin "fw/ssv6x5x-sw.bin.zst"
ssvfw_b65_fim:
	.balign 8
	.global ssvfw_c65_ini, ssvfw_c65_fim
ssvfw_c65_ini:	.incbin "fw/ssv6x5x-wifi.cfg.zst"
ssvfw_c65_fim:
