#include <library.h>
#include <stdarg.h>
#include "remote.h"
#include "../../../apps_featured/69_webusbosc/source/v3/webusb/webusb.h"

// required by the webusb / opencm3 sources
extern "C" void dbg(const char*) {}
extern "C" void __yield() {}

namespace REMOTE
{
  usbd_device* gUsbDevice = nullptr;
  BIOS::OS::TInterruptHandler gOldHandler = nullptr;
  bool gActive = false;

  // receive buffer, filled from the USB interrupt
  char gRx[256];
  volatile int gRxLen = 0;
  bool gRxOverflow = false;
  char gLine[128];

  // transmit buffer, one USB packet
  uint8_t gTx[CDC_MAX_USB_PACKET_SIZE];
  int gTxLen = 0;
  bool gTxLastFull = false;
  bool gTxFailed = false;     // host does not read: drop the rest of the response

  int gErrorCode = 0;
  const char* gErrorText = "No error";

  void DisableIrq() { __asm volatile ("cpsid i" ::: "memory"); }
  void EnableIrq() { __asm volatile ("cpsie i" ::: "memory"); }

  bool Requested()
  {
    // argument is "<file.elf> [args]": remote mode unless a later token is
    // "noremote" ("remote" is accepted for compatibility)
    const char* p = BIOS::OS::GetArgument();
    while (*p && *p != ' ')
      p++;
    while (*p)
    {
      while (*p == ' ')
        p++;
      const char* word = p;
      while (*p && *p != ' ')
        p++;
      if (p - word == 8 && strncmp(word, "noremote", 8) == 0)
        return false;
    }
    return true;
  }

  void Receive(uint8_t* buf, int len)
  {
    for (int i = 0; i < len; i++)
    {
      if (gRxLen >= (int)sizeof(gRx))
      {
        gRxOverflow = true;
        return;
      }
      gRx[gRxLen++] = buf[i];
    }
  }

  void Start(const char* product)
  {
    if (gActive)
      return;
    usb_set_product(product);
    gOldHandler = BIOS::OS::GetInterruptVector(BIOS::OS::IUSB_LP_CAN_RX0_IRQ);
    BIOS::OS::SetInterruptVector(BIOS::OS::IUSB_LP_CAN_RX0_IRQ, []() {});
    gUsbDevice = usb_setup();
    cdc_set_receive_callback(Receive);
    BIOS::OS::SetInterruptVector(BIOS::OS::IUSB_LP_CAN_RX0_IRQ, []() {
      usbd_poll(gUsbDevice);
    });
    gActive = true;
  }

  char gRunAfter[32] = {0};

  const char* RunAfterExit()
  {
    return gRunAfter[0] ? gRunAfter : nullptr;
  }

  // Same layout as PIPE::RunAfterReset in os_host/source/bios/key.cpp:
  // BKP_DR10 = magic, BKP_DR11..DR26 = up to 31 characters, the firmware
  // (DS203HD with ENABLE_PIPE) starts this app after the restart.
  void StoreRunRequest(const char* name)
  {
    *(volatile uint32_t*)0x4002101C |= (1<<28) | (1<<27); // RCC_APB1ENR: PWREN, BKPEN
    *(volatile uint32_t*)0x40007000 |= 1<<8;             // PWR_CR: DBP
    volatile uint32_t* bkpName = (volatile uint32_t*)0x40006C40;
    for (int i = 0; i < 16; i++)
    {
      uint8_t lo = name[0] ? *name++ : 0;
      uint8_t hi = name[0] ? *name++ : 0;
      bkpName[i] = lo | (hi << 8);
    }
    *(volatile uint32_t*)0x40006C28 = 0xB0A7;            // BKP_DR10
  }

