#!/usr/bin/env python3
"""
Fetch applications for Slate OS's Android edition from F-Droid's repository,
choosing for each package the newest release this tablet can run -- ARMv7
(armeabi-v7a, or no native code at all) and Android 8.1 (minSdk <= 27) -- and
checking every APK against the SHA-256 in F-Droid's signed index.

    fdroid-fetch.py --dest DIR [--list] PACKAGE [PACKAGE ...]

The index (entry.jar, then the index-v2.json it names) is fetched into
DIR/_index and its signing certificate is checked against F-Droid's
published fingerprint before a single hash from it is believed.  Each APK lands in DIR/<package>/ with a
line in DIR/MANIFEST.tsv: package, versionName, versionCode, minSdk, native
ABIs, size, sha256, URL.
"""
import argparse, hashlib, json, os, subprocess, sys, time, urllib.request, zipfile

REPO = "https://f-droid.org/repo"
# the F-Droid repository's signing certificate, SHA-256 (f-droid.org/docs)
FDROID_FP = "43238D512C1E5EB2D6569F4A3AFBF5523418B82E0A3ED1552770ABB9A9C9CCAB"
MAX_SDK = 27
ABI = "armeabi-v7a"
UA = {"User-Agent": "slate-os-fetch/1"}


def get(url, path):
    tmp = path + ".part"
    req = urllib.request.Request(url, headers=UA)
    with urllib.request.urlopen(req, timeout=120) as r, open(tmp, "wb") as f:
        while True:
            b = r.read(1 << 20)
            if not b:
                break
            f.write(b)
    os.replace(tmp, path)


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def index(dest):
    """F-Droid's index, version 2: entry.jar (small, signed, SHA-256) names
    index-v2.json and its hash.  index-v1.jar is SHA-1-signed, which
    current JDKs treat as unsigned."""
    d = os.path.join(dest, "_index")
    os.makedirs(d, exist_ok=True)
    jar = os.path.join(d, "entry.jar")
    if not os.path.exists(jar) or time.time() - os.path.getmtime(jar) > 86400:
        print("fetching", REPO + "/entry.jar", file=sys.stderr)
        get(REPO + "/entry.jar", jar)
    # whose index is it?  jarsigner checks the signature over the contents,
    # openssl says which certificate made it
    v = subprocess.run(["jarsigner", "-verify", "-strict", jar], capture_output=True, text=True)
    if "jar verified" not in v.stdout or "treated as unsigned" in v.stdout:
        sys.exit("entry.jar: signature does not verify:\n" + v.stdout + v.stderr)
    with zipfile.ZipFile(jar) as z:
        names = z.namelist()
        sig = [n for n in names if n.startswith("META-INF/") and n.endswith((".RSA", ".DSA", ".EC"))]
        if len(sig) != 1 or [n for n in names if not n.startswith("META-INF/")] != ["entry.json"]:
            sys.exit("entry.jar: unexpected contents %r" % names)
        p7 = z.read(sig[0])
        entry = json.loads(z.read("entry.json"))
    certs = subprocess.run(["openssl", "pkcs7", "-inform", "DER", "-print_certs"],
                           input=p7, capture_output=True, check=True).stdout
    if certs.count(b"BEGIN CERTIFICATE") != 1:
        sys.exit("entry.jar: expected one signing certificate")
    fp = subprocess.run(["openssl", "x509", "-noout", "-fingerprint", "-sha256"],
                        input=certs, capture_output=True, check=True).stdout.decode()
    fp = fp.split("=", 1)[1].strip().replace(":", "").upper()
    if fp != FDROID_FP:
        sys.exit("entry.jar is signed by %s, not F-Droid's %s" % (fp, FDROID_FP))
    want = entry["index"]["sha256"]
    f = os.path.join(d, "index-v2.json")
    if not (os.path.exists(f) and sha256(f) == want):
        print("fetching", REPO + entry["index"]["name"], file=sys.stderr)
        get(REPO + entry["index"]["name"], f)
        if sha256(f) != want:
            os.remove(f)
            sys.exit("index-v2.json does not have the hash entry.jar promises")
    v2 = json.load(open(f))
    # the shape the rest of this file reads
    data = {"names": {}, "packages": {}}
    for pkg, e in v2["packages"].items():
        data["names"][pkg] = (e.get("metadata", {}).get("name") or {}).get("en-US", "")
        rel = []
        for ver in e.get("versions", {}).values():
            m, fl = ver["manifest"], ver["file"]
            sdk = m.get("usesSdk", {})
            rel.append({"versionName": m.get("versionName"), "versionCode": m["versionCode"],
                        "minSdkVersion": sdk.get("minSdkVersion", 1),
                        "targetSdkVersion": sdk.get("targetSdkVersion"),
                        "nativecode": m.get("nativecode"), "apkName": fl["name"].lstrip("/"),
                        "hash": fl["sha256"], "size": fl["size"]})
        data["packages"][pkg] = rel
    return data


def usable(p):
    if p.get("minSdkVersion", 1) > MAX_SDK:
        return False
    nc = p.get("nativecode")
    return not nc or ABI in nc


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dest", required=True)
    ap.add_argument("--list", action="store_true", help="say what would be fetched, fetch nothing")
    ap.add_argument("packages", nargs="+")
    a = ap.parse_args()
    data = index(a.dest)
    names = data["names"]
    man = os.path.join(a.dest, "MANIFEST.tsv")
    rc = 0
    for pkg in a.packages:
        rel = data["packages"].get(pkg)
        if not rel:
            print("%s: not in F-Droid's repository" % pkg); rc = 1; continue
        ok = sorted((p for p in rel if usable(p)), key=lambda p: p["versionCode"], reverse=True)
        newest = max(rel, key=lambda p: p["versionCode"])
        if not ok:
            print("%s: no release for %s / API %d (newest %s wants minSdk %s, ABIs %s)" % (
                pkg, ABI, MAX_SDK, newest.get("versionName"), newest.get("minSdkVersion"), newest.get("nativecode")))
            rc = 1; continue
        p = ok[0]
        note = "" if p["versionCode"] == newest["versionCode"] or \
            p.get("versionName") == newest.get("versionName") else \
            "  (newest is %s, minSdk %s)" % (newest.get("versionName"), newest.get("minSdkVersion"))
        print("%s [%s] %s (%d) minSdk %s target %s %s %.1f MB%s" % (
            pkg, names.get(pkg, ""), p.get("versionName"), p["versionCode"], p.get("minSdkVersion"),
            p.get("targetSdkVersion"), ",".join(p.get("nativecode") or ["no native code"]),
            p["size"] / 1e6, note))
        if a.list:
            continue
        d = os.path.join(a.dest, pkg)
        os.makedirs(d, exist_ok=True)
        f = os.path.join(d, p["apkName"])
        if not (os.path.exists(f) and sha256(f) == p["hash"]):
            get(REPO + "/" + p["apkName"], f)
        if sha256(f) != p["hash"]:
            os.remove(f)
            print("%s: hash mismatch -- removed" % pkg); rc = 1; continue
        line = "\t".join(str(x) for x in (pkg, p.get("versionName"), p["versionCode"], p.get("minSdkVersion"),
                                          ",".join(p.get("nativecode") or []), p["size"], p["hash"],
                                          REPO + "/" + p["apkName"]))
        old = [l for l in open(man).read().splitlines() if not l.startswith(pkg + "\t")] if os.path.exists(man) else []
        open(man, "w").write("\n".join(old + [line]) + "\n")
    sys.exit(rc)


if __name__ == "__main__":
    main()
