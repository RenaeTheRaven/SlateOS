# Security

## The state of a Slate OS tablet

Slate OS is a research system on a 2011 tablet. Do not use it for accounts
or data that matter, or for content you do not trust.

- Android 8.1 at the **December 2017** security patch level, with a 2017
  WebView.
- SELinux is **permissive**.
- A `userdebug` build. `adb` listens on the USB development link only; a
  firewall rule refuses it on Wi-Fi.
- No verified boot. No encryption of Android's data.
- The tablet's iOS must be jailbroken to start Slate OS, with an SSH server
  installed: change iOS's default root password.
- The development link's SSH key is the builder's own; nothing here ships a
  shared key or password.
- **The launcher (Alpha 0.2) lets anything running as iOS's ordinary user
  ask for a start.** Its helper runs as root and acts on a request file
  that the ordinary user can write. The request carries one word and one
  number, the helper takes nothing else from it, and it starts only the
  boot files root installed; but on a jailbroken iOS any app could write
  that file and restart the iPad into Slate OS (once for each start of
  iOS). `launcher-off` (RECOVERY.md section 2) switches it off.
- With an **untethered** jailbreak, iOS is jailbroken from every start.
  That is the jailbreak's own exposure, not Slate OS's, and it is larger
  than a jailbreak applied by hand. Slate OS neither contains nor
  installs an untether.
- The launcher's program is signed on the iPad with an ad hoc signature
  (`ldid -S`), which only a jailbroken iOS accepts.

The detail is in `ANDROID_DEVELOPMENT.md` section 1.7 and, for the Linux
edition, `ui/docs/SECURITY.md`.

## Reporting a problem

Use GitHub's **Report a vulnerability** on this repository's Security tab,
so the report stays private until it is fixed. If that is not available,
open an issue that says only that you have a security report, and wait for
a contact.

Known weaknesses of Android 8.1 itself are out of scope: they are the
reason for the warning above.

Do not include device identifiers, network names, keys, or any of Apple's
firmware in a report ([CONTRIBUTING.md](CONTRIBUTING.md)).
