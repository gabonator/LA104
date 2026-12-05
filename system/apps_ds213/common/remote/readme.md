# DS203: USB remote control of miniosc and minigen

miniosc (oscilloscope) and minigen (signal generator) can be controlled from a
PC over USB with SCPI style text commands, e.g. from Python, pyserial or
pyvisa.

## Remote mode

miniosc and minigen start in remote mode by default. The USB disk then
disappears and the device appears as a USB serial port:

| App | USB id | USB product string |
|---|---|---|
| miniosc | `1209:db42` | `DS203 miniosc` |
| minigen | `1209:db42` | `DS203 minigen` |
| webosc | `1209:db42` | `DS203 Oscilloscope` |

- A red **USB** mark in the lower right corner shows that remote mode is on.
- Start without remote mode, keeping the USB disk:
  `ds203pipe.py run miniosc noremote` (see [USB disk pipe](../../../os_host/python/readme.md)).
- Leaving remote mode (`SYST:EXIT`, or leaving the app with the keys) restarts
  the device, so the USB disk comes back.
- Remote control in miniosc is part of the DS203HD build (2048 samples). The
  plain DS203 build of miniosc (4096 samples) has no remote mode, its RAM is
  needed for the samples.

The scripts and helper files are collected in `system/build/python`:
- `ds203remote.py`: client and command line tool (needs `pip install pyserial`)
- `99-ds203.rules`: udev rules for Linux, fixed names `/dev/ds203-miniosc`,
  `/dev/ds203-minigen` and access without sudo
- `ds203-wsl-attach.ps1`: attaches the device to WSL2 automatically
  (needs usbipd-win)

## Quick start

```
python3 ds203pipe.py run miniosc          # over the USB disk
python3 ds203remote.py list               # serial port and app
python3 ds203remote.py idn
python3 ds203remote.py cmd "TIM:SCAL 1e-3" "CHAN1:SCAL 0.5" "TIM:SCAL?"
python3 ds203remote.py capture --csv wave.csv
python3 ds203remote.py switch minigen     # restart into minigen, remote mode
python3 ds203remote.py gen --func SIN --freq 1000 --ampl 50
python3 ds203remote.py exit               # restart, USB disk is back
```

From Python:

```python
from ds203remote import Scope
dso = Scope()
dso.write("TIM:SCAL 0.5e-3")
r = dso.capture()
volts = Scope.volts(r["ch1"], r["vdiv"][0], r["pos"][0], r["counts_per_div"])
```

With pyvisa:

```python
import pyvisa
rm = pyvisa.ResourceManager("@py")
dso = rm.open_resource("ASRL/dev/ds203-miniosc::INSTR",
                       read_termination="\n", write_termination="\n")
print(dso.query("*IDN?"))
```

## Protocol

- One command per line, terminated by `\n`. Answers end with `\n`.
- Short and long forms as in SCPI: `CHAN1:SCAL`, `CHANNEL1:SCALE`.
- Queries end with `?`. Commands without answer can be checked with `SYST:ERR?`.
- Binary data is sent as IEEE 488.2 block: `#<n><length><data>\n`.

### Commands of all apps

| Command | Description |
|---|---|
| `*IDN?` | identification, e.g. `Gabriel,DS203 miniosc,0,1.0` |
| `*OPC?` | answers `1` |
| `*RST`, `*CLS` | clear the error queue |
| `SYST:ERR?` | first error since the last query, e.g. `-113,"Undefined header"`; `0,"No error"` |
| `SYST:KEY LEFT\|RIGHT\|UP\|DOWN\|F1..F4` | press a key |
| `SYST:EXIT` | leave the app, the device restarts with the USB disk |
| `SYST:RUN "<FILE.ELF> [args]"` | restart into another app (remote mode unless `noremote`) |

### miniosc

| Command | Description |
|---|---|
| `RUN`, `STOP` | start / stop the acquisition |
| `TRIG:SWE AUTO\|NORM\|SING\|SCAN\|NONE` (`?`) | trigger mode, same as the trigger menu |
| `TRIG:SOUR CHAN1..CHAN4` (`?`) | trigger source, the query may answer `MATH` |
| `TRIG:SLOP POS\|NEG` (`?`) | trigger edge |
| `TRIG:LEV <0..255>` (`?`) | trigger level, raw |
| `TIM:SCAL <s/div>` (`?`) | time base, nearest available step |
| `CHAN<n>:SCAL <V/div>` (`?`) | n = 1, 2; including the probe factor |
| `CHAN<n>:COUP AC\|DC\|GND` (`?`) | coupling |
| `CHAN<n>:PROB 1\|10\|100\|1000` (`?`) | probe factor |
| `CHAN<n>:POS <0..255>` (`?`) | screen position of 0 V |
| `CHAN<n>:DISP ON\|OFF` (`?`) | channel on / off |
| `ACQ:COUN?` | number of complete captures so far |
| `WAV:SOUR ALL\|CHAN1\|CHAN2` (`?`) | data of `WAV:DATA?`; ALL: 3 bytes per sample (CH1, CH2, digital) |
| `WAV:POIN?` | samples per capture (2048) |
| `WAV:PRE?` | `points,dt,vdiv1,vdiv2,pos1,pos2,counts_per_div,invalid` |
| `WAV:DATA?` | last capture as binary block |

Samples are calibrated values 0..255 as on the screen. Approximate voltage:
`(sample - pos) * vdiv / counts_per_div`. The first `invalid` samples hold no
data. In AUTO mode with slow time bases, samples after the screen part may be
from an older capture.

### minigen

The prefix `SOUR:` is optional.

| Command | Description |
|---|---|
| `FUNC DC\|SIN\|SINL\|TRI\|RAMP\|SQU\|CARD` (`?`) | waveform (SINL: sine low quality) |
| `FREQ <Hz>` (`?`) | frequency, the nearest possible value is used |
| `AMPL <0..100>` (`?`) | amplitude in percent, 5 % steps, not for SQU |
| `OFFS <0..100>` (`?`) | offset in percent, 5 % steps, not for SQU |
| `DCYC <0..100>` (`?`) | duty cycle in percent, SQU only |

## WSL2 on Windows 11

The device can be attached to WSL2 with [usbipd-win](https://github.com/dorssel/usbipd-win).
Attach it by hardware id, so the USB disk (`0483:5720`, same port) stays on Windows:

```
usbipd bind --hardware-id 1209:db42            # once, administrator, app in remote mode
usbipd attach --wsl --hardware-id 1209:db42 --auto-attach
```

`--auto-attach` attaches the device again after every restart or app switch.
For the udev rules inside WSL, enable systemd (`[boot]` `systemd=true` in
`/etc/wsl.conf`). On Windows itself, pyserial works directly with the COM port.

## Source

- `remote.h`, `remote.cpp`: USB CDC, command parser, answers
- `../../58_gabmini/source/RemoteOsc.cpp`, `../../60_gabgen/source/RemoteGen.cpp`: commands
- USB stack: `system/apps_featured/69_webusbosc/source/v3/webusb`
