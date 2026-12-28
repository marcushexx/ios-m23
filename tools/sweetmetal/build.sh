#!/bin/bash
# Build the RedwoodMetal plug-in and its shader library for SweetGPU, on macOS.
#   build.sh WORK OUT
# After ios-sweet-gpu's tools/metal-build.sh (MIT). Donor: oosexgang/hackios-xnu-userland (MIT),
# Mesa 25.0.7 (MIT). driver-patches/ are ios-sweet-gpu's changes to the donor, in name order;
# mesa-patches/ go on after the donor's own; drm/ replaces the donor's kernel layer.
# OUT gets the files at their paths in the phone's root, and SHA256SUMS.
set -euo pipefail

DONOR_URL=https://github.com/oosexgang/hackios-xnu-userland.git
DONOR_SHA=a79ff0772a3454fd1ef127e181e5b3bce6c9ce18
MESA=25.0.7
MESA_SHA=592272df3cf01e85e7db300c449df5061092574d099da275d19e97ef0510f8a6
PREFIX=/redwood

HERE=$(cd "$(dirname "$0")" && pwd)
SWEETDRM=$HERE/../sweetgl/sweetdrm
mkdir -p "$1" "$2"
W=$(cd "$1" && pwd)
OUT=$(cd "$2" && pwd)
cd "$W"
export PATH="$(brew --prefix gpatch)/libexec/gnubin:$(brew --prefix bison)/bin:$PATH"

git init -q donor
git -C donor fetch -q --depth 1 "$DONOR_URL" "$DONOR_SHA"
git -C donor -c advice.detachedHead=false checkout -q FETCH_HEAD
for p in "$HERE"/driver-patches/*.patch; do
	git -C donor apply "$p"
done
curl -fsSL -o mesa.tar.xz https://archive.mesa3d.org/mesa-$MESA.tar.xz
echo "$MESA_SHA  mesa.tar.xz" | shasum -a 256 -c -
tar xJf mesa.tar.xz
M=$W/mesa-$MESA
for p in donor/tools/mesa/*.patch "$HERE"/mesa-patches/*.patch; do
	echo "patch $(basename "$p")"
	patch -s --no-backup-if-mismatch -d "$M" -p1 < "$p"
done
rm -rf "$M/src/compiler/air"
cp -r donor/tools/mesa/air "$M/src/compiler/air"
mkdir -p "$M/src/redwood-drm/sweet"
cp "$HERE"/drm/*.[ch] "$M/src/redwood-drm/"
cp "$SWEETDRM"/*.c "$SWEETDRM"/include/*.h "$M/src/redwood-drm/sweet/"
# redwood_drm.c looks surfaces up itself
sed -i.orig "s/link_args : \['-framework', 'IOKit', /&'-framework', 'IOSurface', /" "$M/meson.build"
grep -q "'IOSurface'" "$M/meson.build"

# the layer over a fake SweetGPU, on this Mac
clang -std=gnu11 -Wall -Wextra -fsanitize=address,undefined -g -DSWEETMETAL_HOST_TEST \
	-I"$M/src/redwood-drm" -I"$HERE/drm/test/stub" -I"$M/include" \
	"$M/src/redwood-drm/redwood_drm.c" "$HERE/drm/test/test_redwood_drm.c" -o test_redwood_drm
./test_redwood_drm

SDK=$(xcrun --sdk iphoneos --show-sdk-path)
CC=$(xcrun --sdk iphoneos -f clang)
CXX=$(xcrun --sdk iphoneos -f clang++)
cat > cross.ini <<INI
[binaries]
c = ['$CC', '-target', 'arm64-apple-ios16.0', '-isysroot', '$SDK']
cpp = ['$CXX', '-target', 'arm64-apple-ios16.0', '-isysroot', '$SDK']
objc = ['$CC', '-target', 'arm64-apple-ios16.0', '-isysroot', '$SDK']
ar = '$(xcrun -f ar)'
ranlib = '$(xcrun -f ranlib)'
strip = '$(xcrun -f strip)'
pkg-config = 'false'

[host_machine]
system = 'darwin'
subsystem = 'ios'
cpu_family = 'aarch64'
cpu = 'arm64'
endian = 'little'

[properties]
needs_exe_wrapper = true
INI
AIR=src/gallium/drivers/freedreno/libredwoodair.dylib
meson setup build "$M" --cross-file cross.ini --prefix=$PREFIX --libdir=lib --buildtype=release \
	-Db_ndebug=true --wrap-mode=nofallback -Dplatforms= -Dgallium-drivers=softpipe,freedreno \
	-Dfreedreno-kmds=msm -Dvulkan-drivers= -Dglx=disabled -Degl=disabled -Dgbm=disabled \
	-Dllvm=disabled -Dopengl=true -Dgles2=enabled -Dshader-cache=disabled -Dvalgrind=disabled \
	-Dlibunwind=disabled -Dglvnd=disabled -Dvideo-codecs= -Dtools= -Dgallium-vdpau=disabled \
	-Dgallium-va=disabled -Dgallium-xa=disabled -Dlmsensors=disabled -Dzstd=disabled \
	-Dxmlconfig=disabled -Dexpat=disabled -Dosmesa=true -Dshared-glapi=enabled -Dgles1=disabled \
	-Dbuild-tests=false
ninja -C build $AIR

iclang() {
	xcrun --sdk iphoneos clang -target arm64-apple-ios16.0 -isysroot "$SDK" -O1 "$@"
}
B=$OUT/System/Library/Extensions/RedwoodMetal.bundle
mkdir -p "$B" "$OUT$PREFIX/lib" "$OUT$PREFIX/bin" "$OUT$PREFIX/share/metaltest"
cp build/$AIR "$OUT$PREFIX/lib/libredwoodair.dylib"
xcrun strip -x "$OUT$PREFIX/lib/libredwoodair.dylib"
install_name_tool -id $PREFIX/lib/libredwoodair.dylib "$OUT$PREFIX/lib/libredwoodair.dylib"
D=donor/userland/src
iclang -I$D -bundle -framework Foundation -framework IOKit -framework Metal -lobjc \
	-o "$B/RedwoodMetal" $D/redwoodmetal.m $D/redwooddrawable.m
cp $D/metal_plugin.plist "$B/Info.plist"
iclang -fobjc-arc -Wall -Wextra -framework Foundation -framework Metal -framework IOSurface \
	-o "$OUT$PREFIX/bin/metaltest" "$HERE/test/metaltest.m"
xcrun -sdk iphoneos metal -c -mios-version-min=16.0 -o metaltest.air "$HERE/test/shaders.metal"
xcrun -sdk iphoneos metallib -o "$OUT$PREFIX/share/metaltest/default.metallib" metaltest.air

codesign -f -s - "$OUT$PREFIX/lib/libredwoodair.dylib"
codesign -f -s - "$OUT$PREFIX/bin/metaltest"
codesign -f -s - "$B"
nm -gU "$OUT$PREFIX/lib/libredwoodair.dylib" | grep -q ' T _rwa_device_open'
(cd "$OUT" && find . -type f ! -name SHA256SUMS -print0 | sort -z | xargs -0 shasum -a 256 | tee SHA256SUMS)
