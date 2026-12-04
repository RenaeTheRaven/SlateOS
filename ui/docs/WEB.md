# Web apps on Slate OS (iPad 2)

Measured on the iPad 2 (A5, 2× Cortex-A9 at 1 GHz, 512 MB, 468 MB usable)
on 2026-12-02, with Slate OS v0.4 in development.

## Standalone: no cable, no build machine (2026-12-02)

YouTube used to fail to open once the iPad was off the cable: the runtime was
the build machine's tree, mounted over NFS on the USB link.  Now it is one
image in the iPad's RAM, and nothing a web app runs comes from anywhere else.

- **One image, in RAM.** `web-runtime.sh pack` makes
  `devices/a5/build/web-runtime.sqfs`: SquashFS, xz with the ARM filter,
  256 KB blocks, **71 MB**.  On the iPad it is
  `/var/lib/slate-web/runtime.sqfs`, mounted read only at `/opt/slate-web`.
- **Only the image Slate OS was built for.** `./cascadia k93 build` puts its
  SHA-256 in `/etc/slate/web/runtime.sha256`. `slate-web-runtime install`
  (root) refuses any other file, wherever it came from.
- **No NFS, no fallback.**
  - `slate-web-session` runs from `/opt/slate-web` only.
  - The NFS mount and `web-runtime.sh serve` are gone.
  - Without the image, a web app does not open, and Slate OS says why
    (exit 3).
- **Getting it there:**
  - `web-runtime.sh push` over the cable, after a boot (which needs the
    cable anyway).
  - Or `slate-web-runtime fetch URL` over the iPad's own Wi-Fi, from
    anywhere. The hash decides, not the server.
    **Untested:** there is no host for it yet.
  - Then the cable can go.
- **Lost at power-off,** like everything in RAM, until Slate OS has storage
  of its own (PLAN-v0.4.md, item 1).
- **Why not in the boot image:**
  - The bundle is 50 MB today. 71 MB more would make it about 120 MB.
  - The K93 notes record a Recovery upload cutoff that made a 67 MB root
    unsafe to embed (devices/a5/docs/k93-bringup.md).
  - Pushing after boot is the path those notes verified.
- **Networking is the iPad's own:**
  - **Routes:** Wi-Fi's default route (udhcpc, metric ~300) wins over the
    cable's (metric 1000). With the cable out, the cable's route goes.
  - **Resolvers:** the network's DNS servers, then its router, then 1.1.1.1
    and 8.8.8.8 (`cascadia.script`).
  - **TLS:** HTTPS is WebKit's (libsoup, GnuTLS, the image's CA
    certificates), checked as always.

### How 458 MB became 71

