# Slate OS: the administrator, and who may do what

Slate OS v0.4 has one administrator password. Ordinary apps run without
root. The operating system enforces these rules, not only the screens: an app
is not root, so it can't do what the system refuses it, whatever the UI
shows.

## The model

| Who | Runs as | Can | Cannot |
| --- | --- | --- | --- |
| **Installed apps** (Doom, AURA when it comes, anything from the Store) | user `slate` (uid 1000), `no_new_privs` | draw on the screen, read the touchscreen, play sound (groups `video`, `input`, `audio`); write **its own** folder, `$SLATE_DATA` = `/home/slate/data/<id>` | read `/etc/slate` or `/etc/shadow`; write the UI's control FIFO; add or change manifests, apps or system programs; change the Store's setting or policy; read the buttons; signal the UI; become root (`su` is not setuid, and `no_new_privs` blocks setuid anyway) |
| **The administrator** | root, after the password | Terminal (the console's root shell), developer settings, the install policy, and installing when the policy says so | (everything is allowed) |
| **Developer access** | root, by ssh key | everything, as before: dropbear, **keys only** (`-s`: passwords are refused) | ... |
| **The UI itself** (`cascadia-ui`) | root | runs what the administrator unlocked | runs an app as root (with no `slate` user, an app doesn't start at all) |

All of these were checked on the iPad, as `slate` (2026-12-02):
- **Refused:** reading the administrator file, reading `/etc/shadow`,
  writing the control FIFO, registering a manifest, changing an installed
  app, changing the Store setting, changing the policy, replacing
  `slate-pkg`, `su` to root, reading the buttons, signalling the UI, listing
  `/root`, and `slate-admin reset`.
- **Allowed:** the framebuffer, the touchscreen, and the app's own folder.
- **Doom:** runs that way, with picture and sound (Uid 1000, NoNewPrivs 1).

## The password

- **Where it's stored:** `/etc/slate/admin` (root, 0600) holds a salted
  hash, never the password itself:
  - `argon2id m=16384 t=3 salt=... hash=...`: Argon2id (Monocypher 4.0.2),
    16 MiB, 3 passes, a 16-byte random salt. It takes 0.77 s on the iPad
    2, which is deliberate.
  - `shadow=$6$...`: a SHA-512 crypt of the same password, salted by
    busybox `cryptpw`. It becomes root's entry in `/etc/shadow`, so the
    console's `login` asks for the same password.
- **Entry is masked:** dots, with only the last character shown for 0.6 s.
- **Wrong answers wait:**
  - from the third wrong answer in a row: 5 s, 15 s, 30 s, 1 min, 2 min,
    then 5 min each;
  - the count is kept in `/run/slate/admin.fails`, so restarting the UI
    doesn't reset it;
  - the console's `login` adds its own 3 s delay.
- **Relocking:** the unlock ends when you
  - press Home or go back to Start,
  - leave Settings,
  - leave 5 minutes untouched,
  - or press Lock now.
- **Without an administrator** (a fresh image), root's password is `*`, so
  no password works. Before v0.4, root's password was **empty**.
- **Creating one:** the first privileged action asks you to create an
  administrator password, at least 6 characters. You can also set it in
  Settings → Security & Administrator, or with `slate-admin set` over ssh.

## What needs the administrator

- **Terminal**, and Settings' Exit to the console.
  - After the password, the UI leaves a token in `/run/slate` (root's,
    0700) that is valid for 30 s, and the console opens a root shell
    straight away.
  - Leaving any other way (Home ×3, `cascadia-ui-stop`, a crash) lands at
    `login root`, which asks for the password.
  - The UI ends the console's login shell when it starts and again when it
    ends. Otherwise the root shell that boot left logged in would still be
    sitting behind the UI.
- **Developer settings:** ssh's status and the keys it accepts, and the
  console.
- **The install policy** (Settings → Security → Apps).
  - With "Only administrators install apps" on (`/etc/slate/policy`:
    `install=admin`), installing, updating and removing in Slate Store ask
    for the password.
  - At the OS level, only root can install anything:
    `/usr/local/slate`, `/etc/cascadia-ui/apps` and `/usr/local/bin` are
    root's.
- **Changing the password:** asks for the current one first.

## AURA

- AURA is an installed app like any other: it runs as `slate`, with
  `no_new_privs`.
- It has no route to root:
  - the control FIFO is root's (0600);
  - `su` doesn't work;
  - no root service takes commands from apps.
- A long press of Home only opens AURA. It unlocks nothing.

## Home and games

- p105-keys holds the buttons grabbed, and passes Home on to Slate OS.
- An app's `EVIOCGRAB` on the buttons gets EBUSY (checked on the iPad), so
  no game can capture Home.

## Recovery: a forgotten password

All three routes need the computer that the iPad is connected to.

1. **ssh with a developer key**, the authorised route, unchanged:

   ```
   ssh -i ~/.ssh/cascadia root@10.55.0.2
   slate-admin reset --yes        # no administrator any more
   slate-admin set                # or: a new one now
   ```

   With no administrator, the next privileged action on the iPad asks you
   to create one.
2. **The USB console** (the ACM serial shell that stage 2 keeps on
   `/dev/ttyGS0`, for when the network doesn't come up): open it with a
   serial terminal at 115200 baud. It is a root shell; run the same
   `slate-admin reset --yes`.
3. **A clean boot:**
   - Slate OS runs from RAM, so the password lasts only as long as the
     image carries it (below).
   - `ui/scripts/state.sh bake --clear`, then `./cascadia k93 build`, then
     boot that image (Carbon and kDFU, as usual): it starts with no
     administrator.
   - A boot from an image that was never baked has none either.

Nothing above touches iOS, the NAND or the bootloader.

## Keeping it across reboots

- **What persists:** `/etc/slate` (the administrator's hashes and the
  policy) and `/home/slate` (apps' saves) are part of `slate-state`.
- **How:**
  - `ui/scripts/state.sh pull` keeps them on the build machine (0700, not
    in git);
  - `state.sh bake` puts them into the next image.
- **At each start:** `slate-secure` puts root's shadow entry back from the
  file before anything asks for it.
- **Later:** when storage on the iPad itself exists (PLAN-v0.4.md), these
  same two folders are what it needs to keep.
- **Note:** the state archive holds the hashes, not the password. Keep it as
  you would `/etc/shadow`.

## The pieces

- **`ui/src/sys/admin.c`:** hashing, checking, the delays, root's shadow
  entry.
- **`ui/tools/slate-admin.c`:** the same, from a shell (status, set, check,
  reset, apply-shadow).
- **`ui/src/ui/admin_ui.c`:** the prompt, creating and changing the
  password, relocking.
- **`ui/src/sys/proc.c`:** `proc_run_as`, which drops to `slate` (setgroups,
  setgid, setuid, a check that root cannot be regained, `no_new_privs`).
- **`ui/target/slate-secure`:** run as root each time the UI starts:
  - creates the `slate` user and its groups;
  - opens the screen, touchscreen and sound devices to those groups (the
    buttons stay root's);
  - sets root's shadow entry;
  - makes the system directories root's.
- **`ui/target/slate-console-login`:** the console's login (stage 2's glass
  wrapper runs it).
- **`ui/target/cascadia-ui-session`:** runs `slate-secure`, and locks the
  console when the UI starts and ends.

## Limits, said plainly

- **Root on the USB cable.** The USB console is a root shell without a
  password, on purpose: it is the recovery route. Anyone with the iPad, a
  cable and a computer has root. The same goes for kDFU, since anyone who
  can boot an image owns the system.
- **Apps share one user.** They are kept from the system, not from each
  other: one app can read another's folder.
- **Apps see the touches.** While an app has the screen, it reads the
  touchscreen. That is how its controls work.
- **`/tmp` is shared.** It is world-writable, as usual.
- **The UI runs as root.** A bug in it is a bug in a root program. Its
  inputs are the touchscreen, the root-only control FIFO, the Store's
  *signed* index and app manifests, which only root can write.
- **No encryption.** Nothing is encrypted at rest. Persisted state lives on
  the build machine or in the image.
- **Kernel messages on the console.** They still print over the login
  prompt (`loglevel=8` on the kernel command line). That is cosmetic.
