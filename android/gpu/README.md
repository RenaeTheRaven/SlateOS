# The GPU under Android

Mesa 26.1.8 with this port's Gallium driver for the PowerVR SGX543MP2
(`devices/a5/mesa`, the Linux edition's), built for Android 8.1: bionic,
armeabi-v7a, API 27.  What it gives: OpenGL ES 2.0 and 1.1 on the GPU for
applications that ask for GL.  What it does not touch: the screen's
composition (`hwcomposer.k93`, on the CPU), gralloc (`gralloc.default`,
ashmem), video, and the system's own processes.

## Building

```bash
android/gpu/build.sh            # NDK r27c + Mesa at the pin, in a container
android/scripts/build.sh build  # finds the output and puts it in the image
```

Output: `/mnt/development/SlateAndroid/mesa/out/vendor/` -- `lib/egl/
libEGL_mesa.so`, `libGLESv1_CM_mesa.so`, `libGLESv2_mesa.so`, `lib/
libgallium_dri.so`, and test programs in `bin/` (not part of the image).
`MESA_SEED=/a/local/mesa/clone` saves the download.  Without that output
`android/scripts/build.sh` builds the image it built before: software GL
only.

## The pieces

| piece | where |
|---|---|
| the driver and its glue in Mesa | `devices/a5/mesa/files`, `devices/a5/mesa/mesa.patch` (shared with the Linux edition, unchanged) |
| Android's window formats (RGBA/RGBX 8888) as render targets; the pack's path | `patches/0001` |
| a window without dma-bufs: render to the driver's own image, copy it into the window's buffer at `eglSwapBuffers` | `patches/0002` |
| one copy of the emulated-TLS run time for libgallium, libEGL and libGLES* (before API 29 there is no ELF TLS) | `patches/0003` |
| no `atrace_init()` on Android 8 | `patches/0004` |
| which GL a process loads; SwiftShader when the GPU cannot be used | `android/patches/frameworks/native/0001` (`ro.slate.app_egl`, `persist.slate.app_egl`) |
| the driver's data, mounted at `/vendor/etc/sgx2d` | `android/target/slate-android` (`GPU_PACK`) |

**The pack** is the driver's data: a template frame and the kernel's
per-frame data, computed from Apple's firmware for this iPad
(`devices/a5/docs/GPU.md`: `./cascadia a5 firmware`, `./cascadia a5 dev
gpu`; the result is `devices/a5/build/sgx2d/pack`).  It is Apple-derived,
so it is in no image and not in this repository.  Copy it to the store as
`gpu/sgx2d/`; `slate-android start` binds it over `/vendor/etc/sgx2d`.
Without it every application gets SwiftShader, and nothing else changes.

**Why a copy at swap.**  Mesa's Android platform expects window buffers it
can import as dma-bufs.  `gralloc.default`'s are ashmem, shared with a
composer that reads them on the CPU.  Rather than replace gralloc and the
composer under a working system, the EGL platform notices that the import
fails and from then on renders each window into an image of the driver's
own and copies it out at `eglSwapBuffers` -- what a software renderer does,
with the drawing done by the GPU.  The price is the copy: 13 ms for
1024x768, read out of write-combined memory (`slate-readback`).

## Testing on the iPad

```bash
adb push /mnt/development/SlateAndroid/mesa/out/vendor/bin/. /data/local/tmp/gpu/
adb shell 'cd /data/local/tmp/gpu && export LD_LIBRARY_PATH=/vendor/lib/egl &&
    for t in glclear gltri glfs gltex glblend gldepth glstencil glcull glvtx glmip; do ./$t | tail -1; done;
    ./slate-readback'
```

Each draws on the GPU into a render target, reads it back and checks the
pixels.  With a driver that is not in the image yet: push the libraries
somewhere, point `LD_LIBRARY_PATH` there instead, and set `SGX_PACK` if the
pack is not mounted.

`adb shell setprop persist.slate.app_egl swiftshader` puts applications
started after it on the software renderer; `''` returns to the image's
default.  `adb logcat -s libEGL` shows which was loaded.

## The copy at swap, and its thread

Window buffers here are ashmem (`gralloc.default`) and cannot be imported
by the GPU, so a frame is drawn into an image of the driver's own and
copied out: 13 ms for the full screen.  A thread does the copying
(`patches/0002`), so the application draws its next frame meanwhile: 28
frames a second where the copy inside `eglSwapBuffers` gave 23
(`experimental/README.md` has the measurement).
`adb shell setprop debug.slate.egl.sync 1` puts the copy back into
`eglSwapBuffers` for applications started after it.  `tests/measure.sh`
and `tests/ab.sh` are the tablet-side scripts that compare the two.

`android/gpu/experimental/` is for patches not yet measured
(`SLATE_GPU_EXPERIMENTAL=1 android/gpu/build.sh`); it is empty now.

## Not there

- `EGLImage`s made from gralloc buffers (`SurfaceTexture`: a camera
  preview or a video frame as a GL texture) -- the import fails as it does
  for windows, and nothing copies in that direction yet.
- OpenGL ES 3; Vulkan.
- The GPU in SurfaceFlinger: composition is the CPU's, and a screenshot is
  still rendered by SwiftShader.
- A cached way to read render targets (kernel work): it would cut most of
  the 13 ms, which since image 28 is the copying thread's CPU time (about
  a third of a core at 28 frames a second) rather than the application's.
  Scoped, not written: the objects are shmem pages mapped write-combined
  for user space (`apple_sgx_drm.c`); an ioctl that invalidates the CPU's
  cache for the pages (`dma_sync_sgtable_for_cpu`) and copies rows out
  through the kernel's ordinary cached mapping would read them at memory
  speed, and Mesa would fall back to today's path on a kernel without it.
  It needs a new kernel, so a boot from iOS to try.