  void Stop(const char* runAfter)
  {
    if (!gActive)
      return;
    Flush();
    BIOS::SYS::DelayMs(50);   // let the host fetch the last packet
    BIOS::OS::SetInterruptVector(BIOS::OS::IUSB_LP_CAN_RX0_IRQ, gOldHandler);
    gActive = false;
    if (runAfter && runAfter[0])
      StoreRunRequest(runAfter);
    // The USB disk state of the SYS code is lost, restart to get it back;
    // the disconnect pulse makes the host drop the CDC device
    usb_force_reenumeration();
    *(volatile uint32_t*)0xE000ED0C = 0x05FA0004; // SCB->AIRCR = SYSRESETREQ
    while (1);
  }

  bool Active()
  {
    return gActive;
  }

  // ---- parsing ----

  char Upper(char c)
  {
    return (c >= 'a' && c <= 'z') ? c - 'a' + 'A' : c;
  }

  bool IsDigit(char c)
  {
    return c >= '0' && c <= '9';
  }

  // "USB" marker in the bottom right corner while remote mode is active,
  // redrawn periodically because the app repaints its windows
  void Indicator()
  {
    static uint32_t last = 0;
    uint32_t now = BIOS::SYS::GetTick();
    if (now - last < 1000)
      return;
    last = now;
    BIOS::LCD::Print(BIOS::LCD::Width - 3*8, BIOS::LCD::Height - 14, RGB565(ffffff), RGB565(b00000), "USB");
  }

  bool GetCommand(TCommand& cmd)
  {
    if (!gActive)
      return false;
    Indicator();

    int len = -1;
    DisableIrq();
    for (int i = 0; i < gRxLen; i++)
      if (gRx[i] == '\n')
      {
        len = i;
        break;
      }
    if (len < 0 && gRxLen >= (int)sizeof(gRx))
    {
      gRxLen = 0;  // line too long, drop it
      gRxOverflow = true;
    }
    if (len >= 0)
    {
      int copy = len < (int)sizeof(gLine) - 1 ? len : (int)sizeof(gLine) - 1;
      memcpy(gLine, gRx, copy);
      gLine[copy] = 0;
      memmove(gRx, gRx + len + 1, gRxLen - len - 1);
      gRxLen -= len + 1;
    }
    EnableIrq();

    if (gRxOverflow)
    {
      gRxOverflow = false;
      Error(-363, "Input buffer overrun");
    }
    if (len < 0)
      return false;

    gTxFailed = false;
    char* p = gLine;
    // strip CR and leading blanks / colon
    for (char* q = p; *q; q++)
      if (*q == '\r')
        *q = 0;
    while (*p == ' ' || *p == ':')
      p++;
    if (!*p)
      return false;

    cmd.header = p;
    cmd.query = false;
    cmd.suffix = 1;
    while (*p && *p != ' ')
    {
      if (*p == '?')
      {
        cmd.query = true;
        *p = 0;
      }
      *p = Upper(*p);
      p++;
    }
    if (*p)
      *p++ = 0;
    while (*p == ' ')
      p++;
    cmd.args = p;
    return true;
  }

  // Compares one node of input (upper case, length n) with a pattern node
  bool MatchNode(const char* in, int n, const char* pat, int m, int* suffix)
  {
    bool hasSuffix = m > 0 && pat[m-1] == '#';
    if (hasSuffix)
    {
      m--;
      int k = n;
      while (k > 0 && IsDigit(in[k-1]))
        k--;
      if (suffix)
      {
        if (k < n)
        {
          int v = 0;
          for (int i = k; i < n; i++)
            v = v * 10 + in[i] - '0';
          *suffix = v;
        } else
          *suffix = 1;
      }
      n = k;
    }
    // long form
    if (n == m)
    {
      bool ok = true;
      for (int i = 0; i < m && ok; i++)
        ok = in[i] == Upper(pat[i]);
      if (ok)
        return true;
    }
    // short form: upper case characters of the pattern
    int j = 0;
    for (int i = 0; i < m; i++)
    {
      char c = pat[i];
      if (c >= 'a' && c <= 'z')
        continue;
      if (j >= n || in[j] != c)
        return false;
      j++;
    }
    return j == n;
  }

