#!/bin/sh
# ffmpeg-min.sh SRC_TARBALL DESTDIR -- FFmpeg for the web runtime (docs/WEB.md).
# Runs in an ARMv7 Alpine container (web-runtime.sh build).
#
# The same release as Alpine's (8.1.3: the same sonames and ABI, so
# gst-libav takes it as it is), with only the decoders a web player needs
# on the iPad 2: H.264 for video, AAC, MP3, Opus, Vorbis, FLAC and PCM for
# audio.  Alpine's links some thirty codec and protocol libraries (x264,
# x265, AV1, VP9, DVD, Blu-ray, ssh, zmq...): 60 MB the iPad would keep in
# RAM to decode nothing it can play in real time.  NEON is built in and used
# when the CPU has it (the A5's Cortex-A9 does).
set -eu
SRC=${1:?tarball}
DEST=${2:?destdir}
apk -q add build-base nasm pkgconf xz >/dev/null
rm -rf /tmp/ff && mkdir -p /tmp/ff && tar -xJf "$SRC" -C /tmp/ff --strip-components=1
cd /tmp/ff
./configure --prefix=/usr --enable-shared --disable-static --disable-programs --disable-doc \
    --disable-everything --disable-autodetect --disable-network --disable-avdevice --disable-swscale \
    --enable-pic --enable-neon --cpu=cortex-a9 \
    --enable-decoder=h264,aac,aac_latm,mp3,mp3float,mp2,mp2float,opus,vorbis,flac,pcm_s16le,pcm_s16be,pcm_s24le,pcm_s32le,pcm_f32le,pcm_u8,pcm_alaw,pcm_mulaw \
    --enable-parser=h264,aac,aac_latm,mpegaudio,opus,vorbis,flac \
    --enable-filter=buffer,buffersink,abuffer,abuffersink,yadif,format,aformat >/tmp/ff/configure.log
make -j"$(nproc)" >/tmp/ff/make.log 2>&1 || { tail -30 /tmp/ff/make.log; exit 1; }
make install DESTDIR="$DEST" >/dev/null
rm -rf "$DEST/usr/include" "$DEST/usr/lib/pkgconfig" "$DEST/usr/share"
find "$DEST/usr/lib" -name '*.so.*' -type f -exec strip --strip-unneeded {} +
ls -l "$DEST/usr/lib"
