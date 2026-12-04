# The iOS side of a standalone Slate OS

Files that `android/scripts/ios-standalone.sh` puts on the iPad's iOS.  Our
code only; the Apple-derived boot files are made on the owner's computer by
the port's `devices/a5/tools/k93-pcless.sh`.

| file | on the iPad | what |
|---|---|---|
| `slate-handover` | `/usr/local/cascadia/slate-handover` | hands over to Slate OS when the jailbreak loads the launch daemons, once iOS has settled; four guards keep iOS reachable (in the file) |
| `org.slateos.handover.plist` | `/Library/LaunchDaemons/` | runs it once at load |

`ios-standalone.sh handover-install` is **not run without the owner's
word**: it changes what a tap on Jailbreak does (given 2026-12-03, and
installed).  `handover-remove` takes both files off; `stay` / `go` switch
it without removing it; `hold` catches the next jailbreak for maintenance;
`handover-test` runs the four guards under launchd without handing over.

What the owner does: tap Jailbreak in Carbon, leave the iPad alone for a
few minutes (the screen dims; that is iOS), and when the tablet has gone
to sleep under the loader press Home once.  Nothing on the screen marks
that moment yet.

Three things learnt on the iPad on 2026-12-03, all in the file's comments:
iOS kills a daemon's own process above 5 MB, so kloader (5.5 MB) runs as a
child; a second loader in the same start of iOS can panic it; and a loader
started while iOS is still busy starting (load average about 10) leaves a
wake that hangs.
