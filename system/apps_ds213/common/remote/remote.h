#pragma once
// USB remote control for DS203 apps (ENABLE_REMOTE)
//
// Turns the USB port into a CDC serial port (VID 0x1209, PID 0xdb42, USB
// product string per app: "DS203 miniosc", "DS203 minigen"; same USB stack
// as the WebUSB oscilloscope app, "DS203 Oscilloscope") and reads SCPI style command
// lines terminated by '\n'. Responses end with '\n'. Binary data is sent as
// an IEEE 488.2 definite length block "#<n><length><data>\n".
//
// The DS203 USB disk is served by the closed SYS code; while remote mode is
// active the USB disk is gone. Stop() therefore restarts the device so the
// USB disk comes back.
//
// Remote mode is the default; the app keeps the USB disk when it is started
// with the argument "noremote", e.g. over the USB disk pipe:
//   ds203pipe.py run miniosc noremote

#include <stdint.h>

namespace REMOTE
{
  bool Requested();                    // no "noremote" token in BIOS::OS::GetArgument()
  void Start(const char* product);     // USB product string, e.g. "DS203 miniosc"
  void Stop(const char* runAfter = nullptr); // restarts the device; runAfter:
                                       // "<file.elf> [args]" started after the restart
  bool Active();

  // Command parsing
  struct TCommand
  {
    char* header;                      // upper case, without leading ':' and '?'
    bool query;
    char* args;
    int suffix;                        // numeric suffix of a '#' node, e.g. CHAN2 -> 2
  };

  bool GetCommand(TCommand& cmd);      // next received command line
  // Pattern in SCPI notation, upper case part is the short form:
  // "CHANnel#:SCALe" matches CHAN1:SCAL, CHANNEL2:SCALE, CHAN:SCAL (suffix 1)
  bool Is(TCommand& cmd, const char* pattern);
  bool ArgFloat(TCommand& cmd, float& value);
  bool ArgInt(TCommand& cmd, int& value);
  bool ArgWord(TCommand& cmd, const char* pattern); // matches next word, consumes on success
  bool ArgBool(TCommand& cmd, bool& value);         // ON OFF 1 0
  bool ArgKey(TCommand& cmd, int& key);             // LEFT RIGHT UP DOWN F1..F4 -> BIOS::KEY
  char* ArgRest(TCommand& cmd);                     // rest of line, quotes removed

  // Responses
  void Print(const char* format, ...); // spf format, no float support
  void PrintFloat(float value);        // without line end
  void PrintEnd();                     // "\n" and flush
  void Write(const void* data, int len);
  void BlockHeader(int len);           // "#<n><len>"
  void Flush();

  // Error queue for SYSTem:ERRor?
  void Error(int code, const char* text);
  void ReportError();

  // Commands every app understands: *IDN? *RST *CLS (clear errors) *OPC?
  // SYST:ERR? SYST:EXIT SYST:RUN "<file.elf> [args]"
  // Returns true when handled; sets exit for SYST:EXIT and SYST:RUN, the app
  // should leave its main loop and call Stop(RunAfterExit()).
  bool HandleCommon(TCommand& cmd, const char* idn, bool& exit);
  const char* RunAfterExit();          // set by SYST:RUN, else nullptr
}
