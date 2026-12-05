#include "Bios.h"
#include "imports.h"
#include "pipe.h"

#ifdef ENABLE_PIPE
namespace BIOS { namespace FAT { uint32_t GetFileAddress(const char* strName); } }

namespace PIPE
{
  char gRunRequest[32] = {0};
  bool gExitRequest = false;
  bool gAppRunning = false;
  BIOS::KEY::EKey gInjectKey = BIOS::KEY::None;
  uint32_t gAddress = 0;
  uint32_t gLastSequence = 0;
  uint32_t gLastPoll = 0;
  uint32_t gExitStart = 0;
  uint32_t gLastEscape = 0;

  void Reset();

  // Reads command line, returns pointer after "PIPE " or nullptr.
  // The flash may be read while the native USB code programs the same
  // sector: accept only a complete printable line seen twice the same.
  char* Read(char* buf)
  {
    char check[64];
    ExtFlashDataRd((uint8_t*)buf, gAddress, 63);
    ExtFlashDataRd((uint8_t*)check, gAddress, 63);
    if (memcmp(buf, check, 63) != 0 || strncmp(buf, "PIPE ", 5) != 0)
      return nullptr;
    for (int i = 5; i < 63; i++)
    {
      if (buf[i] == '\n')
      {
        buf[i] = 0;
        return buf + 5;
      }
      if (buf[i] < ' ' || buf[i] > '~')
        return nullptr;
    }
    return nullptr;
  }

  uint32_t TakeNumber(char*& p)
  {
    uint32_t n = 0;
    while (*p >= '0' && *p <= '9')
      n = n * 10 + (*p++ - '0');
    return n;
  }

  char* TakeWord(char*& p)
  {
    while (*p == ' ')
      p++;
    char* word = p;
    while (*p > ' ')
      p++;
    if (*p)
      *p++ = 0;
    return word;
  }

  void Init(bool boot)
  {
    uint32_t address = BIOS::FAT::GetFileAddress("PIPE.SYS");
    // at boot or for a newly created file: ignore the command stored there
    bool resetSequence = boot || address != gAddress;
    gAddress = address;
    gInjectKey = BIOS::KEY::None;
    char buf[64];
    char* p;
    if (resetSequence && gAddress && (p = Read(buf)))
      gLastSequence = TakeNumber(p);
  }

  void Poll()
  {
    if (!gAddress)
      return;
    uint32_t now = BIOS::SYS::GetTick();
    if (now - gLastPoll < 500)
      return;
    gLastPoll = now;

    char buf[64];
    char* p = Read(buf);
    if (!p)
      return;
    uint32_t sequence = TakeNumber(p);
    if (sequence == gLastSequence)
      return;
    gLastSequence = sequence;

    char* command = TakeWord(p);
    while (*p == ' ')
      p++;
    char* argument = p;   // rest of line: "<file.elf> [app arguments]"

    if (strcmp(command, "run") == 0 && *argument)
    {
      strncpy(gRunRequest, argument, sizeof(gRunRequest)-1);
      gExitRequest = true;
      gExitStart = now;
      gLastEscape = now - 1000;
    }
    else if (strcmp(command, "key") == 0)
    {
      argument = TakeWord(argument);
      static const char* names[] = {"down", "up", "left", "right", "f1", "f2", "f3", "f4"};
      for (int i = 0; i < 8; i++)
        if (strcmp(argument, names[i]) == 0)
          gInjectKey = (BIOS::KEY::EKey)(BIOS::KEY::Down + i);
    }
    else if (strcmp(command, "reset") == 0)
    {
      Reset();
    }
  }

  // Backup registers survive a system reset: BKP_DR10 holds a magic value,
  // BKP_DR11..DR26 (high density devices) up to 31 characters of gRunRequest.
  volatile uint32_t* const kBkp = (volatile uint32_t*)0x40006C00;
  volatile uint32_t* const kBkpName = (volatile uint32_t*)0x40006C40;
  const uint32_t kBkpMagic = 0xB0A7;

  void BackupAccess()
  {
    *(volatile uint32_t*)0x4002101C |= (1<<28) | (1<<27); // RCC_APB1ENR: PWREN, BKPEN
    *(volatile uint32_t*)0x40007000 |= 1<<8;             // PWR_CR: DBP
  }

