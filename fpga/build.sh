#!/bin/bash
# Reconstrói o soc_system.rbf (S08 + S09 + S11) a partir do projeto original da Terasic (CD da Terasic, ver docs/40-Fontes/fontes-externas.md)
# + os arquivos deste diretório. Quartus Prime Lite 25.1std (QUARTUS_ROOTDIR ou ~/altera_lite/25.1std/quartus).
# Uso: fpga/build.sh [dir_de_trabalho]   (padrão ~/dev/aracno_fpga_work/build; ~18 min)
# Requer o projeto Quartus do CD da Terasic (Spider CD-ROM 1.0.1, Program/DE0_NANO_SOC_SPIDER): TERASIC_CD aponta para essa pasta.
# Saída: <dir>/soc_system.rbf (copiar para a partição 1 do microSD) e <dir>/hps_0.h (igual a fpga/hps_0.h exceto o
# timestamp do sysid — por isso o sha256 do .rbf muda a cada build: reprodutível em função, não bit a bit).
set -eu
REPO=$(cd "$(dirname "$0")/.." && pwd)
W=${1:-$HOME/dev/aracno_fpga_work/build}
Q=${QUARTUS_ROOTDIR:-$HOME/altera_lite/25.1std/quartus}
TERASIC_CD="${TERASIC_CD:-$HOME/dev/aracno_backup/spider-cd/Program/DE0_NANO_SOC_SPIDER}"
if [ ! -f "$TERASIC_CD/DE0_Nano_SoC_golden_top.qsf" ]; then
    echo "erro: projeto Quartus da Terasic não encontrado em $TERASIC_CD" >&2
    echo "baixe o CD do DE0-Nano-SoC Spider na página da Terasic (link em docs/40-Fontes/fontes-externas.md), extraia e aponte TERASIC_CD para a pasta Program/DE0_NANO_SOC_SPIDER dentro do CD" >&2
    exit 1
fi
export PATH="$Q/bin:$Q/sopc_builder/bin:$PATH"
# Segurança: só apaga um diretório que seja claramente de build (vazio ou com marcador de build anterior).
if [ -e "$W" ] && [ -n "$(ls -A "$W")" ] && [ ! -f "$W/.aracno_fpga_build" ]; then
    echo "recusado: $W existe, não está vazio e não é um build anterior" >&2; exit 1
fi
rm -rf "$W" && mkdir -p "$W" && touch "$W/.aracno_fpga_build"
cp -r "$TERASIC_CD/." "$W/"
# O Qsys regenera soc_system/; os arquivos gerados pelo Qsys 14.0 do CD conflitam (o build validado nunca os recebeu).
rm -rf "$W/soc_system" "$W/.qsys_edit" "$W"/*.sof "$W"/soc_system.rbf "$W"/soc_system.sopcinfo
cp "$REPO/fpga/DE0_Nano_SoC_golden_top.v" "$REPO/fpga/DE0_Nano_SoC_golden_top.qsf" "$REPO/fpga/DE0_Nano_SoC_golden_top.sdc" "$W/"
mkdir -p "$W/ip/cam" && cp "$REPO/fpga/cam/cam_capture.v" "$REPO/fpga/cam/cam_capture_hw.tcl" "$W/ip/cam/"
mkdir -p "$W/ip/medula" && cp "$REPO/fpga/medula/medula.v" "$REPO/fpga/medula/medula_hw.tcl" "$W/ip/medula/"
cd "$W"
SP='$,.,ip/spider,ip/cam,ip/medula'
qsys-script --system-file=soc_system.qsys --script="$REPO/fpga/s08_add_components.tcl" --search-path="$SP"
qsys-script --system-file=soc_system.qsys --script="$REPO/fpga/s09_add_camera.tcl" --search-path="$SP"
qsys-script --system-file=soc_system.qsys --script="$REPO/fpga/s11_add_medula.tcl" --search-path="$SP"
qsys-generate soc_system.qsys --synthesis=VERILOG --output-directory=soc_system --family="Cyclone V" \
    --part=5CSEMA4U23C6 --search-path="$SP"
quartus_sh --flow compile DE0_Nano_SoC_golden_top
quartus_cpf -c DE0_Nano_SoC_golden_top.sof soc_system.rbf     # sem compressão, como o sof_to_rbf.bat da Terasic
sopc-create-header-files soc_system.sopcinfo --single hps_0.h --module hps_0
# SYSID_QSYS_TIMESTAMP é a hora da geração: o build se reproduz em função, não bit a bit.
if diff -q <(tr -d '\r' < hps_0.h | grep -v SYSID_QSYS_TIMESTAMP) <(grep -v SYSID_QSYS_TIMESTAMP "$REPO/fpga/hps_0.h"); then
    echo "hps_0.h igual ao do repo (exceto timestamp)"
else
    echo "ATENÇÃO: hps_0.h difere do repo — atualizar fpga/hps_0.h e rodar make -C firmware test" >&2; exit 1
fi
sha256sum soc_system.rbf