  bool Is(TCommand& cmd, const char* pattern)
  {
    const char* in = cmd.header;
    const char* pat = pattern;
    int suffix = 1;
    while (true)
    {
      const char* inEnd = in;
      while (*inEnd && *inEnd != ':')
        inEnd++;
      const char* patEnd = pat;
      while (*patEnd && *patEnd != ':')
        patEnd++;
      if (!MatchNode(in, inEnd - in, pat, patEnd - pat, &suffix))
        return false;
      if (!*inEnd || !*patEnd)
      {
        if (*inEnd || *patEnd)
          return false;
        cmd.suffix = suffix;
        return true;
      }
      in = inEnd + 1;
      pat = patEnd + 1;
    }
  }

  char* NextWord(TCommand& cmd, int& len)
  {
    char* p = cmd.args;
    while (*p == ' ' || *p == ',')
      p++;
    char* word = p;
    while (*p && *p != ' ' && *p != ',')
    {
      *p = Upper(*p);
      p++;
    }
    len = p - word;
    return word;
  }

  bool ArgWord(TCommand& cmd, const char* pattern)
  {
    int len;
    char* word = NextWord(cmd, len);
    if (len == 0 || !MatchNode(word, len, pattern, strlen(pattern), nullptr))
      return false;
    cmd.args = word + len;
    return true;
  }

  bool ArgBool(TCommand& cmd, bool& value)
  {
    if (ArgWord(cmd, "ON") || ArgWord(cmd, "1"))
      value = true;
    else if (ArgWord(cmd, "OFF") || ArgWord(cmd, "0"))
      value = false;
    else
      return false;
    return true;
  }

  bool ArgKey(TCommand& cmd, int& key)
  {
    static const char* const names[] = {"LEFT", "RIGHT", "UP", "DOWN", "F1", "F2", "F3", "F4"};
    static const BIOS::KEY::EKey keys[] = {BIOS::KEY::Left, BIOS::KEY::Right, BIOS::KEY::Up,
      BIOS::KEY::Down, BIOS::KEY::F1, BIOS::KEY::F2, BIOS::KEY::F3, BIOS::KEY::F4};
    for (int i = 0; i < 8; i++)
      if (ArgWord(cmd, names[i]))
      {
        key = keys[i];
        return true;
      }
    return false;
  }

  char* ArgRest(TCommand& cmd)
  {
    char* p = cmd.args;
    while (*p == ' ')
      p++;
    char quote = (*p == '"' || *p == '\'') ? *p++ : 0;
    char* start = p;
    while (*p && *p != quote)
      p++;
    *p = 0;
    while (p > start && p[-1] == ' ')
      *--p = 0;
    cmd.args = p;
    return start;
  }

  bool ArgFloat(TCommand& cmd, float& value)
  {
    int len;
    char* p = NextWord(cmd, len);
    char* end = p + len;
    bool negative = false;
    if (p < end && (*p == '-' || *p == '+'))
      negative = *p++ == '-';
    float v = 0;
    int digits = 0;
    while (p < end && IsDigit(*p))
    {
      v = v * 10 + (*p++ - '0');
      digits++;
    }
    if (p < end && *p == '.')
    {
      p++;
      float f = 0.1f;
      while (p < end && IsDigit(*p))
      {
        v += (*p++ - '0') * f;
        f *= 0.1f;
        digits++;
      }
    }
    if (digits == 0)
      return false;
    if (p < end && *p == 'E')
    {
      p++;
      bool eneg = false;
      if (p < end && (*p == '-' || *p == '+'))
        eneg = *p++ == '-';
      int e = 0;
      if (p >= end || !IsDigit(*p))
        return false;
      while (p < end && IsDigit(*p))
      {
        e = e * 10 + (*p++ - '0');
        if (e > 40)
          return false;
      }
      while (e--)
        v = eneg ? v / 10 : v * 10;
    }
    if (p != end)
      return false;
    value = negative ? -v : v;
    cmd.args = end;
    return true;
  }

  bool ArgInt(TCommand& cmd, int& value)
  {
    float f;
    if (!ArgFloat(cmd, f))
      return false;
    value = (int)(f < 0 ? f - 0.5f : f + 0.5f);
    return true;
  }

