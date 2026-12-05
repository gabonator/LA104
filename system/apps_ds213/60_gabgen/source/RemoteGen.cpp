// USB remote control of minigen (ENABLE_REMOTE), SCPI style commands.
// See apps_ds213/common/remote/remote.h and python/ds203remote.py
// The prefix SOURce: is optional.
//
//   *IDN?                                  identification
//   [SOURce:]FUNCtion DC|SINusoid|SINLq|TRIangle|RAMP|SQUare|CARDiac   (?)
//   [SOURce:]FREQuency <Hz>                (?) result is the nearest possible frequency
//   [SOURce:]AMPLitude <percent 0..100>    (?) 5 % steps, not for SQUare
//   [SOURce:]OFFSet <percent 0..100>       (?) 5 % steps, not for SQUare
//   [SOURce:]DCYCle <percent 0..100>       (?) SQUare only
//   SYSTem:KEY LEFT|RIGHT|UP|DOWN|F1..F4   press a key
//   SYSTem:ERRor?  SYSTem:EXIT  SYSTem:RUN "<file.elf> [args]"

#ifdef ENABLE_REMOTE
#include "MainWnd.h"
#include "../../common/remote/remote.h"

namespace
{
  typedef CSettings::Generator G;
  // index = Settings.Gen.Wave, "Volatile" cannot be selected remotely
  const char* const kFunctions[] = {"DC", "SINusoid", "SINLq", "TRIangle", "RAMP", "SQUare", "CARDiac"};
  const int kFunctionCount = 7;

  CWndMenuGenerator& Menu() { return MainWnd.m_wndMenuGenerator; }

  void Changed(CWnd* item)
  {
    // same path as the menu item after a key press
    Menu().OnMessage(item, ToWord('i', 'u'), 0);
    MainWnd.Invalidate();
  }

  bool Bad()
  {
    REMOTE::Error(-224, "Illegal parameter value");
    return true;
  }

  bool Percent(REMOTE::TCommand& cmd, int& percent)
  {
    float v;
    if (!REMOTE::ArgFloat(cmd, v) || v < 0 || v > 100)
      return false;
    percent = (int)(v + 0.5f);
    return true;
  }

  bool Handle(REMOTE::TCommand& cmd)
  {
    using namespace REMOTE;

    // optional SOURce: prefix
    if (strncmp(cmd.header, "SOURCE:", 7) == 0)
      cmd.header += 7;
    else if (strncmp(cmd.header, "SOUR:", 5) == 0)
      cmd.header += 5;

    if (Is(cmd, "FUNCtion"))
    {
      if (cmd.query)
      {
        int w = Settings.Gen.Wave;
        Print("%s", w < kFunctionCount ? kFunctions[w] : "VOLATILE");
        PrintEnd();
        return true;
      }
      for (int i = 0; i < kFunctionCount; i++)
        if (ArgWord(cmd, kFunctions[i]))
        {
          *(NATIVEENUM*)&Settings.Gen.Wave = i;
          Changed(&Menu().m_itmWave);
          return true;
        }
      return Bad();
    }
    if (Is(cmd, "FREQuency"))
    {
      if (cmd.query)
      {
        PrintFloat(Menu().m_itmFreq.GetFrequency());
        PrintEnd();
        return true;
      }
      float f;
      if (!ArgFloat(cmd, f) || f < 1.0f || f > 20e6f)
        return Bad();
      Menu().m_itmFreq.SetFrequency(f);
      Changed(&Menu().m_itmFreq);
      return true;
    }
    if (Is(cmd, "AMPLitude") || Is(cmd, "VOLTage") || Is(cmd, "VOLTage:AMPLitude"))
    {
      if (cmd.query)
      {
        Print("%d", (int)(Menu().m_itmAmpl.GetAmplitude() * 50.0f + 0.5f));
        PrintEnd();
        return true;
      }
      int p;
      if (!Percent(cmd, p))
        return Bad();
      Menu().m_itmAmpl.SetAmplitude(p / 50.0f);
      Changed(&Menu().m_itmAmpl);
      return true;
    }
    if (Is(cmd, "OFFSet") || Is(cmd, "VOLTage:OFFSet"))
    {
      if (cmd.query)
      {
        Print("%d", (int)(Menu().m_itmOffset.GetOffset() * 50.0f + 0.5f));
        PrintEnd();
        return true;
      }
      int p;
      if (!Percent(cmd, p))
        return Bad();
      Menu().m_itmOffset.SetOffset(p / 50.0f);
      Changed(&Menu().m_itmOffset);
      return true;
    }
    if (Is(cmd, "DCYCle") || Is(cmd, "PULSe:DCYCle"))
    {
      if (cmd.query)
      {
        Print("%d", CCoreGenerator::GetDuty());
        PrintEnd();
        return true;
      }
      int p;
      if (!Percent(cmd, p))
        return Bad();
      Settings.Gen.nDuty = p;
      CCoreGenerator::SetDuty(p);
      Changed(&Menu().m_itmDuty);
      return true;
    }
    if (Is(cmd, "SYSTem:KEY") && !cmd.query)
    {
      int key;
      if (!ArgKey(cmd, key))
        return Bad();
      MainWnd.WindowMessage(CWnd::WmKey, key);
      return true;
    }
    return false;
  }
}

// Called from the main loop, returns false when the app should exit
bool RemoteProcess()
{
  REMOTE::TCommand cmd;
  bool exit = false;
  while (REMOTE::GetCommand(cmd))
  {
    if (!REMOTE::HandleCommon(cmd, "Gabriel,DS203 minigen,0,1.0", exit) && !Handle(cmd))
      REMOTE::Error(-113, "Undefined header");
    if (exit)
      return false;
  }
  return true;
}
#endif
