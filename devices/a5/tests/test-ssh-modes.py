#!/usr/bin/env python3
"""The layer's ssh paths come out root's alone, whatever the build machine's
umask (scripts/assemble.py, scripts/ssh-modes.py).

A layer made under umask 002 -- /root and /etc/dropbear 0775, as on the
iPad 2 on 2026-12-01 -- must be packed 0700 / 0600, and ssh-modes.py must
catch an archive that was not.
"""
import importlib.util
import os
import stat
import tempfile
import unittest
from pathlib import Path

SCRIPTS = Path(__file__).resolve().parent.parent / "scripts"


def load(name, file):
    spec = importlib.util.spec_from_file_location(name, SCRIPTS / file)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


assemble = load("assemble", "assemble.py")
ssh_modes = load("ssh_modes", "ssh-modes.py")


def make_layer(root):
    old = os.umask(0o002)
    try:
        for d in ("root/.ssh", "etc/dropbear", "lib/firmware"):
            (root / d).mkdir(parents=True)
        (root / "root/.ssh/authorized_keys").write_text("ssh-ed25519 AAAA test\n")
        (root / "etc/dropbear/dropbear_ed25519_host_key").write_bytes(b"key")
        (root / "lib/firmware/x.bin").write_bytes(b"fw")
        for p in (root / "root", root / "etc/dropbear"):
            p.chmod(0o775)
    finally:
        os.umask(old)


class SshModes(unittest.TestCase):
    def test_layer_is_tightened(self):
        with tempfile.TemporaryDirectory() as t:
            root = Path(t)
            make_layer(root)
            data = assemble.cpio(str(root))
            modes = dict(ssh_modes.entries(data))
            self.assertEqual(stat.S_IMODE(modes["root"]), 0o700)
            self.assertEqual(stat.S_IMODE(modes["root/.ssh"]), 0o700)
            self.assertEqual(stat.S_IMODE(modes["root/.ssh/authorized_keys"]), 0o600)
            self.assertEqual(stat.S_IMODE(modes["etc/dropbear"]), 0o700)
            self.assertEqual(stat.S_IMODE(modes["etc/dropbear/dropbear_ed25519_host_key"]), 0o600)
            self.assertFalse(stat.S_IMODE(modes["lib/firmware"]) & 0o022)
            self.assertEqual(ssh_modes.problems(data), [])

    def test_checker_catches_a_loose_archive(self):
        # the old packing: modes exactly as on disk
        orig = assemble.layer_mode
        assemble.layer_mode = lambda rel, mode, is_dir: mode & 0o7777
        try:
            with tempfile.TemporaryDirectory() as t:
                root = Path(t)
                make_layer(root)
                bad = ssh_modes.problems(assemble.cpio(str(root)))
        finally:
            assemble.layer_mode = orig
        self.assertTrue(any(p.startswith("root is 0775") for p in bad), bad)
        self.assertTrue(any(p.startswith("etc/dropbear is 0775") for p in bad), bad)


if __name__ == "__main__":
    unittest.main()
