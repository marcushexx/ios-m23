#!/bin/bash
# UFS test in QEMU against writable disks: good, wrong checksum, host left off. Needs out/{stub-ufs,stub-ufsoff}.elf,
# out/ufsq.payload, out/disk-{ok,crc,off}.img, out/disk.sha and ../out/{ufsq,ufsbad}/Image. Checks no disk byte changed.
cd "$(dirname "$0")"; O=out; Q="/c/Program Files/qemu/qemu-system-aarch64.exe"; FDT=${FDT:-D:/M23-backup/fdt.dtb}
go() { n=$1 stub=$2 img=$3 disk=$4 t=$5; { sleep $t; echo "pmemsave 0xa0000000 10402560 $O/$n.fb"; echo "info registers"; sleep 2; echo quit; } | timeout $((t+15)) "$Q" -nic none -M virt,gic-version=3,virtualization=on,highmem-ecam=off -cpu cortex-a76 -smp 1 -m 5G -display none -serial null -monitor stdio -no-reboot -d int,guest_errors -D $O/$n.qlog -drive if=none,id=d,format=raw,file=$O/$disk -device ufs,id=u,addr=1 -device ufs-lu,drive=d,lun=0 -device loader,file=$O/$stub,cpu-num=0 -device loader,file=../out/$img/Image,addr=0x48080000,force-raw=on -device loader,file=$FDT,addr=0x4a000000,force-raw=on -device loader,addr=0xa8bfe000,force-raw=on,file=$O/ufsq.payload > $O/$n.mon 2>&1; }
rm -f $O/u-*.fb
go u-ok stub-ufs.elf ufsq disk-ok.img ${1:-45} & go u-crc stub-ufs.elf ufsbad disk-crc.img 25 & go u-off stub-ufsoff.elf ufsq disk-off.img 15 & wait
r=0; for n in u-ok u-crc u-off; do [ -s $O/$n.fb ] || { echo "$n: DID NOT RUN"; grep -a "aarch64.exe:" $O/$n.mon; r=1; }; done
for d in ok crc off; do [ "$(sha256sum $O/disk-$d.img | cut -c1-64)" = "$(cat $O/disk.sha)" ] && echo "disk-$d unchanged" || { echo "disk-$d CHANGED"; r=1; }; done; exit $r
