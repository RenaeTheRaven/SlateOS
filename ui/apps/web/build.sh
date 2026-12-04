#!/usr/bin/env bash
# The Slate Store's web apps (docs/WEB.md): YouTube Kids and YouTube, each a
# manifest and an app.conf, nothing that runs.  Slate OS's slate-web-session
# opens them in slate-web with the hosts their app.conf (or the
# administrator) allows.
#
#   ui/apps/web/build.sh OUT_DIR      -> OUT_DIR/youtube-kids/, OUT_DIR/youtube/ for scripts/repo-build.sh
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT=${1:?usage: build.sh OUT_DIR}

# app ID NAME VERSION SUMMARY DESCRIPTION
app() {
    local P="$OUT/$1"
    rm -rf "$P"; mkdir -p "$P"
    cp "$HERE/$1/app.conf" "$P/app.conf"
    printf '%s\n' "name=$2" "icon=circle-play" "color=#d8342c" "type=web" "sizes=small,medium,wide" \
        "version=$3" "fullscreen=yes" > "$P/app.manifest"
    printf '%s\n' "category=Entertainment" "summary=$4" "description=$5" "arch=armv7" "boards=k93,p105" \
        "min_ram_mb=300" > "$P/store.meta"
    echo "ok: $P"
}
NOTE="Plays H.264 up to 480p, decoded on the iPad's CPU, over the iPad's own Wi-Fi. Needs Slate OS's web runtime."
app youtube-kids "YouTube Kids" 0.2.0 "YouTube Kids, full screen, and nowhere else" \
    "www.youtubekids.com in Slate OS's web app shell: full screen, no address bar, no other sites. Sign in and set it up with Google's own parental controls. An administrator decides what else it may open (Settings > Security). $NOTE"
app youtube "YouTube" 0.1.0 "YouTube, full screen" \
    "YouTube's own site in Slate OS's web app shell: full screen, no address bar, no other sites. An administrator decides what it may open (Settings > Security). $NOTE"
