#!/usr/bin/env bash
# aura-cloud (apps/aura/aura-cloud.c) for the iPad: dynamically linked
# against the image's Alpine musl and OpenSSL 3, built in an ARMv7 Alpine
# container (emulated).  -> ui/build/aura-cloud
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
UI="$(cd "$HERE/../.." && pwd)"
run() { if docker info >/dev/null 2>&1; then docker "$@"; else sg docker -c "docker $(printf '%q ' "$@")"; fi; }
# the builder: ARMv7 Alpine with gcc and OpenSSL's headers, made once
if ! run image inspect slate-aura-build-armv7 >/dev/null 2>&1; then
    run rm -f slate-aura-mk >/dev/null 2>&1 || true
    run run --platform linux/arm/v7 --name slate-aura-mk alpine:3.24 apk add -q --no-cache gcc musl-dev openssl-dev
    run commit slate-aura-mk slate-aura-build-armv7 >/dev/null
    run rm slate-aura-mk >/dev/null
fi
mkdir -p "$UI/build"
run run --rm --user "$(id -u):$(id -g)" -v "$HERE":/src:ro -v "$UI/build":/out slate-aura-build-armv7 \
    sh -c 'gcc -O2 -Wall -Wextra -o /out/aura-cloud /src/aura-cloud.c -lssl -lcrypto && strip /out/aura-cloud'
ls -l "$UI/build/aura-cloud"
