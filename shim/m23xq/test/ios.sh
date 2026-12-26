#!/bin/bash
# Boot the iOS root in QEMU (writes go to a qcow2 overlay). ios.sh SECONDS [6]: with 6, six cores at the
# phone's MPIDRs. Frame dumps every 60 s in out/ios[6]-*.fb.
cd "$(dirname "$0")"; O=out; Q="/c/Program Files/qemu/qemu-system-aarch64.exe"; T=${1:-600}; N=${2:-}
stub=stub-ufs.elf smp=1 disk=qemu-run; [ "$N" = 6 ] && stub=stub-smp.elf smp=81 disk=qemu-smp; rm -f $O/ios$N-*.fb
{ for ((s=60;s<=T;s+=60)); do sleep 60; echo "pmemsave 0xa0000000 10402560 $O/ios$N-$s.fb"; echo "info registers"; done; sleep 2; echo quit; } | "$Q" -nic none -M virt,gic-version=3,virtualization=on,highmem-ecam=off -accel tcg,thread=multi -cpu cortex-a76 -smp $smp -m 5G -display none -serial null -monitor stdio -no-reboot -drive if=none,id=d,format=qcow2,cache=writeback,file=D:/M23-ios/$disk.qcow2 -device ufs,id=u,addr=1 -device ufs-lu,drive=d,lun=0 -device loader,file=$O/$stub,cpu-num=0 -device loader,file=../out/Image,addr=0x48080000,force-raw=on -device loader,file=D:/M23-backup/fdt.dtb,addr=0x4a000000,force-raw=on -device loader,addr=0xa8bfe000,force-raw=on,file=$O/iosq$N.payload > $O/ios$N.mon 2>&1
echo "qemu exit $?"
