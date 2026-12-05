#!/usr/bin/env python3
"""
Remote control for DS203 / DS203HD / DS213 running the "webosc" app
(apps_featured/69_webusbosc).

The app enumerates as a USB CDC-ACM serial port (VID 0x1209, PID 0xdb42),
so no driver is needed: Linux shows it as /dev/ttyACM*, Windows as COMx.
It speaks the same text protocol as the browser client (web/v3/bios.js):

  host  -> "OSC::Enable(1);"            device -> "{ret:0}"
  host  -> "OSC::Transfer(30,1000);"    device -> "{bulk:3000,bps:24}"
                                                  <3000 binary bytes>
                                                  "{ret:0}"

Requires: pip install pyserial

Examples:
  ds203ctl.py call "GEN::GetFrequency();"
  ds203ctl.py gen --freq 1000 --duty 50
  ds203ctl.py capture --timebase 1ms --range 1V -o wave.csv
  ds203ctl.py print 10 40 "Hello from Python"
"""

import argparse
import re
import sys
import time

import serial
import serial.tools.list_ports

USB_VID = 0x1209
USB_PID = 0xDB42

# Enumerations, same values as web/v3/bios.js
INPUT = {"CH1": 0, "CH2": 1, "CH3": 2, "CH4": 3}
COUPLING = {"DC": 0, "AC": 1}
RANGE = {"50mV": 0, "100mV": 1, "200mV": 2, "500mV": 3,
         "1V": 4, "2V": 5, "5V": 6, "10V": 7}
TRIGGER = {"EdgeHL": 0, "EdgeLH": 1, "LevelLow": 2, "LevelHigh": 3,
           "LowerDTLow": 4, "GreaterDTLow": 5, "LowerDTHigh": 6,
           "GreaterDTHigh": 7, "None": 8, "Streaming": 9}
TIMEBASE = {"100ns": 100e-9, "200ns": 200e-9, "500ns": 500e-9,
            "1us": 1e-6, "2us": 2e-6, "5us": 5e-6,
            "10us": 10e-6, "20us": 20e-6, "50us": 50e-6,
            "100us": 100e-6, "200us": 200e-6, "500us": 500e-6,
            "1ms": 1e-3, "2ms": 2e-3, "5ms": 5e-3,
            "10ms": 10e-3, "20ms": 20e-3, "50ms": 50e-3,
            "100ms": 100e-3, "200ms": 200e-3, "500ms": 500e-3, "1s": 1.0}
GEN_MODE = {"off": 0, "square": 1, "buffer": 2, "logicHigh": 3, "logicLow": 4}

# The first samples after a trigger are unreliable (web client skips 30)
SAMPLE_SKIP = 30
SAMPLE_COUNT = 4096


class DeviceError(Exception):
    pass


def find_port():
    for p in serial.tools.list_ports.comports():
        if p.vid == USB_VID and p.pid == USB_PID:
            return p.device
    raise DeviceError("Device not found (is the webosc app running and USB connected?)")