| Step | Size |
| --- | --- |
| Alpine's packages as installed | 458 MB |
| Only what runs: the ELF closure of slate-web, WebKit's processes, Xorg (fbdev, evdev), svkbd, and the GStreamer plugins a web player builds (`slim.py`) | 213 MB |
| FFmpeg 8.1.3 with only the H.264, AAC, MP3, Opus, Vorbis, FLAC and PCM decoders (`ffmpeg-min.sh`: Alpine's release and ABI, so gst-libav takes it as it is) | 173 MB |
| Six DejaVu faces of 22 kept (sans, serif, mono; upright and bold), libaom stubbed | 163 MB |
| SquashFS, xz | **71 MB** |

- **Mesa's llvmpipe was 170 MB** (LLVM 142 MB, libgallium 28 MB), linked
  through Mesa's own libEGL and libGL.
  - The browser runs with GL off, so `stubgl.py` makes stand-ins that export
    every symbol the real ones do. musl binds them all at load.
  - The EGL stand-in is a display with **no configurations**.
    - WebKit 2.48 aborts without an EGL display ("Could not create default
      EGL display"), even with acceleration off.
    - With no configuration, every context it asks for fails, and it draws
      on the CPU, as set.
  - Xorg's GLX module is disabled in the session's config.
- **FFmpeg as Alpine builds it** links about 30 codec and protocol libraries
  (x264, x265, AV1, VP9, DVD, Blu-ray, ssh, zmq…), about 60 MB together.
  - None of those codecs plays in real time here.
  - The minimal build is 2.4 MB, has no outside dependencies, and keeps
    NEON.
  - All 87 symbols gst-libav imports are in it, with their version tags.
  - The tarball is pinned by SHA-256 and checked against FFmpeg's release
    key.
- **libaom** is AV1's encoder, linked by libavif, which decodes AV1 with
  dav1d and never encodes in a browser.

Checked under ARMv7 emulation (QEMU, Xvfb) before the iPad:
- example.com over HTTPS, drawn;
- the Sintel trailer (854x480 H.264) played to the end;
- YouTube's site loaded, and a video played at 854x480.

### Memory

| Process | RSS, measured on YouTube Kids' first page (NFS runtime, before this change) |
| --- | --- |
| WebKitWebProcess | 214 MB |
| WebKitNetworkProcess | 77 MB |
| slate-web | 92 MB |
| Xorg | 46 MB |

- Shared libraries count in each of those, so the real total is lower.
- About 200 MB stayed available. The 71 MB image now comes out of that, and
  the rest of its pages are cache the kernel can drop.
- **Measured on the iPad, YouTube's watch page:**

  | Layout | Web process RSS | Memory left | Result |
  | --- | --- | --- | --- |
  | Desktop (WebKit's default user agent) | grew past 276 MB | none | the kernel's OOM killer killed it |
  | Phone (`agent=mobile`) | 210–250 MB, steady | 80–140 MB | runs |

- **slate-web sets WebKit's memory pressure limits:**
  - 300 MB in all;
  - relief at 80% (240 MB) and strict at 90%, polled every 5 s;
  - for the web and network processes both.
  - Relief drops caches and runs a full garbage collection on the thread
    that also draws video. At a third of 360 MB (the first setting), it ran
    on every poll and played YouTube frame by frame.
- **JavaScriptCore is told the device has 192 MB** (`JSC_forceRAMSize`), so it
  collects sooner. The back/forward page cache is off.
- **Other settings:** the document-viewer cache model, no WebGL, no
  compositing, no smooth scrolling.
- **To re-measure on the iPad with the cable out:**
  `web-standalone-test.sh` samples them.

## Engines for ARMv7, compared

| Engine | YouTube? | On the iPad 2 | Verdict |
| --- | --- | --- | --- |
| **WebKitGTK 4.1** (2.48.7, Alpine) | yes: MSE, H.264 through GStreamer | runs, 480p in real time | **used** |
| WPE WebKit + cog | yes | the same WebCore. It saves Xorg and GTK (~50 MB RSS), but needs EGL with a real renderer (Mesa, and LLVM unless softpipe is built) and a DRM display the iPad 2 does not have | later, perhaps |
| WebKitGTK 6.0 (GTK 4) | yes | GTK 4 wants GL more than GTK 3 does | no gain |
| Firefox ESR | yes | not built for armv7 by Alpine. Debian's armhf build is glibc, and heavier than WebKit for a page | out |
| Chromium / QtWebEngine | yes | armhf builds exist, but it is the heaviest; a YouTube tab alone wants about what this iPad has | out |
| Servo | no usable MSE | experimental on ARM | out |
| Ladybird | not yet | 64-bit hosts only | out |
| NetSurf, Dillo, Links | no JavaScript | tiny | cannot run YouTube at all |

There is no lighter engine that plays YouTube. The weight is the page, not
the engine's packaging, so the work went into the runtime around WebKit.

## Video decoding: the limits

- **No hardware decoder on Linux.**
  - The A5 has one, but there is no driver for it.
  - `/dev/video0` and `/dev/video1` are the cameras (apple-h4isp).
- **So it is software:**
  - FFmpeg's H.264 decoder with its NEON code, on the Cortex-A9's two cores
    at 1 GHz.
  - **480p H.264 plays in real time:** 22–24 fps, 1 frame dropped in 43 s,
    83% CPU (below).
  - 720p does not play in real time.
  - VP9 and AV1 cost more than H.264 in software, so they are worse.
- **What sites are told:** slate-web's `media_js` runs in every frame before
  the page's own scripts.
  - `MediaSource.isTypeSupported`, `canPlayType` and
    `navigator.mediaCapabilities` say:
    - **yes** to H.264 up to 854x480 at 30 fps;
    - **no** to VP8, VP9, AV1 and HEVC, and to anything bigger.
  - This is how a player is meant to choose its stream. YouTube's player
    reads these and picks H.264 at 480p, and no request is altered.
  - **Checked:** `avc480=1 avc720=0 vp9=0 av1=0 aac=1`, and YouTube chose its
    854x480 stream.

## Video, audio, touch

- **Video playback, through WebKit → GStreamer → libav, in software:**

  | Video | Frame rate on the iPad | Dropped | CPU (both cores) |
  | --- | --- | --- | --- |
  | 640x360 H.264 High, 30 fps (test-videos.co.uk) | about 25 fps sustained; 183 of ~300 frames over the 10 s clip, start-up included | 0 reported | — |
  | 854x480 H.264, 24 fps (Sintel trailer, media.w3.org) | 22–24 fps: real time | 1 in 43 s | 83% (WebProcess 61%, shell 12%, Xorg 8%) |

  Both were played on the physical iPad and screenshotted.
- **Audio:** ALSA through GStreamer; the web process holds the PCM device.
  PulseAudio is tried first and isn't there, which is harmless.
- **Touch:**
  - Xorg's evdev driver on the touchscreen: an absolute pointer.
  - libinput needs udev, which the runtime does not run.
  - Not yet tried with a finger.
- **Typing:**
  - svkbd, the on-screen keyboard, appears while a text field has the
    focus, shadow DOM included, and goes when it loses it.
  - Checked on YouTube Kids' parents-only field.

## YouTube Kids

- **The app:** a Slate Store **web app** (`ui/apps/web/build.sh`), with no
  program of its own:
  - a manifest with `type=web`;
  - an `app.conf`: `url=https://www.youtubekids.com/` and `allow=` its
    hosts.
- **How it opens:**
  - Slate OS's own root-owned `slate-web-session` opens it. It starts Xorg
    and runs `slate-web` as the user `slate`, with `no_new_privs`.
  - Nothing from the package ever runs, and never as root.
  - It is full screen; Home ends it, Xorg and the browser included.
- **What a child can reach** (`slate-web`):
  - the page and every frame: `https://` on an allowed host (or a
    subdomain), or nothing;
  - links that would open a window: opened in place only if allowed;
  - downloads, the context menu, camera, microphone, location and
    notifications: all refused;
  - **checked:** YouTube Kids' "Learn more" (`kids.youtube.com`) was
    refused, and the page stayed.
- **The default allowlist:** youtubekids.com, accounts.google.com,
  accounts.youtube.com, consent.youtube.com, consent.google.com.
  - **Not** youtube.com or google.com: those would open all of YouTube and
    the web.
- **Google's parental controls and sign-in** are the site's own, untouched.
  - Cookies and storage are kept in the app's data folder
    (`/home/slate/data/youtube-kids`), so a sign-in lasts as long as the
    app's data (`slate-state`).
- **Certificates** are checked as WebKit always checks them. Nothing turns
  that off. **Checked:** self-signed.badssl.com showed "cannot open this
  page safely", not the page.
- **Changing what it may open:**
  - only the administrator, in Settings → Security → Web restrictions;
  - that writes `/etc/slate/web/<id>.conf`, root's, which the app cannot
    change;
  - "The app's own" goes back to the package's list.
- **Checked on the iPad:**
  - installed from the signed repository;
  - opened from Slate OS;
  - the first page drawn full screen;
  - the parents-only gate reached;
  - Home back to Start, with every process gone.
- **Not done:**
  - **Getting past the parents-only gate, Google sign-in and setting up a
    child's profile.** Those are the parent's decisions and account.
  - **So not YouTube Kids' own video.** It streams through MSE, possibly as
    VP9. The 360p and 480p figures above are progressive H.264 through
    the same engine.

## YouTube

- **The app:** a Store web app like YouTube Kids (`ui/apps/web/youtube`):
  - `url=https://m.youtube.com/`;
  - `allow=youtube.com` and Google's sign-in and consent hosts. Not
    google.com.
- **Video and images** (googlevideo.com, ytimg.com) are the page's own
  requests, not places it navigates, so they need no allowlist entry.
- **The administrator** changes what it may open, as for YouTube Kids.
- **The phone layout** (`agent=mobile`: a user agent naming Android and
  WebKit). The desktop layout outgrows the iPad's RAM.
- **Checked on the iPad, over its Wi-Fi, with the runtime in its RAM**
  (cable still in, 2026-12-02):
  - the watch page loads, in about 35 s;
  - the 640x360 H.264 stream is chosen;
  - it plays with sound, but at **2–3 fps**, about 60% of frames dropped,
    fullscreen or not.
- **Why: the web process's main thread.**
  - Over one playback, the H.264 decoder's threads used about 7 s of CPU and
    the main thread about 61 s.
  - That thread runs YouTube's scripts and draws every video frame on the
    CPU, since there is no GL. One 1 GHz Cortex-A9 core cannot do both.
  - The 35 s load is the same thread compiling YouTube's scripts.
  - **The same runtime plays the Sintel trailer, 854x480, at 22.5 fps** with
    2 frames dropped. Decoding, the runtime and the network are not the
    limit: the page and CPU drawing are.
- **So YouTube is not watchable** until drawing moves to the GPU (the SGX543:
  PLAN-v0.4.md, GPU acceleration). YouTube Kids is the same kind of page.
- **Not tried, and why:**
  - YouTube's TV interface: it needs a TV's user agent, which is not a
    supported client.
  - Stream extraction for a native player (yt-dlp and the like): it is
    against YouTube's terms.

## Installable web apps

- **Any Store package** with `type=web` and an `app.conf` (`name=`,
  `url=` https only, `allow=`) is a web app.
- **`slate-pkg`** accepts it without a program, and the UI launches it only
  through `slate-web-session`.
- **Without the runtime**, `slate-web-session` exits 3 and Slate OS says
  that web apps need the web runtime (`slate-web-runtime status`).

## Trying it

On the build machine:

```
ui/apps/web/web-runtime.sh build     # once: the Alpine tree, slate-web, then pack (~25 min under emulation)
ui/apps/web/web-runtime.sh pack      # the image again (after a slate-web change, say)
./cascadia k93 build                 # Slate OS, with that image's hash in it
```

After the iPad has booted that Slate OS, with the cable in:

```
ui/apps/web/web-runtime.sh push      # into the iPad's RAM, checked and mounted there
```

Then pull the cable, and open YouTube or YouTube Kids from Start.

`ui/scripts/web-standalone-test.sh start` does the same test without anyone
at the iPad:
- it waits for the cable to go;
- it checks routes, DNS and that nothing is mounted over the network;
- it plays a YouTube video and opens YouTube Kids, as a tap would;
- it samples memory, takes screenshots, and goes Home;
- `fetch` brings back the log and screenshots once the cable is back.

## Next

- **GPU drawing (WebKit's accelerated compositing on the SGX543)**, so video
  and scrolling leave the CPU. This is what YouTube needs.
- **Storage on the iPad**, so the runtime survives a power-off. Until then
  it is pushed after each boot.
- **A host for `slate-web-runtime fetch`** (the Store's, once there is one),
  so even that step needs no cable.
- **WPE WebKit with its own fbdev or DRM-less backend**, in place of
  X + GTK. It is lighter, but has to be built.
- **YouTube Kids' video**, once a parent has set it up: which codec
  YouTube sends WebKitGTK, and the frame rate it gets.
