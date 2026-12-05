#!/usr/bin/env python3
"""
Control a DS203HD through a hidden command file on its USB disk.

The firmware (built with ENABLE_PIPE, see source/bios/pipe.h) polls the
first bytes of PIPE.SYS twice per second, also while an application runs,
and executes a command line when its sequence number changes:

    PIPE <seq> <command> [arguments]

Only the host writes to the file, the device only reads it.

Examples:
  ds203pipe.py setup            create hidden PIPE.SYS (once, then restart device)
  ds203pipe.py list             list applications
  ds203pipe.py run miniosc      exit current app and start miniosc.elf
                                miniosc and minigen start in USB remote mode
                                (USB serial port instead of the USB disk),
                                see ds203remote.py
  ds203pipe.py run miniosc noremote
                                start it without remote mode, keep the USB disk
  ds203pipe.py key f1           press a key (left right up down f1 f2 f3 f4)
  ds203pipe.py reset            restart the device
"""

import argparse
import os
import sys

PIPE_NAME = "PIPE.SYS"
PIPE_SIZE = 4096        # one sector on DS203HD, several on 512 byte sector disks
LINE_SIZE = 64          # firmware reads 63 characters
KEYS = ["left", "right", "up", "down", "f1", "f2", "f3", "f4"]


def find_disk():
    """Mounted FAT volume containing shell.elf (Linux; use --disk elsewhere)."""
    try:
        with open("/proc/mounts") as f:
            mounts = [l.split()[1].replace("\\040", " ") for l in f
                      if l.split()[2] in ("vfat", "msdos", "fat")]
    except OSError:
        mounts = []
    for mnt in mounts:
        try:
            if any(n.lower() == "shell.elf" for n in os.listdir(mnt)):
                return mnt
        except OSError:
            pass
    raise SystemExit("error: device disk not found, use --disk <mount point>")


def find_file(disk, name):
    for n in os.listdir(disk):
        if n.lower() == name.lower():
            return os.path.join(disk, n)
    return None


def set_hidden(path):
    """Best effort: FAT hidden attribute."""
    try:
        if os.name == "nt":
            import ctypes
            ctypes.windll.kernel32.SetFileAttributesW(path, 0x02)
            return True
        import fcntl
        import struct
        FAT_IOCTL_GET_ATTRIBUTES = 0x80047210
        FAT_IOCTL_SET_ATTRIBUTES = 0x40047211
        fd = os.open(path, os.O_RDONLY)
        try:
            buf = fcntl.ioctl(fd, FAT_IOCTL_GET_ATTRIBUTES, struct.pack("I", 0))
            attr = struct.unpack("I", buf)[0] | 0x02
            fcntl.ioctl(fd, FAT_IOCTL_SET_ATTRIBUTES, struct.pack("I", attr))
        finally:
            os.close(fd)
        return True
    except (OSError, ImportError, AttributeError):
        return False


def setup(disk):
    path = find_file(disk, PIPE_NAME)
    if path:
        print("%s exists" % path)
    else:
        path = os.path.join(disk, PIPE_NAME)
        with open(path, "wb") as f:
            f.write(b"PIPE 0 none\n".ljust(PIPE_SIZE, b"\0"))
            f.flush()
            os.fsync(f.fileno())
        print("created %s" % path)
        print("restart the device (or leave the current app) so the firmware finds it")
    if not set_hidden(path):
        print("note: could not set the hidden attribute")
    return path


def send(disk, line):
    path = find_file(disk, PIPE_NAME)
    if not path:
        raise SystemExit("error: %s missing, run 'setup' first" % PIPE_NAME)
    with open(path, "r+b") as f:
        head = f.read(LINE_SIZE).split(b"\0")[0].split()
        seq = int(head[1]) if len(head) > 1 and head[0] == b"PIPE" and head[1].isdigit() else 0
        seq = (seq + 1) % 1000000
        data = ("PIPE %d %s\n" % (seq, line)).encode("ascii")
        if len(data) > LINE_SIZE - 1:
            raise SystemExit("error: command too long")
        f.seek(0)
        f.write(data.ljust(LINE_SIZE, b"\0"))
        f.flush()
        os.fsync(f.fileno())     # write through to the device now
    print("sent #%d: %s" % (seq, line))


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--disk", help="mount point of the device USB disk")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("setup", help="create hidden PIPE.SYS")
    sub.add_parser("list", help="list applications")
    r = sub.add_parser("run", help="start an application")
    r.add_argument("app")
    r.add_argument("args", nargs="*", help="arguments for the app, e.g. noremote")
    k = sub.add_parser("key", help="press a key")
    k.add_argument("name", choices=KEYS)
    sub.add_parser("reset", help="restart the device")
    a = ap.parse_args()

    disk = a.disk or find_disk()
    if a.cmd == "setup":
        setup(disk)
    elif a.cmd == "list":
        for n in sorted(os.listdir(disk)):
            if n.lower().endswith(".elf"):
                print(n)
    elif a.cmd == "run":
        app = a.app if a.app.lower().endswith(".elf") else a.app + ".elf"
        path = find_file(disk, app)
        if not path:
            raise SystemExit("error: %s not found on %s" % (app, disk))
        name = os.path.basename(path).upper()
        base, _, ext = name.rpartition(".")
        # firmware FAT has no long file name support
        if not (1 <= len(base) <= 8 and len(ext) <= 3 and "." not in base and " " not in name):
            raise SystemExit("error: %s is not an 8.3 file name, rename it" % name)
        request = " ".join([name] + a.args)
        # the firmware keeps up to 31 characters (app name and arguments)
        if len(request) > 31:
            raise SystemExit("error: app name and arguments longer than 31 characters")
        send(disk, "run " + request)
    elif a.cmd == "key":
        send(disk, "key " + a.name)
    elif a.cmd == "reset":
        send(disk, "reset")


if __name__ == "__main__":
    main()
