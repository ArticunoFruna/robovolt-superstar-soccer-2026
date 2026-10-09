# build_app.tcl - Recompila la aplicación en el workspace ya creado y regenera BOOT.BIN.
# Uso: xsct sw/scripts/build_app.tcl
set root [file normalize [file join [file dirname [info script]] ../..]]
setws "$root/build/vitis"
app build -name robovolt
set elf "$root/build/vitis/robovolt/Release/robovolt.elf"
exec bootgen -arch zynq -image "$root/build/boot.bif" -o "$root/build/BOOT.BIN" -w on
file copy -force $elf "$root/build/robovolt.elf"
puts "==> build/BOOT.BIN y build/robovolt.elf listos"
