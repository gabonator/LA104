#!/usr/bin/env python3
"""
Remote control of the DS203 apps miniosc and minigen over USB.

The apps start in remote mode by default (argument "noremote" keeps the USB
disk), e.g. through the USB disk pipe:

    ds203pipe.py run miniosc

The USB disk then disappears and the device shows up as a USB serial port
(VID 0x1209, PID 0xdb42, /dev/ttyACM*, COMx). The USB product string tells
the apps apart: "DS203 miniosc", "DS203 minigen", "DS203 Oscilloscope" (webosc).
Fixed device names with a udev rule, e.g. /etc/udev/rules.d/99-ds203.rules:

    SUBSYSTEM=="tty", ATTRS{idVendor}=="1209", ATTRS{idProduct}=="db42", ATTRS{product}=="DS203 miniosc", SYMLINK+="ds203-miniosc", MODE="0666"
    SUBSYSTEM=="tty", ATTRS{idVendor}=="1209", ATTRS{idProduct}=="db42", ATTRS{product}=="DS203 minigen", SYMLINK+="ds203-minigen", MODE="0666"

The apps understand SCPI style command lines, so the port can also be used
from pyvisa:

    rm = pyvisa.ResourceManager("@py")
    dso = rm.open_resource("ASRL/dev/ttyACM0::INSTR",
                           read_termination="\\n", write_termination="\\n")
    print(dso.query("*IDN?"))

Leaving remote mode (SYST:EXIT, or leaving the app with the keys) restarts
the device, so the USB disk comes back. SYST:RUN switches to another app and
keeps remote mode unless "noremote" is passed along:

    ds203remote.py switch MINIGEN.ELF

Requirements: pyserial (pip install pyserial); numpy only for "capture --npy".

Examples:
  ds203remote.py idn
  ds203remote.py cmd "TIM:SCAL 1e-3" "CHAN1:SCAL 0.5" "TIM:SCAL?"
  ds203remote.py capture --csv wave.csv
  ds203remote.py gen --func SIN --freq 1000 --ampl 50
  ds203remote.py exit
"""

import argparse
import sys
import time

VID, PID = 0x1209, 0xDB42


PRODUCTS = {"miniosc": "DS203 miniosc", "minigen": "DS203 minigen", "webosc": "DS203 Oscilloscope"}


def find_port(app=None):
    """Serial port of the device; app (miniosc, minigen, webosc) checks the
    USB product string. Without a product string (some systems) any match is taken."""
    from serial.tools import list_ports
    found = []
    for p in list_ports.comports():
        if p.vid == VID and p.pid == PID:
            if app is None or p.product is None or p.product == PRODUCTS[app]:
                return p.device
            found.append(p.product)
    if found:
        raise SystemExit("error: %s not running in remote mode, found: %s" % (app, ", ".join(found)))
    raise SystemExit("error: device not found; start the app with: ds203pipe.py run %s"
                     % (app or "miniosc"))


class Instrument:
    """SCPI over the CDC serial port of the DS203 apps."""

    app = None   # expected app, see PRODUCTS

    def __init__(self, port=None, timeout=2.0):
        import serial
        self.ser = serial.Serial(port or find_port(self.app), 115200, timeout=timeout)
        self.ser.reset_input_buffer()

    def close(self):
        self.ser.close()

    def write(self, command):
        self.ser.write((command + "\n").encode("ascii"))

    def _timeout(self, message):
        # drop the rest of an interrupted answer so later answers stay in step
        time.sleep(0.3)
        self.ser.reset_input_buffer()
        raise TimeoutError(message)

    def readline(self):
        line = self.ser.readline()
        if not line.endswith(b"\n"):
            self._timeout("no answer from device")
        return line.decode("ascii").strip()

    def query(self, command):
        self.write(command)
        return self.readline()

    def query_float(self, command):
        return float(self.query(command))

    def query_block(self, command):
        """IEEE 488.2 definite length block: #<n><len><data>\\n"""
        self.write(command)
        head = self.ser.read(2)
        if len(head) != 2 or head[:1] != b"#" or not head[1:2].isdigit():
            self._timeout("bad block header %r" % head)
        n = int(head[1:2])
        length = int(self.ser.read(n))
        data = self.ser.read(length)
        if len(data) != length:
            self._timeout("block truncated: %d of %d bytes" % (len(data), length))
        self.ser.read(1)  # "\n"
        return data

    def check_error(self):
        err = self.query("SYST:ERR?")
        if not err.startswith("0,"):
            raise RuntimeError("device error: " + err)

    def idn(self):
        return self.query("*IDN?")

    def key(self, name):
        self.write("SYST:KEY " + name)

    def exit(self):
        """Leave the app; the device restarts and the USB disk comes back."""
        self.write("SYST:EXIT")
        self.ser.flush()
        self.close()

    def switch(self, app, remote=True):
        """Start another app (8.3 name) after a restart, by default in remote mode."""
        name = app.upper()
        if not name.endswith(".ELF"):
            name += ".ELF"
        base = name[:-4]
        if not (1 <= len(base) <= 8 and "." not in base and " " not in base):
            raise ValueError("%s is not an 8.3 file name" % name)
        request = name + ("" if remote else " noremote")
        if len(request) > 31:
            raise ValueError("app name and arguments longer than 31 characters")
        self.write('SYST:RUN "%s"' % request)
        self.ser.flush()
        self.close()


