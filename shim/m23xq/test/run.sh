#!/bin/bash
# Loader test in QEMU: one good boot and three refusals, in parallel.
cd "$(dirname "$0")"; O=out; mkdir -p $O; Q="/c/Program Files/qemu/qemu-system-aarch64.exe"; FDT=${FDT:-D:/M23-backup/fdt.dtb}
ZIG=$(ls "$LOCALAPPDATA"/Microsoft/WinGet/Packages/zig.zig_*/zig-*/zig.exe | tail -1); L="cc -target aarch64-freestanding-none -nostdlib -static -Wl,-e,_start"
"$ZIG" $L -Wl,-T,stub.ld stub.S -o $O/stub.elf && "$ZIG" $L -Wl,-T,stub.ld fakekernel.S -o $O/fk.elf && "$ZIG" objcopy -O binary $O/fk.elf $O/fk.bin || exit 1
perl mkfake.pl $O/fk.bin $O/payload.bin; head -c 65536 $O/payload.bin | sed 's/SWEETXNU/NOTAXNU!/' > $O/nopayload.bin
perl -e 'open F,"<:raw","out/payload.bin";read F,$b,65536;substr($b,0x38,8)=pack"Q<",0xa0000000;open G,">:raw","out/overlap.bin";print G $b'
C="-M virt,gic-version=3,virtualization=on -cpu cortex-a55 -m 5G -display none -serial null -monitor stdio"
B="-device loader,file=$O/stub.elf,cpu-num=0 -device loader,file=../out/Image,addr=0x48080000,force-raw=on -device loader,file=$FDT,addr=0x4a000000,force-raw=on -device loader,addr=0xa8bfe000,force-raw=on,file=$O"
run() { n=$1; shift; { sleep 14; printf 'pmemsave 0xa0000000 10402560 %s\npmemsave 0x90000000 4096 %s\n' $O/$n.fb $O/$n.rep; [ $n = good ] && echo "pmemsave 0x10c000000 27262976 $O/$n.mem"; sleep 3; echo quit; } | timeout 40 "$Q" "$@" > $O/$n.mon 2>&1; }
run good $C $B/payload.bin & run nopayload $C $B/nopayload.bin & run overlap $C $B/overlap.bin &
run wrongboard -M virt,gic-version=3 -cpu cortex-a55 -m 5G -display none -serial null -monitor stdio -kernel ../out/Image & wait
echo "good boot:"; perl check.pl $O/payload.bin $O/good.rep $O/good.mem; r=$?
for n in nopayload overlap wrongboard; do [ "$(head -c 8 $O/$n.rep | xxd -p)" = 214b46554e584f4b ] && { echo "$n: FAIL kernel was started"; r=1; } || echo "$n: refused, kernel not started OK"; done; exit $r