  // ---- output ----

  bool WaitReady()
  {
    uint32_t start = BIOS::SYS::GetTick();
    while (!cdc_transmitReady())
      if (BIOS::SYS::GetTick() - start > 200)
        return false;
    return true;
  }

  void SendPacket(int len)
  {
    if (gTxFailed)
      return;
    if (!WaitReady() || !cdc_transmit(gTx, len))
    {
      gTxFailed = true;
      return;
    }
    gTxLastFull = len == CDC_MAX_USB_PACKET_SIZE;
  }

  void Write(const void* data, int len)
  {
    const uint8_t* p = (const uint8_t*)data;
    while (len--)
    {
      gTx[gTxLen++] = *p++;
      if (gTxLen == CDC_MAX_USB_PACKET_SIZE)
      {
        SendPacket(gTxLen);
        gTxLen = 0;
      }
    }
  }

  void Flush()
  {
    if (gTxLen > 0)
      SendPacket(gTxLen);
    else if (gTxLastFull)
      SendPacket(0);  // zero length packet ends the transfer
    gTxLen = 0;
    gTxLastFull = false;
  }

  void Print(const char* format, ...)
  {
    char buf[96];
    va_list args;
    va_start(args, format);
    vsprintf(buf, format, args);
    va_end(args);
    _ASSERT(strlen(buf) < sizeof(buf));
    Write(buf, strlen(buf));
  }

  void PrintFloat(float value)
  {
    // 6 significant digits, scientific notation: -1.23456E-03
    if (value == 0)
    {
      Print("0");
      return;
    }
    if (value < 0)
    {
      Print("-");
      value = -value;
    }
    int exp = 0;
    while (value >= 10.0f)
    {
      value /= 10.0f;
      exp++;
    }
    while (value < 1.0f)
    {
      value *= 10.0f;
      exp--;
    }
    int mant = (int)(value * 100000.0f + 0.5f);
    if (mant >= 1000000)
    {
      mant /= 10;
      exp++;
    }
    Print("%d.%05dE%c%02d", mant / 100000, mant % 100000, exp < 0 ? '-' : '+', exp < 0 ? -exp : exp);
  }

  void PrintEnd()
  {
    Write("\n", 1);
    Flush();
  }

  void BlockHeader(int len)
  {
    char digits[12];
    sprintf(digits, "%d", len);
    Print("#%d%s", (int)strlen(digits), digits);
  }

  void Error(int code, const char* text)
  {
    if (gErrorCode == 0)   // keep the first error
    {
      gErrorCode = code;
      gErrorText = text;
    }
  }

  void ReportError()
  {
    Print("%d,\"%s\"", gErrorCode, gErrorText);
    PrintEnd();
    gErrorCode = 0;
    gErrorText = "No error";
  }

  bool HandleCommon(TCommand& cmd, const char* idn, bool& exit)
  {
    if (strcmp(cmd.header, "*IDN") == 0 && cmd.query)
    {
      Print("%s", idn);
      PrintEnd();
      return true;
    }
    if (strcmp(cmd.header, "*OPC") == 0 && cmd.query)
    {
      Print("1");
      PrintEnd();
      return true;
    }
    if (strcmp(cmd.header, "*RST") == 0 || strcmp(cmd.header, "*CLS") == 0)
    {
      gErrorCode = 0;
      gErrorText = "No error";
      return true;
    }
    if (Is(cmd, "SYSTem:ERRor") && cmd.query)
    {
      ReportError();
      return true;
    }
    if (Is(cmd, "SYSTem:EXIT") && !cmd.query)
    {
      exit = true;
      return true;
    }
    if (Is(cmd, "SYSTem:RUN") && !cmd.query)
    {
      char* app = ArgRest(cmd);
      if (!*app || strlen(app) >= sizeof(gRunAfter))
      {
        Error(-224, "Illegal parameter value");
        return true;
      }
      strcpy(gRunAfter, app);
      exit = true;
      return true;
    }
    return false;
  }
}
