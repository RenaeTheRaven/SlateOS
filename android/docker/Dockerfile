# The build environment for Slate OS's Android edition: AOSP 8.1 (android-8.1.0_r81)
# builds on the Ubuntu of its day.  OpenJDK 8 and Python 2 are what the 8.1
# build system calls; neither is installable on a current host without root.
FROM ubuntu:18.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
        openjdk-8-jdk-headless python python3 git-core gnupg flex bison gperf \
        build-essential zip unzip curl ca-certificates zlib1g-dev gcc-multilib \
        g++-multilib libc6-dev-i386 lib32ncurses5-dev lib32z1-dev libncurses5 \
        libxml2-utils xsltproc rsync bc m4 file procps less cpio liblz4-tool \
        squashfs-tools e2fsprogs android-tools-fsutils locales openssl \
        libssl-dev kmod \
    && rm -rf /var/lib/apt/lists/* \
    && locale-gen en_US.UTF-8
# Android 8.1 still compiles Java with Jack, whose server and client talk
# TLS 1.0/1.1 to each other on localhost; this JDK's defaults refuse both
# ("SSL error when connecting to the Jack server").
RUN sed -i 's/^jdk.tls.disabledAlgorithms=SSLv3, TLSv1, TLSv1.1, /jdk.tls.disabledAlgorithms=SSLv3, /' \
        /etc/java-8-openjdk/security/java.security \
    && ! grep -q '^jdk.tls.disabledAlgorithms=.*TLSv1' /etc/java-8-openjdk/security/java.security
# the 8.1 prebuilt flex asserts in a UTF-8 locale on a newer glibc; C is safe
ENV LC_ALL=C LANG=C USER=slate HOME=/tmp/home
RUN mkdir -p /tmp/home && chmod 1777 /tmp/home
WORKDIR /aosp
