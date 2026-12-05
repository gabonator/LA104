// USB remote control of miniosc (ENABLE_REMOTE), SCPI style commands.
// See apps_ds213/common/remote/remote.h and python/ds203remote.py
//
//   *IDN?                                  identification
//   RUN | STOP                             start / stop acquisition
//   TRIGger:SWEep AUTO|NORMal|SINGle|SCAN|NONE   (?) same as the trigger menu
//   TRIGger:SOURce CHAN1|CHAN2|CHAN3|CHAN4 (?) query may return MATH
//   TRIGger:SLOPe POSitive|NEGative        (?)
//   TRIGger:LEVel <raw 0..255>             (?)
//   TIMebase:SCALe <s/div>                 (?) nearest available step
//   CHANnel<n>:SCALe <V/div>               (?) n = 1, 2; includes probe factor
//   CHANnel<n>:COUPling AC|DC|GND          (?)
//   CHANnel<n>:PROBe 1|10|100|1000         (?)
//   CHANnel<n>:POSition <raw>              (?) screen position of 0 V
//   CHANnel<n>:DISPlay ON|OFF              (?)
//   ACQuire:COUNt?                         number of complete captures so far (triggered,
//                                          or in AUTO the screen part filled)
//   WAVeform:SOURce CHAN1|CHAN2|ALL        (?) ALL: 3 bytes per sample
//   WAVeform:POINts?                       samples per capture
//   WAVeform:PREamble?                     points,dt,vdiv1,vdiv2,pos1,pos2,counts/div,invalid
//                                          invalid: the first samples hold no data
//   WAVeform:DATA?                         #<n><len> binary block of the last capture
//   SYSTem:KEY LEFT|RIGHT|UP|DOWN|F1..F4   press a key
//   SYSTem:ERRor?  SYSTem:EXIT  SYSTem:RUN "<file.elf> [args]"

#ifdef ENABLE_REMOTE
#include "MainWnd.h"
#include "../../common/remote/remote.h"

namespace
{
  enum EWaveSource { WaveAll, WaveCh1, WaveCh2 };
  EWaveSource gWaveSource = WaveAll;
  CSettings::Trigger::ESync gRunSync = CSettings::Trigger::_Auto;

  const int CountsPerDiv = 256 / CWndGraph::DivsY;

  // same as the trigger menu (MenuInput.cpp) after a change of Sync
  void SetSync(CSettings::Trigger::ESync sync)
  {
    typedef CSettings::Trigger T;
    Settings.Trig.Sync = sync;
    int nInvalid = sync == T::_None ? 150 : 30;
    Settings.Time.InvalidFirst = nInvalid;
    if (Settings.Time.Shift < nInvalid)
      Settings.Time.Shift = nInvalid;
#ifdef DS203
    BIOS::ADC::Enable(true);
    BIOS::ADC::Restart(0);
#endif
    Settings.Trig.State = sync == T::_Single ? T::_Wait : T::_Run;
    Settings.Trig.nLastChange = BIOS::SYS::GetTick();
  }

  void Apply()
  {
    CCoreOscilloscope::ConfigureTrigger();
    CCoreOscilloscope::ConfigureAdc();
    MainWnd.Invalidate();
  }

  CSettings::AnalogChannel* Channel(int n)
  {
    if (n == 1)
      return &Settings.CH1;
    if (n == 2)
      return &Settings.CH2;
    return nullptr;
  }

  // index of the table entry nearest to value (logarithmic distance)
  int Nearest(const float* table, int count, float value)
  {
    int best = 0;
    float bestRatio = 1e30f;
    for (int i = 0; i < count; i++)
    {
      float r = value > table[i] ? value / table[i] : table[i] / value;
      if (r < bestRatio)
      {
        bestRatio = r;
        best = i;
      }
    }
    return best;
  }

  void SendWaveform()
  {
    CSettings::Calibrator::FastCalc cal1, cal2;
    Settings.CH1Calib.Prepare(&Settings.CH1, cal1);
    Settings.CH2Calib.Prepare(&Settings.CH2, cal2);

    int bytes = gWaveSource == WaveAll ? 3 : 1;
    REMOTE::BlockHeader(Sampler::Samples * bytes);
    for (int i = 0; i < Sampler::Samples; i++)
    {
      uint32_t sample = Sampler::GetAt(i);
      int ch1 = Settings.CH1Calib.Correct(cal1, (ui8)(sample & 0xff));
      int ch2 = Settings.CH2Calib.Correct(cal2, (ui8)((sample >> 8) & 0xff));
      uint8_t out[3];
      out[0] = ch1 < 0 ? 0 : ch1 > 255 ? 255 : ch1;
      out[1] = ch2 < 0 ? 0 : ch2 > 255 ? 255 : ch2;
      out[2] = (sample >> 16) & 3;
      if (gWaveSource == WaveAll)
        REMOTE::Write(out, 3);
      else
        REMOTE::Write(&out[gWaveSource == WaveCh1 ? 0 : 1], 1);
    }
    REMOTE::PrintEnd();
  }