  void Reset()
  {
    *(volatile uint32_t*)0xE000ED0C = 0x05FA0004; // SCB->AIRCR = SYSRESETREQ
    while (1);
  }

  void RunAfterReset(const char* name)
  {
    BackupAccess();
    for (int i = 0; i < 16; i++)
    {
      uint8_t lo = name[0] ? *name++ : 0;
      uint8_t hi = name[0] ? *name++ : 0;
      kBkpName[i] = lo | (hi << 8);
    }
    kBkp[10] = kBkpMagic;
    Reset();
  }

  void TakeBootRequest()
  {
    BackupAccess();
    if ((kBkp[10] & 0xffff) != kBkpMagic)
      return;
    kBkp[10] = 0;
    for (int i = 0; i < 16; i++)
    {
      gRunRequest[i*2] = kBkpName[i] & 0xff;
      gRunRequest[i*2+1] = (kBkpName[i] >> 8) & 0xff;
    }
    gRunRequest[sizeof(gRunRequest)-1] = 0;
  }
}
#endif

#if defined(DS203) || defined(DS203HD)
extern uint32_t gKeyMask;
#endif

namespace BIOS {
  namespace KEY {

#if defined(DS203) || defined(DS203HD)
    class CKeyProcessor
    {
    	char keys{0};
    	int32_t last;
    	int delay{301};

    public:
    	CKeyProcessor()
    	{
    		last = BIOS::SYS::GetTick();
    	}
    	void operator <<(const char& in)
    	{
    		if (keys == 0)
    			delay = 301;
    		keys = in;
    	}
    	void operator >>(char& out)
    	{
    		int32_t now = BIOS::SYS::GetTick();
    		if (now-last > delay && keys)
    		{
    			out = keys;
    			last = now;
    			if ( delay == 301 )
    				delay = 300;
    			else if ( delay == 300 )
    				delay = 100;
    			else if (delay > 10)
    				delay -= 10;
    		}
    		else
    			out = 0;
    	}
    };
/*
    class CKeyProcessor
    {
    	char keys{0};

    public:
    	void operator <<(const char& in)
    	{
    	  keys = in;
    	}
    	void operator >>(char& out)
        {
          out = keys;
        }
    };
*/
    CKeyProcessor processor;
#endif

    EKey GetKey() 
    {
#ifdef ENABLE_PIPE
      PIPE::Poll();
      if (PIPE::gExitRequest && PIPE::gAppRunning)
      {
        // Escape pulses every 300 ms, other keys still work; restart after 3 s
        uint32_t now = BIOS::SYS::GetTick();
        if (now - PIPE::gExitStart > 3000)
        {
          // app ignores Escape: restart the device and run the app at boot
          PIPE::RunAfterReset(PIPE::gRunRequest);
        } else if (now - PIPE::gLastEscape >= 300)
        {
          PIPE::gLastEscape = now;
          return Escape;
        }
      }
      if (PIPE::gInjectKey != None)
      {
        EKey key = PIPE::gInjectKey;
        PIPE::gInjectKey = None;
        return key;
      }
#endif
#if defined(DS203) || defined(DS203HD)
      char lastChar = 0;
      if (gKeyMask & KeyUp)
        lastChar = '>';
      if (gKeyMask & KeyDown)
        lastChar = '<';
      if (gKeyMask & KeyRight)
        lastChar = '+';
      if (gKeyMask & KeyLeft)
        lastChar = '-';
      if (gKeyMask & KeyF1)
        lastChar = '1';
      if (gKeyMask & KeyF2)
        lastChar = '2';
      if (gKeyMask & KeyF3)
        lastChar = '3';
      if (gKeyMask & KeyF4)
        lastChar = '4';

      processor << lastChar;

      char c;
      processor >> c;
#else
      char c = GetLastChar();
#endif

      if (!c)
        return None;

      switch (c)
      {
        case '+': return Right;
        case '-': return Left;
        case '<': return Up;
        case '>': return Down;
        case '1': return F1;
        case '2': return F2;
        case '3': return F3;
        case '4': return F4;
        default: return None;
      }
    }
  }
}