class DS203:
    def __init__(self, port=None, timeout=2.0):
        self.ser = serial.Serial(port or find_port(), 115200, timeout=timeout)
        self.ser.dtr = True     # app waits for SET_CONTROL_LINE_STATE
        time.sleep(0.1)
        self.ser.reset_input_buffer()

    def close(self):
        self.ser.close()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    # --- protocol ---------------------------------------------------------

    def _read_reply(self):
        """Read one '{...}' reply and return it as dict of key -> str."""
        buf = b""
        while True:
            c = self.ser.read(1)
            if not c:
                raise DeviceError("Timeout, partial reply: %r" % buf)
            if not buf and c != b"{":
                continue        # skip noise between replies
            buf += c
            if c == b"}":
                break
        text = buf.decode("ascii", "replace")
        return dict(re.findall(r"(\w+):([^,}]*)", text))

    def call(self, command):
        """Send a raw command, e.g. 'OSC::Ready();', return the 'ret' value."""
        if not command.rstrip().endswith(";"):
            command += ";"
        self.ser.write(command.encode("ascii"))
        reply = self._read_reply()
        ret = reply.get("ret")
        return int(ret, 0) if ret not in (None, "") else reply

    # --- oscilloscope -----------------------------------------------------

    def osc_enable(self, on=True):
        return self.call("OSC::Enable(%d);" % (1 if on else 0))

    def osc_input(self, channel="CH1", coupling="DC", rng="1V", offset=100):
        """offset: raw vertical position 0..255 (see web/v3/calibration.js)"""
        return self.call("OSC::ConfigureInput(%d,%d,%d,%d);" % (
            INPUT[channel], COUPLING[coupling], RANGE[rng], offset))

    def osc_timebase(self, timebase="1ms"):
        return self.call("OSC::ConfigureTimebase(%g);" % TIMEBASE[timebase])

    def osc_trigger(self, mode="EdgeLH", level=128, source="CH1", time_pos=150):
        return self.call("OSC::ConfigureTrigger(%d,%d,%d,%d);" % (
            time_pos, level, TRIGGER[mode], INPUT[source]))

    def osc_restart(self):
        return self.call("OSC::Restart();")

    def osc_ready(self):
        return bool(self.call("OSC::Ready();"))

    def osc_transfer(self, begin=SAMPLE_SKIP, count=SAMPLE_COUNT - SAMPLE_SKIP - 15):
        """Return list of (ch1, ch2, digital) tuples, raw 0..255 values."""
        self.ser.write(("OSC::Transfer(%d,%d);" % (begin, count)).encode("ascii"))
        head = self._read_reply()
        if "bulk" not in head:
            raise DeviceError("Unexpected reply: %r" % head)
        nbytes = int(head["bulk"])
        bps = int(head.get("bps", 24))
        data = self.ser.read(nbytes)
        if len(data) != nbytes:
            raise DeviceError("Short bulk transfer: %d of %d bytes" % (len(data), nbytes))
        self._read_reply()      # trailing {ret:0}
        if bps == 8:            # streaming mode: CH1 only
            return [(b, 0, 0) for b in data]
        return [tuple(data[i:i + 3]) for i in range(0, len(data), 3)]

    def capture(self, timeout=5.0, **transfer_args):
        """Restart acquisition, wait for trigger/full buffer, return samples."""
        self.osc_restart()
        end = time.time() + timeout
        while not self.osc_ready():
            if time.time() > end:
                raise DeviceError("No trigger within %.1f s" % timeout)
            time.sleep(0.02)
        return self.osc_transfer(**transfer_args)

    # --- generator --------------------------------------------------------

    def gen_frequency(self, hz):
        return self.call("GEN::SetFrequency(%d);" % hz)

    def gen_get_frequency(self):
        return self.call("GEN::GetFrequency();")

    def gen_duty(self, percent):
        return self.call("GEN::SetDuty(%d);" % percent)

    def gen_mode(self, mode="square", ptr=0, length=0):
        return self.call("GEN::SetMode(%d,%d,%d);" % (GEN_MODE[mode], ptr, length))

    # --- memory / display -------------------------------------------------

    def mem_read32(self, addr):
        return self.call("MEM::Read32(0x%x);" % addr)

    def mem_write32(self, addr, value):
        return self.call("MEM::Write32(0x%x, 0x%x);" % (addr, value))

    def lcd_print(self, x, y, text, fg=0xffff, bg=0x0000):
        text = text.replace('"', "'")
        return self.call('LCD::Print(%d,%d,0x%x,0x%x,"%s");' % (x, y, fg, bg, text))


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", help="serial port (default: auto-detect by USB id)")
    sub = ap.add_subparsers(dest="cmd", required=True)

    c = sub.add_parser("call", help="send a raw command")
    c.add_argument("command")

    g = sub.add_parser("gen", help="configure signal generator")
    g.add_argument("--mode", choices=GEN_MODE, default="square")
    g.add_argument("--freq", type=int)
    g.add_argument("--duty", type=int)

    s = sub.add_parser("capture", help="capture one waveform")
    s.add_argument("--channel", choices=["CH1", "CH2"], default="CH1")
    s.add_argument("--range", choices=RANGE, default="1V")
    s.add_argument("--coupling", choices=COUPLING, default="DC")
    s.add_argument("--offset", type=int, default=100)
    s.add_argument("--timebase", choices=TIMEBASE, default="1ms")
    s.add_argument("--trigger", choices=TRIGGER, default="None")
    s.add_argument("--level", type=int, default=128)
    s.add_argument("-o", "--output", help="CSV file (default: stdout)")

    p = sub.add_parser("print", help="print text on the device screen")
    p.add_argument("x", type=int)
    p.add_argument("y", type=int)
    p.add_argument("text")

    a = ap.parse_args()
    try:
        with DS203(a.port) as dev:
            if a.cmd == "call":
                print(dev.call(a.command))
            elif a.cmd == "gen":
                dev.gen_mode(a.mode)
                if a.freq is not None:
                    dev.gen_frequency(a.freq)
                if a.duty is not None:
                    dev.gen_duty(a.duty)
                print("frequency:", dev.gen_get_frequency())
            elif a.cmd == "capture":
                dev.osc_enable(True)
                dev.osc_input(a.channel, a.coupling, a.range, a.offset)
                dev.osc_timebase(a.timebase)
                dev.osc_trigger(a.trigger, a.level, a.channel)
                samples = dev.capture()
                dt = TIMEBASE[a.timebase] / 30.0     # 30 samples per division
                out = open(a.output, "w") if a.output else sys.stdout
                out.write("t,ch1,ch2,digital\n")
                for i, (c1, c2, d) in enumerate(samples):
                    out.write("%g,%d,%d,%d\n" % (i * dt, c1, c2, d))
                if a.output:
                    out.close()
                    print("%d samples written to %s" % (len(samples), a.output))
            elif a.cmd == "print":
                dev.lcd_print(a.x, a.y, a.text)
    except (DeviceError, serial.SerialException) as e:
        sys.exit("error: %s" % e)


if __name__ == "__main__":
    main()
