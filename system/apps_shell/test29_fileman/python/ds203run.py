#!/usr/bin/env python3
"""
Start applications on DS203 / DS203HD / DS213 / LA104 through the USB disk.

How it works: the shell (fileman) watches the open folder. When an .ELF file
keeps its size but gets a newer modification time, the shell starts it.
This script only changes the timestamp of the file ("touch") and flushes it
to the device, so the device never has to write to the disk while the host
has it mounted.

Requirements on the device: the shell (shell.elf) must be running and show
the folder with the app (normally the root folder).

Examples:
  ds203run.py list
  ds203run.py run miniosc
  ds203run.py --disk /media/user/DS203 run devinfo.elf
"""

import argparse
import os
import sys
import time


def find_disk():
    """Find a mounted FAT volume that contains shell.elf (Linux, macOS)."""
    candidates = []
    try:
        with open("/proc/mounts") as f:
            for line in f:
                dev, mnt, fstype = line.split()[:3]
                if fstype in ("vfat", "msdos", "fat", "exfat"):
                    candidates.append(mnt.replace("\\040", " "))
    except OSError:
        for base in ("/Volumes", "/media", "/run/media"):
            if os.path.isdir(base):
                for root, dirs, _ in os.walk(base):
                    candidates += [os.path.join(root, d) for d in dirs]
                    if root.count(os.sep) > base.count(os.sep):
                        dirs[:] = []
    for mnt in candidates:
        try:
            if any(n.lower() == "shell.elf" for n in os.listdir(mnt)):
                return mnt
        except OSError:
            pass
    raise SystemExit("error: device disk not found, use --disk <mount point>")


def list_apps(disk):
    return sorted(n for n in os.listdir(disk) if n.lower().endswith(".elf"))


def resolve(disk, name):
    if not name.lower().endswith(".elf"):
        name += ".elf"
    for n in os.listdir(disk):
        if n.lower() == name.lower():
            return os.path.join(disk, n)
    raise SystemExit("error: %s not found on %s" % (name, disk))


def run(disk, name):
    path = resolve(disk, name)
    # FAT timestamps have 2 s resolution: make sure the new time is newer
    old = os.stat(path).st_mtime
    t = max(time.time(), old + 2)
    os.utime(path, (t, t))
    # write the directory entry to the device now, not on next writeback
    fd = os.open(path, os.O_RDONLY)
    try:
        os.fsync(fd)
    finally:
        os.close(fd)
    if hasattr(os, "sync"):
        os.sync()
    print("started %s (shell picks it up within ~2 s)" % os.path.basename(path))


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--disk", help="mount point of the device USB disk")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("list", help="list applications on the device")
    r = sub.add_parser("run", help="start an application")
    r.add_argument("app", help="file name, .elf suffix optional")
    a = ap.parse_args()

    disk = a.disk or find_disk()
    if a.cmd == "list":
        for n in list_apps(disk):
            print(n)
    else:
        run(disk, a.app)


if __name__ == "__main__":
    main()
