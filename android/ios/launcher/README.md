# A Slate OS icon on the iOS home screen: prototype

State 2026-12-06: **installed on the iPad with the owner's approval**
(`ios-standalone.sh launcher-install`; `launcher-remove` takes all of it
off again). The guards were exercised on the computer against a stand-in
file tree and a stand-in loader (10 cases, all as intended), and two of
them on the iPad under launchd (`launcher-test`): a request while
switched off, and a request withdrawn inside the 15 s. Both were refused,
so launchd's `WatchPaths` works here. The tap on the icon itself is the
owner's test: **done at 10:03 the same day, and Slate OS started** (ANDROID_DEVELOPMENT.md).

## What it is

| file | on the iPad | what |
|---|---|---|
| `SlateOS.app/` | `/Applications/SlateOS.app` | the icon. Its program is a 12-line shell script that runs as the ordinary user and writes one small request file |
| `slate-launch` | `/usr/local/cascadia/slate-launch` | the root half: checks the request and the guards, then starts the same loader the hand-over daemon starts |
| `org.slateos.launch.plist` | `/Library/LaunchDaemons/` | tells launchd to run `slate-launch` when the request file appears |

`slate-handover`, its plist and the `stay-in-ios` flag are not changed.

## Why it is needed now

With the untether, iOS loads the launch daemons at every start. So
`slate-handover` now runs at **every** power-on, and `stay-in-ios`
decides: without the flag, every power-on goes to Slate OS; with it,
nothing ever does. The icon is the missing middle: keep the flag set,
iOS is the default, and a tap starts Slate OS once.

## What the owner would see

1. Tap **Slate OS**.
2. A full-screen picture: "Slate OS is starting. In about a minute the
   screen goes dark. Then press Home once. To stay in iOS, press Home
   now."
3. Home within 15 s: nothing happens. Otherwise the picture closes by
   itself, the screen goes dark within a minute or two, Home once, and
   Slate OS starts.

## Guards

From the daemon, sharing its records: one loader for each start of iOS,
not while iOS is busy. Added: a request older than 60 s is ignored,
`launcher-off` in the Slate media folder switches the icon off, and the
15 s withdrawal.

Not taken from the daemon: its ten minutes between hand-overs. The first
version had it, and on 2026-12-06 it refused the owner's taps nine times
after a restart. A tap is a request and cannot repeat by itself.

The wait for a calm iOS is up to 480 s, as in the daemon. The first
version waited 120 s and refused a tap made a minute after a restart;
iOS needs four to five minutes to settle here.

A refusal shows nothing on the screen (the icon's program is a script
and cannot draw): the reason is only in `/var/log/slate-handover.log`.

## Not known until it is tried on the iPad

1. ~~Whether iOS 9.3.5 starts an app whose program is a script.~~ It
   does: the first tap handed over.
2. Whether iOS keeps the launch picture up for the script's 15 s, and
   whether Home ends the script (the withdrawal depends on it).
3. ~~Whether this launchd honours `WatchPaths` for a daemon.~~ It does (tested).
4. The Home press after the screen goes dark stays. The icon cannot
   remove it.

## Read on the iPad, without changing anything (2026-12-06)

- `/Applications` is a real folder on the System partition (9 MiB
  free; the bundle is under 100 KB).
- `uicache`, `launchctl` and `ldid` are present.
- The hand-over daemon ran at this morning's three starts of iOS and
  stayed each time ("stay-in-ios: staying"): the untether does load the
  launch daemons at every start.

## Limits

- No real window: the "screen" is a launch picture, the only control is
  Home. A proper app (status, last start, a real button) needs an iOS
  compiler for 32-bit ARM, which this Linux computer does not have;
  upstream builds its iOS tools on a Mac.
- Anything that runs as the ordinary user outside the App Store sandbox
  could write the request file. It can only cause a hand-over, which a
  restart undoes; the request is not in the folder computers can reach
  over the cable.

## Art

`make-art.py OUTDIR` draws the icon and the launch picture (needs
Pillow). They are generated, not kept in the repository.
