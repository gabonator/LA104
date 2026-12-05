# DS203HD: remote access to the shell over the USB disk

Start applications, press keys and restart the device from a PC, using only
the USB disk of the oscilloscope. No driver and no special USB mode is needed.

Requirements:
- DS203HD firmware with the USB pipe (`system_ds203hd.hex`, built by
  `system/os_host/build_ds203hd.sh`)
- Python 3 on the PC
- The scripts are collected in `system/build/python` by the build
  (`system/scripts/release_python.sh`)

## How it works

The firmware polls the first bytes of the hidden file `PIPE.SYS` twice per
second, also while an application runs. The PC writes one command line into
this file:

```
PIPE <sequence number> <command> [arguments]
```

A command is executed once, when its sequence number changes. The device only
reads the file and never writes to the disk while the PC has it mounted.

## Setup (once)

Mount the USB disk of the device, then:

```
python3 ds203pipe.py setup        # creates the hidden PIPE.SYS
```

Restart the device so the firmware finds the file. `PIPE.SYS` is also
included in the release zip `ds203hdapps.zip`.

On Linux the disk is found automatically (a FAT volume with `shell.elf`).
Otherwise give the mount point or drive letter with `--disk`, e.g.
`--disk /mnt/dso` or `--disk E:\`. Writing to the disk may need `sudo`.

## Commands

```
python3 ds203pipe.py list                    # applications on the disk
python3 ds203pipe.py run minigen             # leave the running app, start minigen.elf
python3 ds203pipe.py run miniosc noremote    # start with arguments
python3 ds203pipe.py key f1                  # press a key: left right up down f1 f2 f3 f4
python3 ds203pipe.py reset                   # restart the device
```

- `run` closes the running application with Escape key presses. Applications
  that do not exit on Escape (e.g. miniosc) are left by a restart after 3 s;
  the firmware keeps the requested name in the backup registers and starts it
  after the restart.
- Only 8.3 file names are supported (e.g. `MINIOSC.ELF`). App name and
  arguments together may have up to 31 characters.
- miniosc and minigen start in [USB remote mode](../../apps_ds213/common/remote/readme.md)
  by default. Then the USB disk is gone and the pipe cannot be used until the
  app is left; use `ds203remote.py switch` or `exit` instead, or start them
  with `noremote`.

## Alternative: touch-to-run

`ds203run.py` works with every firmware, but only while the shell (file
manager) shows the folder with the application. It changes the time stamp of
the file, the shell starts the file then:

```
python3 ds203run.py run devinfo
```
