# Experimental patches for the GPU driver's Android build

A patch here is written, built and run, but **not measured well enough to
be the default**.  `SLATE_GPU_EXPERIMENTAL=1 android/gpu/build.sh` applies
a patch here in place of the one in `../patches` with the same number.

There is none at the moment.

## History

`0002-egl-android-present-from-a-thread.patch` was here until 2026-12-03
and is now `../patches/0002-...`, the default.  It gives the surface two
images and a thread: `eglSwapBuffers` waits for the frame before, takes a
buffer from the window, waits for the GPU and hands the image over; the
thread copies and queues while the application draws its next frame into
the other image.  Measured on a quiet iPad with `../tests/ab.sh`
(Shattered Pixel Dungeon's title screen, the same library, twice each):
22.7 and 23.1 frames a second with the copy inside `eglSwapBuffers`, 28.1
and 28.7 with the thread; 29.9, the game's limit, in the dungeon.
`debug.slate.egl.sync=1` still puts the copy back into `eglSwapBuffers`
for applications started after it is set: the way back if the thread is
ever suspected.  The patch it replaced
(`0002-egl-android-copy-out-at-swap-without-dma-bufs.patch`) is in git's
history, and in the library of the milestones up to `ipad-nbd-20261203`.
