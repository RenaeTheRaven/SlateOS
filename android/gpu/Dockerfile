# The image Mesa is built in for Android: Debian (the NDK's compilers are
# glibc programs) with Meson and what Mesa's generators need.
FROM debian:trixie-slim
RUN apt-get update -qq && apt-get install -y -qq --no-install-recommends \
        meson ninja-build pkgconf python3 python3-mako python3-yaml python3-packaging \
        bison flex git ca-certificates xz-utils patchelf file gcc g++ libc6-dev >/dev/null && \
    rm -rf /var/lib/apt/lists/*
