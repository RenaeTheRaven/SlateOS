# QEMU for exercising Slate OS's Android edition without the iPad: the same
# Android image, launcher and kernel source on an emulated ARMv7 "virt"
# machine.  It proves userspace, not the iPad's drivers or its speed.
FROM debian:trixie-slim
RUN apt-get update && apt-get install -y --no-install-recommends \
        qemu-system-arm cpio gzip socat ca-certificates \
    && rm -rf /var/lib/apt/lists/*
