#pragma once
// Hidden command pipe over the USB disk (ENABLE_PIPE)
//
// The host writes one line into the hidden file PIPE.SYS on the USB disk:
//   "PIPE <seq> <command> [argument]"
// The firmware polls the first 64 bytes of the file's data sector directly in
// flash (from KEY::GetKey, every 500 ms) and executes the line when <seq>
// differs from the last one seen. The device never writes to the disk.
//
// Commands:
//   run <file.elf> [args]
//                    exit the running app (Escape key pulses for up to 3 s,
//                    if the app does not exit: reset, the name is kept in the
//                    RTC backup registers) and start file.elf (8.3 name); the app
//                    gets "<file.elf> [args]" from BIOS::OS::GetArgument()
//   key <name>       inject one key: left right up down f1 f2 f3 f4
//   reset            restart the device

#ifdef ENABLE_PIPE
#include <stdint.h>

namespace PIPE
{
  extern char gRunRequest[32];   // app requested by "run", consumed by main loop
  extern bool gExitRequest;      // GetKey sends Escape pulses to the running app
  extern bool gAppRunning;       // set by main loop around SYS::Execute

  void Init(bool boot);          // find PIPE.SYS; at boot or for a new file ignore the stored command
  void Poll();                   // called from KEY::GetKey
  void RunAfterReset(const char* name); // store name in backup registers, reset
  void TakeBootRequest();        // at boot: move stored name to gRunRequest
}
#endif
