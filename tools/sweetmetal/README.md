# sweetmetal: Metal for chosen apps on the M23

RedwoodMetal, a Metal driver plug-in on Mesa's freedreno, connected to our SweetGPU service.
backboardd keeps drawing the interface with OpenGL (`tools/sweetgl`).

| Path | What |
| --- | --- |
| `build.sh`, `.github/workflows/sweetmetal.yml` | fetch the pinned sources, build on macOS |
| `driver-patches/` | ios-sweet-gpu's `userland/metal/` patches to the donor, unchanged; 0100 and up are ours |
| `mesa-patches/` | our cache fix for CPU reads (from `tools/sweetgl/mesa/0003`) |
| `drm/` | the kernel layer: the donor's `redwood_drm_*` calls on `sweetdrm`, with a host test |
| `test/` | ios-sweet-gpu's `metaltest`; ours raises its own memory limit |

Sources (all MIT): ios-sweet-gpu ([limonetexd/ios-sweet](https://github.com/limonetexd/ios-sweet)) at b06900a,
oosexgang/hackios-xnu-userland at a79ff077, Mesa 25.0.7. No Apple code or firmware is included.

Kernel side: patch 0112. Boot-args `sweetmetal=1 sweetmetal_procs=<names>`.

## Arcturus

`arcturus/` builds another Metal driver, HakiOS's Arcturus, with IOS-veux's tables for the Adreno 619
(`a619.patch`, unchanged). IOS-veux reports it running on that GPU with iOS 16.7.16; on the M23 it
passes 27 of 28 `metaltest` cases (docs/M23XQ_GPU.md).
Only `sweet_transport.cpp` is ours: it answers Arcturus's kernel requests with `sweetdrm`, so the kernel stays as it
is. `arcturus/test/` runs it on a host under Arcturus's own `Gpu` class.

The result has RedwoodMetal's bundle and class name, because patch 0112 publishes those, and is installed by the same
`install-root.py`. It has its own list of processes, the same boot-arg `sweetmetal_procs=` (it looks for
`metal_procs=`); backboardd gets no device without `metal_ws=1`.

Sources (MIT): [oosexgang/hakios-xnu-kernel](https://github.com/oosexgang/hakios-xnu-kernel) at f6255b6,
[NMattyy/IOS-veux](https://github.com/NMattyy/IOS-veux) at a71731d, Mesa 25.0.7.
