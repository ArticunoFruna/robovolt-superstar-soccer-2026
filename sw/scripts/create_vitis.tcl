# create_vitis.tcl
# Crea el workspace de Vitis 2023.1 (classic), compila la aplicación y genera
# BOOT.BIN para arrancar desde la SD (actividad AC4).
# Uso: xsct sw/scripts/create_vitis.tcl
#
#   build/vitis/rv_platform   plataforma (FSBL + BSP standalone con xilffs)
#   build/vitis/robovolt      aplicación (las fuentes son enlaces a sw/app/src)
#   build/BOOT.BIN            FSBL + bitstream + aplicación

set root [file normalize [file join [file dirname [info script]] ../..]]
set ws   "$root/build/vitis"
set xsa  "$root/build/robovolt.xsa"

file delete -force $ws
file mkdir $ws
setws $ws

# ---------------------------------------------------------------- plataforma
platform create -name rv_platform -hw $xsa -proc ps7_cortexa9_0 -os standalone -out $ws
platform active rv_platform
domain active standalone_domain
bsp setlib -name xilffs
bsp config use_lfn 1                 ;# nombres largos (canciones en la SD)
bsp config use_strfunc 1
bsp config stdin  ps7_uart_1
bsp config stdout ps7_uart_1
platform generate

# ---------------------------------------------------------------- aplicación
app create -name robovolt -platform rv_platform -domain standalone_domain \
    -template {Empty Application(C)} -lang c
importsources -name robovolt -path "$root/sw/app/src" -soft-link
app config -name robovolt build-config release
app config -name robovolt -add include-path "$root/sw/app/src"
app config -name robovolt -add libraries m
app config -name robovolt -set compiler-optimization {Optimize most (-O3)}
app config -name robovolt -add compiler-misc {-std=gnu11 -Wall}

# heap grande para analizar archivos MIDI, stack de 64 KB
set ld "$ws/robovolt/src/lscript.ld"
set fh [open $ld r]; set txt [read $fh]; close $fh
regsub {_STACK_SIZE : 0x[0-9A-Fa-f]+} $txt {_STACK_SIZE : 0x10000} txt
regsub {_HEAP_SIZE : 0x[0-9A-Fa-f]+}  $txt {_HEAP_SIZE : 0x400000}  txt
set fh [open $ld w]; puts -nonewline $fh $txt; close $fh

app build -name robovolt

# ---------------------------------------------------------------- BOOT.BIN
set fsbl "$ws/rv_platform/export/rv_platform/sw/rv_platform/boot/fsbl.elf"
set bit  "$root/build/robovolt.bit"
set elf  "$ws/robovolt/Release/robovolt.elf"
set bif  "$root/build/boot.bif"
set fh [open $bif w]
puts $fh "the_ROM_image:\n{\n  \[bootloader\] $fsbl\n  $bit\n  $elf\n}"
close $fh
exec bootgen -arch zynq -image $bif -o "$root/build/BOOT.BIN" -w on
file copy -force $elf "$root/build/robovolt.elf"
puts "==> build/BOOT.BIN y build/robovolt.elf listos"
