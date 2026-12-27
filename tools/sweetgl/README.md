# sweetgl: OpenGL ES for the iOS interface on Adreno 619

Copied from `frokfrdk/ios-sweet`, branch `sunfish` at d0750fb (MIT, see `LICENSE`),
where it draws the iOS interface on a Pixel 4a. Changed for the M23: GPU id 619 in
`sweetdrm/sweetdrm.c`, and id and chip id 0x06010900 in its test. Mesa has 615, 616,
618 and 619 in one entry of `freedreno_devices.py`, so its settings are the same.

- `mesa/`: build script and patches for Mesa 26.2.5 (fetched by the workflow, not here)
- `sweetdrm/`: the libdrm calls Mesa needs, on top of the kernel's SweetGPU service
- `frontend/`: a small GLES frontend without a window system
- `eagl/`: `libsweeteagl.dylib`, which stands in for EAGLContext inside backboardd
- `test/`: test programs for the phone

Built by `.github/workflows/sweetgl.yml`, started by hand.
