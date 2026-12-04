# Experimental: the A5's video decoder

Nothing here is part of Slate OS Android Alpha 0.1: it is not built into
the kernel, the bundle or the system image, and the software decoders are
untouched.  VIDEO_ACCELERATION.md sections 7 and 8 are the record.

- `vxd-identify.sh` -- powers the decoder block from the tablet's Linux,
  reads its identification registers, powers it off.  Loads nothing.
