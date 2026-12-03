#!/usr/bin/env python3
"""Lista de registradores a comparar entre drivers: os enderecos das tabelas
phy_setting e de RF do fabricante, mais o bloco do PMU (0xc0001d00..3c).
Gera src/regs.h (para o despachante) e caixa/regs.txt (para o script da caixa).
  gera-regs.py <ssv6200_configuration.h>"""
import re
import sys

s = open(sys.argv[1], errors="replace").read()
addrs = set()
for name in ("phy_setting", "ssv6200_rf_tbl", "asic_rf_setting"):
    for m in re.finditer(name + r"\[\]\s*=\s*\{(.*?)\};", s, re.S):
        addrs |= {int(a, 16) for a, _ in
                  re.findall(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+)\s*\}", m.group(1))}
addrs |= {0xc0001d00 + 4 * i for i in range(16)}
a = sorted(addrs)
with open("src/regs.h", "w") as f:
    f.write("/* gerado por tools/gera-regs.py: phy_setting, tabelas de RF e PMU */\n")
    f.write("static const u32 regs_comparar[] = {\n")
    for i in range(0, len(a), 6):
        f.write("\t" + ", ".join(f"0x{x:08x}" for x in a[i:i + 6]) + ",\n")
    f.write("};\n")
open("caixa/regs.txt", "w").write("\n".join(f"0x{x:08x}" for x in a) + "\n")
print(len(a), "registradores")
