#!/bin/bash
# Build the Arcturus Metal plug-in for SweetGPU, on macOS.
#   build.sh WORK OUT
# After IOS-veux's userland/veuxarcturus/build.sh (MIT). Arcturus (MIT) is fetched at the commit below, a619.patch is
# veux's (the Adreno 619's tables), sweet_transport.cpp replaces Arcturus's kernel side. OUT is laid out as
# ../build.sh's, and takes RedwoodMetal's place: the kernel (patch 0112) names that bundle and class.
set -euo pipefail

URL=https://github.com/oosexgang/hakios-xnu-kernel.git
COMMIT=f6255b626910bede2f147b91f763af359119fd9f

HERE=$(cd "$(dirname "$0")" && pwd)
TOP=$HERE/..
SWEETDRM=$TOP/../sweetgl/sweetdrm
mkdir -p "$1" "$2"
W=$(cd "$1" && pwd)
OUT=$(cd "$2" && pwd)
cd "$W"
export PATH="$(brew --prefix gpatch)/libexec/gnubin:$(brew --prefix bison)/bin:$PATH"
SDK=$(xcrun --sdk iphoneos --show-sdk-path)

git init -q src
git -C src fetch -q --depth 1 "$URL" "$COMMIT"
git -C src config core.sparseCheckout true
echo '/graphics/arcturus/' > src/.git/info/sparse-checkout
git -C src -c advice.detachedHead=false checkout -q FETCH_HEAD
git -C src apply "$HERE/a619.patch"
A=$W/src/graphics/arcturus
# git apply can skip files without an error
grep -q "kChipId = 0x06010900" "$A/include/arcturus-engine/a6xx.hpp"
grep -q "metal_ws=1" "$A/runtime/ArcturusEngineCA.m"