class Scope(Instrument):
    """miniosc"""
    app = "miniosc"

    def capture(self, source="ALL", wait=True, timeout=5.0):
        """Returns dict with raw samples (0..255, calibrated like the screen),
        digital bits and scaling. With wait=True it waits for a new capture
        (not when stopped, TRIG:SWE NONE). The first "invalid" samples hold no
        data and are removed."""
        if wait and self.query("TRIG:SWE?") == "NONE":
            wait = False
        if wait:
            count = int(self.query("ACQ:COUN?"))
            end = time.time() + timeout
            while int(self.query("ACQ:COUN?")) == count:
                if time.time() > end:
                    raise TimeoutError("no new capture (trigger?)")
                time.sleep(0.05)
        self.write("WAV:SOUR " + source)
        pre = self.query("WAV:PRE?").split(",")
        points, dt = int(pre[0]), float(pre[1])
        vdiv = [float(pre[2]), float(pre[3])]
        pos = [int(pre[4]), int(pre[5])]
        cpd = int(pre[6])
        invalid = int(pre[7])
        width = 3 if source.upper() == "ALL" else 1
        data = self.query_block("WAV:DATA?")[invalid * width:]
        points -= invalid
        result = {"points": points, "dt": dt, "vdiv": vdiv, "pos": pos, "counts_per_div": cpd}
        if source.upper() == "ALL":
            result["ch1"] = list(data[0::3])
            result["ch2"] = list(data[1::3])
            result["dig"] = list(data[2::3])
        else:
            result[source.lower().replace("chan", "ch")] = list(data)
        return result

    @staticmethod
    def volts(raw, vdiv, pos, counts_per_div):
        """Approximate voltage: 0 V is at the channel position."""
        return [(r - pos) * vdiv / counts_per_div for r in raw]


class Generator(Instrument):
    """minigen"""
    app = "minigen"

    def set(self, func=None, freq=None, ampl=None, offset=None, duty=None):
        if func is not None:
            self.write("FUNC " + func)
        if freq is not None:
            self.write("FREQ %g" % freq)
        if ampl is not None:
            self.write("AMPL %g" % ampl)
        if offset is not None:
            self.write("OFFS %g" % offset)
        if duty is not None:
            self.write("DCYC %g" % duty)
        self.check_error()

    def status(self):
        return {"func": self.query("FUNC?"), "freq": self.query_float("FREQ?"),
                "ampl": self.query("AMPL?"), "offset": self.query("OFFS?"),
                "duty": self.query("DCYC?")}


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", help="serial port, default: find by USB id")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("idn", help="identify the running app")
    sub.add_parser("list", help="list connected DS203 serial ports with their app")
    c = sub.add_parser("cmd", help="send SCPI commands, print answers of queries")
    c.add_argument("commands", nargs="+")
    cap = sub.add_parser("capture", help="read a capture from miniosc")
    cap.add_argument("--csv", help="write time,ch1,ch2,dig (volts) to file")
    cap.add_argument("--npy", help="write raw samples to .npy file (needs numpy)")
    cap.add_argument("--nowait", action="store_true", help="return the last capture")
    g = sub.add_parser("gen", help="set minigen")
    g.add_argument("--func", help="DC SIN SINL TRI RAMP SQU CARD")
    g.add_argument("--freq", type=float, help="Hz")
    g.add_argument("--ampl", type=float, help="percent")
    g.add_argument("--offset", type=float, help="percent")
    g.add_argument("--duty", type=float, help="percent, square only")
    k = sub.add_parser("key", help="press a key")
    k.add_argument("name", choices=["left", "right", "up", "down", "f1", "f2", "f3", "f4"])
    sw = sub.add_parser("switch", help="restart into another app in remote mode")
    sw.add_argument("app", help="8.3 file name, e.g. minigen or MINIGEN.ELF")
    sub.add_parser("exit", help="leave remote mode (device restarts)")
    a = ap.parse_args()

    if a.cmd == "capture":
        dso = Scope(a.port)
        r = dso.capture(wait=not a.nowait)
        dso.check_error()
        print("%d points, %g s/sample, CH1 %g V/div, CH2 %g V/div"
              % (r["points"], r["dt"], r["vdiv"][0], r["vdiv"][1]))
        if a.csv:
            v1 = Scope.volts(r["ch1"], r["vdiv"][0], r["pos"][0], r["counts_per_div"])
            v2 = Scope.volts(r["ch2"], r["vdiv"][1], r["pos"][1], r["counts_per_div"])
            with open(a.csv, "w") as f:
                f.write("time,ch1,ch2,dig\n")
                for i in range(r["points"]):
                    f.write("%g,%.4f,%.4f,%d\n" % (i * r["dt"], v1[i], v2[i], r["dig"][i]))
            print("wrote " + a.csv)
        if a.npy:
            import numpy as np
            np.save(a.npy, np.array([r["ch1"], r["ch2"], r["dig"]], dtype=np.uint8))
            print("wrote " + a.npy)
        return

    if a.cmd == "list":
        from serial.tools import list_ports
        for p in list_ports.comports():
            if p.vid == VID and p.pid == PID:
                print("%s  %s" % (p.device, p.product))
        return

    dev = Instrument(a.port)
    if a.cmd == "idn":
        print(dev.idn())
    elif a.cmd == "cmd":
        for command in a.commands:
            if "?" in command.split()[0]:
                print(dev.query(command))
            else:
                dev.write(command)
        dev.check_error()
    elif a.cmd == "gen":
        dev.close()
        gen = Generator(a.port)
        gen.set(a.func, a.freq, a.ampl, a.offset, a.duty)
        print(gen.status())
    elif a.cmd == "key":
        dev.key(a.name)
    elif a.cmd == "switch":
        dev.switch(a.app)
    elif a.cmd == "exit":
        dev.exit()


if __name__ == "__main__":
    main()
