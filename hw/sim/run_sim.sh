#!/usr/bin/env bash
# Corre los testbenches de los IP con xsim (Vivado 2023.1) en modo batch.
# Uso:  hw/sim/run_sim.sh [lcd|adc|audio|all]
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="$ROOT/build/sim"
VIVADO_SETTINGS="${VIVADO_SETTINGS:-/tools/Xilinx/Vivado/2023.1/settings64.sh}"

# Arreglo de libstdc++ de esta máquina (ver ~/.config/xilinx/fix_libstdcxx.sh)
[ -f "$HOME/.config/xilinx/fix_libstdcxx.sh" ] && source "$HOME/.config/xilinx/fix_libstdcxx.sh"
source "$VIVADO_SETTINGS"

IP="$ROOT/hw/ip"
SIM="$ROOT/hw/sim"
COMMON="$IP/common/rv_axil_slave.vhd $SIM/tb_axil_pkg.vhd"

run_tb () {
    local name=$1; shift
    local dir="$OUT/$name"
    mkdir -p "$dir" && cd "$dir"
    echo "=== $name ==="
    xvhdl --2008 $COMMON "$@" > xvhdl.log || { cat xvhdl.log; return 1; }
    xelab --debug off -s "$name" "work.$name" > xelab.log || { cat xelab.log; return 1; }
    xsim "$name" -R > xsim.log 2>&1 || true
    grep -E "Note:|Error:|Failure:|Warning:" xsim.log | sed 's/^/  /' | grep -v "^  Time:" || true
    if grep -q "PASA" xsim.log; then echo ">>> $name PASA"; else echo ">>> $name FALLA"; return 1; fi
}

what="${1:-all}"
rc=0
if [[ $what == lcd || $what == all ]]; then
    run_tb tb_rv_lcd "$IP/rv_lcd/hdl/rv_lcd_core.vhd" "$IP/rv_lcd/hdl/rv_lcd.vhd" "$SIM/tb_rv_lcd.vhd" || rc=1
fi
if [[ $what == adc || $what == all ]]; then
    run_tb tb_rv_adc "$IP/rv_adc/hdl/rv_adc_core.vhd" "$IP/rv_adc/hdl/rv_adc.vhd" "$SIM/tb_rv_adc.vhd" || rc=1
fi
if [[ $what == audio || $what == all ]]; then
    run_tb tb_rv_audio "$IP/rv_audio/hdl/rv_audio_core.vhd" "$IP/rv_audio/hdl/rv_audio.vhd" "$SIM/tb_rv_audio.vhd" || rc=1
fi
exit $rc