# the kernel layer as ../build.sh lays it out (Mesa's msm_drm.h for it comes with Mesa, below)
mkdir -p drm/sweet
cp "$TOP"/drm/*.[ch] drm/
cp "$SWEETDRM"/*.c "$SWEETDRM"/include/*.h drm/sweet/

# Mesa's AIR front end and ir3. mk-mesa.sh wants HakiOS's cross compiler and llvm's archive tools: these are Xcode's.
export XNUDEPS=$W/deps
mkdir -p "$XNUDEPS/host/bin" "$W/bin"
for c in clang clang++; do
	printf '#!/bin/sh\nexec "%s" -miphoneos-version-min=16.0 -Qunused-arguments "$@"\n' "$(xcrun --sdk iphoneos -f $c)" \
		> "$XNUDEPS/host/bin/xnu-$c"
	chmod +x "$XNUDEPS/host/bin/xnu-$c"
done
for t in ar ranlib strip; do
	printf '#!/bin/sh\nexec "%s" "$@"\n' "$(xcrun --sdk iphoneos -f $t)" > "$W/bin/llvm-$t"
	chmod +x "$W/bin/llvm-$t"
done
export PATH=$W/bin:$PATH
(cd "$A" && THEOS=/nonexistent DARWIN_SDK=$SDK IOS_ARCH=arm64 bash tools/mk-mesa.sh) || {
	tail -40 "$XNUDEPS"/build/mesa/*.log
	exit 1
}
M=$XNUDEPS/build/mesa/mesa-25.0.7
printf 'include tools/compiler.mk\npf:\n\t@echo $(ARCTURUS_ENGINE_IOS_MESA_CXXFLAGS)\npl:\n\t@echo $(ARCTURUS_ENGINE_IOS_MESA_LIBS)\n' > mesa.mk
read -ra MESAFLAGS <<< "$(cd "$A" && IOS_ARCH=arm64 make -s -f "$W/mesa.mk" pf)"
read -ra MESALIBS <<< "$(cd "$A" && IOS_ARCH=arm64 make -s -f "$W/mesa.mk" pl)"
[ ${#MESAFLAGS[@]} -gt 10 ] && [ ${#MESALIBS[@]} -gt 10 ]

# the adapter under Arcturus's own Gpu class, over a fake SweetGPU, on this Mac
T=(-fsanitize=address,undefined -g -Wall -Wextra -Idrm -I"$TOP/drm/test/stub" -I"$M/include")
clang -std=gnu11 "${T[@]}" -DSWEETMETAL_HOST_TEST -c drm/redwood_drm.c -o host_drm.o
clang++ -std=c++17 "${T[@]}" -I"$A/include" "$A/src/gpu.cpp" "$HERE/sweet_transport.cpp" \
	"$HERE/test/test_transport.cpp" host_drm.o -o test_transport
./test_transport

ios() {
	local c=$1
	shift
	xcrun --sdk iphoneos "$c" -target arm64-apple-ios16.0 -isysroot "$SDK" -O2 "$@"
}
mkdir -p obj
jobs=()
# a6xx.hpp's fui() is constexpr with __builtin_signbit, which Apple's clang only takes at run time; nothing needs it before
for f in pm4 gpu command compute texture render link compiler metallib c_api fake_gpu; do
	ios clang++ -std=c++17 -Wno-invalid-constexpr -I"$A/include" -I"$A" -DARCTURUS_ENGINE_MESA "${MESAFLAGS[@]}" \
		-c "$A/src/$f.cpp" -o obj/$f.o & jobs+=($!)
done
ios clang++ -std=c++17 -Wall -Wextra -I"$A/include" -Idrm -I"$M/include" -c "$HERE/sweet_transport.cpp" \
	-o obj/transport.o & jobs+=($!)
ios clang -std=gnu11 -Wall -Wextra -Idrm -I"$M/include" -c drm/redwood_drm.c -o obj/drm.o & jobs+=($!)
for f in ArcturusEngineCA.m ca_paths.c hakios_metallib.c; do
	ios clang -fno-objc-arc -DArcturusDevice=RedwoodMetalDevice -I"$A/include" -I"$A" -I"$A/runtime" \
		-c "$A/runtime/$f" -o "obj/rt_${f%.*}.o" & jobs+=($!)
done
fail=0
for j in "${jobs[@]}"; do
	wait "$j" || fail=1
done
[ $fail = 0 ]

B=$OUT/System/Library/Extensions/RedwoodMetal.bundle
mkdir -p "$B" "$OUT/redwood/bin" "$OUT/redwood/share/metaltest"
ios clang++ -bundle -o "$B/RedwoodMetal" obj/*.o -framework Foundation -framework Metal -framework IOKit \
	-framework IOSurface -framework CoreFoundation -framework QuartzCore -lobjc "${MESALIBS[@]}"
sed -e 's/<string>ArcturusEngine</<string>RedwoodMetal</' -e 's/<string>ArcturusDevice</<string>RedwoodMetalDevice</' \
	"$A/runtime/ArcturusEngine.plist" > "$B/Info.plist"
plutil -lint "$B/Info.plist"
nm "$B/RedwoodMetal" | grep 'OBJC_CLASS_\$_RedwoodMetalDevice'
xcrun strip -x "$B/RedwoodMetal"
ios clang -fobjc-arc -Wall -Wextra -framework Foundation -framework Metal -framework IOSurface \
	-o "$OUT/redwood/bin/metaltest" "$TOP/test/metaltest.m"
xcrun -sdk iphoneos metal -c -mios-version-min=16.0 -o metaltest.air "$TOP/test/shaders.metal"
xcrun -sdk iphoneos metallib -o "$OUT/redwood/share/metaltest/default.metallib" metaltest.air

codesign -f -s - "$OUT/redwood/bin/metaltest"
codesign -f -s - "$B"
(cd "$OUT" && find . -type f ! -name SHA256SUMS -print0 | sort -z | xargs -0 shasum -a 256 | tee SHA256SUMS)
