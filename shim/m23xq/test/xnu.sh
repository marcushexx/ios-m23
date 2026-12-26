#!/bin/bash
# Boot the real kernel in QEMU through the real loader. usage: xnu.sh SECONDS NAME... (out/NAME.payload)
cd "$(dirname "$0")"; O=out; Q="/c/Program Files/qemu/qemu-system-aarch64.exe"; FDT=${FDT:-D:/M23-backup/fdt.dtb}; T=$1; shift
for n in "$@"; do
{ sleep $T; echo "pmemsave 0xa0000000 10402560 $O/$n.fb"; echo "info registers"; sleep 3; echo quit; } | timeout $((T+20)) "$Q" -M virt,gic-version=3,virtualization=on -cpu ${CPU:-cortex-a76} -smp 1 -m 5G -display none -serial file:$O/$n.serial -monitor stdio -no-reboot -d int,guest_errors -D $O/$n.qlog \
 -device loader,file=$O/stub.elf,cpu-num=0 -device loader,file=../out/Image,addr=0x48080000,force-raw=on -device loader,file=$FDT,addr=0x4a000000,force-raw=on -device loader,addr=0xa8bfe000,force-raw=on,file=$O/$n.payload > $O/$n.mon 2>&1 &
done; wait
