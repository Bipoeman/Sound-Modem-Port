#!/usr/bin/env python3
"""Finish a macdeployqt'd SoundModem.app: copy in the libraries it missed
and point every reference at the bundled copy.

macdeployqt doesn't follow Homebrew's @rpath references. For example, the
Cocoa platform plugin needs libfreetype -> libbrotlidec ->
@rpath/libbrotlicommon, which was left out, so Qt couldn't load "cocoa" and
the app aborted at start (v0.2.0).

usage: fix-bundle.py SoundModem.app LIBDIR...   (e.g. "$(brew --prefix)/lib")
Exits non-zero if any reference stays unresolved. Run before codesigning.
"""
import os
import shutil
import subprocess
import sys

app = os.path.abspath(sys.argv[1])
libdirs = sys.argv[2:]
fw = os.path.join(app, "Contents", "Frameworks")
exe_dir = os.path.join(app, "Contents", "MacOS")
BUNDLED = "@executable_path/../Frameworks/"


def run(*cmd):
    return subprocess.run(cmd, check=True, capture_output=True, text=True).stdout


def is_macho(path):
    with open(path, "rb") as f:
        return f.read(4) in (b"\xcf\xfa\xed\xfe", b"\xca\xfe\xba\xbe")


def macho_files():
    for root, _, files in os.walk(app):
        for name in files:
            p = os.path.join(root, name)
            if not os.path.islink(p) and is_macho(p):
                yield p


def own_id(path):
    lines = run("otool", "-D", path).splitlines()
    return lines[1].strip() if len(lines) > 1 else None


def deps(path):
    me = own_id(path)
    out = []
    for line in run("otool", "-L", path).splitlines()[1:]:
        d = line.strip().split(" (compatibility")[0]
        if d and d != me:
            out.append(d)
    return out


def system(d):
    return d.startswith("/usr/lib/") or d.startswith("/System/")


def find_lib(name, original):
    if os.path.isabs(original) and os.path.exists(original):
        return original
    for d in libdirs:
        p = os.path.join(d, name)
        if os.path.exists(p):
            return os.path.realpath(p)
    return None


def bundle_ref(d):
    """Bundle path for a reference, copying the library in if needed."""
    if d.startswith(BUNDLED):
        rel = d[len(BUNDLED):]
    elif ".framework/" in d:
        # e.g. @rpath/QtCore.framework/Versions/5/QtCore -> QtCore.framework/...
        parts = d.split("/")
        i = next(n for n, p in enumerate(parts) if p.endswith(".framework"))
        rel = "/".join(parts[i:])
    else:
        rel = os.path.basename(d)

    target = os.path.join(fw, rel)
    if os.path.exists(target):
        return BUNDLED + rel, False

    if ".framework/" in rel:
        return None, False		# Qt frameworks are macdeployqt's job

    src = find_lib(os.path.basename(rel), d)
    if not src:
        return None, False

    shutil.copy2(src, target)
    os.chmod(target, 0o755)
    run("install_name_tool", "-id", BUNDLED + rel, target)
    print(f"copied {src} -> Frameworks/{rel}")
    return BUNDLED + rel, True


changed = True
while changed:
    changed = False
    for f in list(macho_files()):
        for d in deps(f):
            if system(d) or d.startswith(BUNDLED) and os.path.exists(os.path.join(fw, d[len(BUNDLED):])):
                continue
            new, copied = bundle_ref(d)
            changed |= copied
            if new and new != d:
                run("install_name_tool", "-change", d, new, f)
                changed = True

# Verify: every non-system reference must now be a bundled file.
bad = []
for f in macho_files():
    for d in deps(f):
        if system(d):
            continue
        if not (d.startswith(BUNDLED) and os.path.exists(os.path.join(fw, d[len(BUNDLED):]))):
            bad.append(f"{os.path.relpath(f, app)} -> {d}")

for b in bad:
    print(f"::error::unresolved library reference: {b}")
sys.exit(1 if bad else 0)
