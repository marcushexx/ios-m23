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