  bool Bad()
  {
    REMOTE::Error(-224, "Illegal parameter value");
    return true;
  }

  // returns true if the command was recognized
  bool Handle(REMOTE::TCommand& cmd)
  {
    using namespace REMOTE;
    typedef CSettings::Trigger T;

    if (Is(cmd, "RUN") && !cmd.query)
    {
      SetSync(Settings.Trig.Sync == T::_None ? gRunSync : Settings.Trig.Sync);
      Apply();
      return true;
    }
    if (Is(cmd, "STOP") && !cmd.query)
    {
      if (Settings.Trig.Sync != T::_None)
        gRunSync = Settings.Trig.Sync;
      SetSync(T::_None);
      Apply();
      return true;
    }

    if (Is(cmd, "TRIGger:SWEep"))
    {
      static const char* const names[] = {"AUTO", "NORMal", "SINGle", "SCAN", "NONE"};
      if (cmd.query)
      {
        Print("%s", names[Settings.Trig.Sync]);
        PrintEnd();
        return true;
      }
      for (int i = 0; i < 5; i++)
        if (ArgWord(cmd, names[i]))
        {
          SetSync((T::ESync)i);
          Apply();
          return true;
        }
      return Bad();
    }
    if (Is(cmd, "TRIGger:SOURce"))
    {
      static const char* const names[] = {"CHANnel1", "CHANnel2", "CHANnel3", "CHANnel4"};
      if (cmd.query)
      {
        if (Settings.Trig.Source == T::_Math)
          Print("MATH");
        else
          Print("CHAN%d", (int)Settings.Trig.Source + 1);
        PrintEnd();
        return true;
      }
      for (int i = 0; i < 4; i++)
        if (ArgWord(cmd, names[i]))
        {
          *(NATIVEENUM*)&Settings.Trig.Source = i;
          Apply();
          return true;
        }
      return Bad();
    }
    if (Is(cmd, "TRIGger:SLOPe"))
    {
      if (cmd.query)
      {
        Print(Settings.Trig.Type == T::_EdgeHL ? "NEG" : Settings.Trig.Type == T::_EdgeLH ? "POS" : "OTHER");
        PrintEnd();
        return true;
      }
      if (ArgWord(cmd, "POSitive"))
        Settings.Trig.Type = T::_EdgeLH;
      else if (ArgWord(cmd, "NEGative"))
        Settings.Trig.Type = T::_EdgeHL;
      else
        return Bad();
      Apply();
      return true;
    }
    if (Is(cmd, "TRIGger:LEVel"))
    {
      int v;
      if (cmd.query)
      {
        Print("%d", Settings.Trig.nLevel);
        PrintEnd();
        return true;
      }
      if (!ArgInt(cmd, v) || v < 0 || v > 255)
        return Bad();
      Settings.Trig.nLevel = v;
      Apply();
      return true;
    }

    if (Is(cmd, "TIMebase:SCALe"))
    {
      const int count = CSettings::TimeBase::_ResolutionMax + 1;
      if (cmd.query)
      {
        PrintFloat(CSettings::TimeBase::pfValueResolution[Settings.Time.Resolution]);
        PrintEnd();
        return true;
      }
      float v;
      if (!ArgFloat(cmd, v) || v <= 0)
        return Bad();
      Settings.Time.Resolution = (CSettings::TimeBase::EResolution)
        Nearest(CSettings::TimeBase::pfValueResolution, count, v);
      Apply();
      return true;
    }

    if (Is(cmd, "CHANnel#:SCALe") || Is(cmd, "CHANnel#:COUPling") || Is(cmd, "CHANnel#:PROBe") ||
        Is(cmd, "CHANnel#:POSition") || Is(cmd, "CHANnel#:DISPlay"))
    {
      typedef CSettings::AnalogChannel A;
      A* ch = Channel(cmd.suffix);
      if (!ch)
      {
        REMOTE::Error(-114, "Header suffix out of range");
        return true;
      }
      float probe = A::pfValueProbe[ch->Probe];
      if (Is(cmd, "CHANnel#:SCALe"))
      {
        if (cmd.query)
        {
          PrintFloat(A::pfValueResolution[ch->Resolution] * probe);
          PrintEnd();
          return true;
        }
        float v;
        if (!ArgFloat(cmd, v) || v <= 0)
          return Bad();
        ch->Resolution = (A::eResolution)Nearest(A::pfValueResolution, A::_ResolutionMax + 1, v / probe);
      }
      else if (Is(cmd, "CHANnel#:COUPling"))
      {
        static const char* const names[] = {"AC", "DC", "GND"};
        if (cmd.query)
        {
          Print("%s", names[ch->Coupling]);
          PrintEnd();
          return true;
        }
        int i;
        for (i = 0; i < 3; i++)
          if (ArgWord(cmd, names[i]))
            break;
        if (i == 3)
          return Bad();
        ch->Coupling = (A::eCoupling)i;
      }
      else if (Is(cmd, "CHANnel#:PROBe"))
      {
        if (cmd.query)
        {
          Print("%d", (int)probe);
          PrintEnd();
          return true;
        }
        int v, i;
        if (!ArgInt(cmd, v))
          return Bad();
        for (i = 0; i <= A::_ProbeMax; i++)
          if ((int)A::pfValueProbe[i] == v)
            break;
        if (i > A::_ProbeMax)
          return Bad();
        ch->Probe = (A::eProbe)i;
      }
      else if (Is(cmd, "CHANnel#:POSition"))
      {
        if (cmd.query)
        {
          Print("%d", ch->u16Position);
          PrintEnd();
          return true;
        }
        int v;
        if (!ArgInt(cmd, v) || v < 0 || v > 255)
          return Bad();
        ch->u16Position = v;
      }
      else // DISPlay
      {
        if (cmd.query)
        {
          Print("%d", ch->Enabled == A::_YES ? 1 : 0);
          PrintEnd();
          return true;
        }
        bool on;
        if (!ArgBool(cmd, on))
          return Bad();
        ch->Enabled = on ? A::_YES : A::_NO;
      }
      Apply();
      return true;
    }

    if (Is(cmd, "ACQuire:COUNt") && cmd.query)
    {
      Print("%d", (int)Sampler::CopyCount);
      PrintEnd();
      return true;
    }

    if (Is(cmd, "WAVeform:SOURce"))
    {
      static const char* const names[] = {"ALL", "CHAN1", "CHAN2"};
      if (cmd.query)
      {
        Print("%s", names[gWaveSource]);
        PrintEnd();
        return true;
      }
      if (ArgWord(cmd, "ALL"))
        gWaveSource = WaveAll;
      else if (ArgWord(cmd, "CHANnel1"))
        gWaveSource = WaveCh1;
      else if (ArgWord(cmd, "CHANnel2"))
        gWaveSource = WaveCh2;
      else
        return Bad();
      return true;
    }
    if (Is(cmd, "WAVeform:POINts") && cmd.query)
    {
      Print("%d", Sampler::Samples);
      PrintEnd();
      return true;
    }
    if (Is(cmd, "WAVeform:PREamble") && cmd.query)
    {
      typedef CSettings::AnalogChannel A;
      Print("%d,", Sampler::Samples);
      PrintFloat(CSettings::TimeBase::pfValueResolution[Settings.Time.Resolution] / CWndGraph::BlkX);
      Print(",");
      PrintFloat(A::pfValueResolution[Settings.CH1.Resolution] * A::pfValueProbe[Settings.CH1.Probe]);
      Print(",");
      PrintFloat(A::pfValueResolution[Settings.CH2.Resolution] * A::pfValueProbe[Settings.CH2.Probe]);
      Print(",%d,%d,%d,%d", Settings.CH1.u16Position, Settings.CH2.u16Position, CountsPerDiv,
        Settings.Time.InvalidFirst);
      PrintEnd();
      return true;
    }
    if (Is(cmd, "WAVeform:DATA") && cmd.query)
    {
      SendWaveform();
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
    if (!REMOTE::HandleCommon(cmd, "Gabriel,DS203 miniosc,0,1.0", exit) && !Handle(cmd))
      REMOTE::Error(-113, "Undefined header");
    if (exit)
      return false;
  }
  return true;
}
#endif
