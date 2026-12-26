#!/bin/bash
# Build shim/m23xq/out/Image (the XNU loader) with Zig's bundled clang/lld.
# UFSTEST="-DUFS_TEST_BLOCKS=N -DUFS_TEST_CRC=0x..." OUT=dir also links the read-only UFS test.
set -euo pipefail
cd "$(dirname "$0")"; O=${OUT:-out}; mkdir -p $O; U=${UFSTEST:-}
ZIG=${ZIG:-$(ls "$LOCALAPPDATA"/Microsoft/WinGet/Packages/zig.zig_*/zig-*/zig.exe | tail -1)}
# No FP/SIMD: the bootloader leaves it trapped at EL1.
T="-target aarch64-freestanding-none -mcpu=generic+strict_align-neon-fp_armv8"
F="-O2 -DM23XQ -ffreestanding -fno-stack-protector -fno-sanitize=all -fno-pic -fno-unwind-tables -fno-asynchronous-unwind-tables -mgeneral-regs-only -Wall -Wextra"
pids=(); for s in start.S main.c ../console.c ../fdt.c ../loader.c ${U:+ufs_test.c}; do o=$O/$(basename "${s%.*}").o; "$ZIG" cc $T $F $U -c $s -o $o & pids+=($!); done
for p in "${pids[@]}"; do wait $p; done
"$ZIG" cc $T -nostdlib -static -Wl,-T,loader.ld -Wl,-e,_head -Wl,--build-id=none $O/{start,main,console,fdt,loader}.o ${U:+$O/ufs_test.o} -o $O/loader.elf
"$ZIG" objcopy -O binary $O/loader.elf $O/Image
truncate -s "$(od -An -t u8 -j 16 -N 8 $O/Image | tr -d ' ')" $O/Image
ls -l $O/Image
