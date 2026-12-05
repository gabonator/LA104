#include <library.h>
#include "../../os_host/source/framework/BufferedIo.h"

using namespace BIOS;

uint8_t gFatSharedBuffer[BIOS::FAT::SharedBufferSize];
CBufferedWriter mWriter;

void Window(const CRect& rcRect, uint16_t clr)
{
  CRect rcClient = rcRect;
  BIOS::LCD::RoundRect(rcClient, RGB565(000000));
  rcClient.Deflate(2, 2, 2, 2);
  BIOS::LCD::RoundRect(rcClient, clr);
  rcClient.Deflate(2, 14, 2, 2);
  BIOS::LCD::RoundRect(rcClient, RGB565(404040));
}

void WindowClear(const CRect& rcRect)
{
  CRect rcClient = rcRect;
  rcClient.Deflate(2, 2, 2, 2);
  rcClient.Deflate(2, 14, 2, 2);
  BIOS::LCD::RoundRect(rcClient, RGB565(404040));
}

// --- MCU information read directly from STM32F1 registers ---
struct TChipInfo
{
  int flashKb;
  int ramKb;
  const char* density;
  uint32_t idcode;    // DBGMCU_IDCODE, often 0 when no debugger attached (errata)
  uint32_t cpuid;
  uint32_t uid[3];
  int clockMhz;
  const char* clockSource;
  uint32_t stack;
};

TChipInfo GetChipInfo()
{
  TChipInfo info;
  info.flashKb = *(volatile uint16_t*)0x1FFFF7E0;
  info.idcode = *(volatile uint32_t*)0xE0042000;
  info.cpuid = *(volatile uint32_t*)0xE000ED00;
  for (int i=0; i<3; i++)
    info.uid[i] = ((volatile uint32_t*)0x1FFFF7E8)[i];

  // STM32F103 RAM size follows from flash size (RM0008)
  int f = info.flashKb;
  info.ramKb = f <= 16 ? 6 : f <= 32 ? 10 : f <= 128 ? 20 : f <= 256 ? 48 : f <= 512 ? 64 : 96;

  switch (info.idcode & 0xfff)
  {
    case 0x412: info.density = "LD"; break;
    case 0x410: info.density = "MD"; break;
    case 0x414: info.density = "HD"; break;
    case 0x430: info.density = "XL"; break;
    case 0x418: info.density = "CL"; break;
    default:
      info.density = f <= 32 ? "LD" : f <= 128 ? "MD" : f <= 512 ? "HD" : "XL";
  }

  // SYSCLK from RCC_CFGR, assumes 8 MHz crystal
  uint32_t cfgr = *(volatile uint32_t*)0x40021004;
  int hse = 8;
  switch ((cfgr >> 2) & 3)
  {
    case 0: info.clockMhz = 8; info.clockSource = "HSI"; break;
    case 1: info.clockMhz = hse; info.clockSource = "HSE"; break;
    default:
    {
      int mul = ((cfgr >> 18) & 15) + 2;
      if (mul > 16) mul = 16;
      int src = (cfgr & (1<<16)) ? ((cfgr & (1<<17)) ? hse/2 : hse) : 4;
      info.clockMhz = src * mul;
      info.clockSource = (cfgr & (1<<16)) ? "PLL/HSE" : "PLL/HSI";
    }
  }

  uint32_t sp;
  __asm volatile("mov %0, sp" : "=r"(sp));
  info.stack = sp;
  return info;
}

const char* StackLayout(uint32_t sp)
{
  // DS203HD firmware moves its stack to the top 16 kB of a 64 kB part
  return sp >= 0x2000C000 ? "top 16k" : "std";
}

void RedrawPage(const CRect& rcMain, int page)
{
  CPoint cpDraw(rcMain.left + 8, rcMain.top + 16 + 2);
  CPoint cpHeading(rcMain.left +  8, rcMain.top + 2);
  constexpr int Line = 14;

  auto PrintHeading = [&](bool selected, const char* format, ...)
  {
    char buf[64];
    
    va_list args;    
    va_start( args, format );
    vsprintf( buf, format, args );
    va_end(args);

    if (selected)
      cpHeading.x += BIOS::LCD::Print(cpHeading.x, cpHeading.y, RGB565(ffffff), RGB565(2fafff), buf);
    else
      cpHeading.x += BIOS::LCD::Print(cpHeading.x, cpHeading.y, RGB565(002040), RGB565(0080d0), buf);
  };

  auto PrintLine = [&](const char* key, const char* format, ...)
  {
    char buf[64];
    
    va_list args;    
    va_start( args, format );
    vsprintf( buf, format, args );
    va_end(args);

    if (strlen(key) + strlen(buf)+1 > 27)
      strcpy(&buf[27-strlen(key)-1-3], "...");

    CPoint cpLine = cpDraw;
    cpLine.x += 8 + BIOS::LCD::Print(cpLine.x, cpLine.y, RGB565(b0b0b0), RGBTRANS, key);
    cpLine.x += BIOS::LCD::Print(cpLine.x, cpLine.y, RGB565(ffffff), RGBTRANS, buf);
    cpDraw.y += Line;
  };

  auto FormatLicenseValid = [](int i)
  {
    switch (i)
    {
      case 0: return "Invalid";
      case 1: return "Ok!";
      default: return "Unknown";
    }
  };

  PrintHeading(false, "%s", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::DeviceType));
  PrintHeading(page == 0, " HW ");
  PrintHeading(page == 1, " SW ");
  PrintHeading(page == 2, " LIC ");
  PrintHeading(page == 3, " CPU ");
//  PrintHeading(page == 3, " HASH ");

  switch (page)
  {
    case 0:
      PrintLine("DFU version:", "%s", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::VersionDfu));
      PrintLine("Hardware version:", "%s", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::VersionHardware));
      PrintLine("System version:", "%s", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::VersionSystem));
      PrintLine("FPGA version:", "%s", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::VersionFpga));
//      PrintLine("Serial number:", "%s", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::SerialNumber));
      PrintLine("Display:", "%s (%dx%d)", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::DisplayType), 
        BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::ScreenWidth),
        BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::ScreenHeight));
      PrintLine("Disk:", "%s (%dkB)", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::DiskType), 
        BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::DiskSectorSize)*
        BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::DiskSectorCount)/1024);
    break;
    case 1:
      PrintLine("BIOS version:", "%04x", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::BiosVersion));
      PrintLine("OS checksum:", "%08x", *(uint32_t*)BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::FirmwareChecksum));
      PrintLine("Build rev:", "%s", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::BuildRevision));
      PrintLine("Build date:", "%s", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::BuildDate));
      PrintLine("Build user:", "%s", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::BuildUser));
      PrintLine("Build system:", "%s", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::BuildSystem));
    break;
    case 2:
      PrintLine("Serial number:", "%08x", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::SerialNumber));
      PrintLine("License number:", "%08x", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::LicenseNumber));
      PrintLine("License validity:", FormatLicenseValid(BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::LicenseValid)));
    break;
    case 3:
    {
      TChipInfo chip = GetChipInfo();
      PrintLine("Chip:", "STM32F103 %s", chip.density);
      if (chip.idcode)
        PrintLine("Core:", "M3 r%dp%d, ID %03x/%04x", (int)(chip.cpuid >> 20) & 15, (int)chip.cpuid & 15,
          (int)(chip.idcode & 0xfff), (int)(chip.idcode >> 16));
      else
        PrintLine("Core:", "M3 r%dp%d, ID n/a", (int)(chip.cpuid >> 20) & 15, (int)chip.cpuid & 15);
      PrintLine("Flash/RAM:", "%dkB / %dkB", chip.flashKb, chip.ramKb);
      PrintLine("Clock:", "%d MHz %s", chip.clockMhz, chip.clockSource);
      PrintLine("Stack:", "%08x %s", chip.stack, StackLayout(chip.stack));
      PrintLine("UID:", "%08x %08x", chip.uid[2], chip.uid[1]);
      PrintLine("", "    %08x", chip.uid[0]);
    }
    break;
/*
    case 3:
      InitHw();
      PrintLine("App1Base:", "%08x", Hw.App1Base);
      PrintLine("App2Base:", "%08x", Hw.App2Base);
      PrintLine("FpgaBase:", "%08x", Hw.FpgaBase);
      PrintLine("LogoBase:", "%08x", Hw.LogoBase);
      PrintLine("MaxLimit:", "%08x", Hw.MaxLimit);
    break;
*/
  }
}

void DumpAll()
{
  _ASSERT(sizeof(gFatSharedBuffer) >= BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::DiskSectorSize));
  BIOS::FAT::SetSharedBuffer(gFatSharedBuffer);
  mWriter.Open((char*)"devinfo.txt");

  auto PrintLine = [&](const char* key, const char* format, ...)
  {
    char buf[64];
    
    va_list args;    
    va_start( args, format );
    vsprintf( buf, format, args );
    va_end(args);

    mWriter << key << " " << buf << "\r\n";
  };

  auto PrintSection = [](const char* section)
  {
    mWriter << section << "\n";
    mWriter << "==============" << "\r\n";
  };

  auto PrintEndSection = []()
  {
    mWriter << "\r\n";
  };

  PrintSection("Hardware");
  PrintLine("DFU version:", "%s", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::VersionDfu));
  PrintLine("Hardware version:", "%s", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::VersionHardware));
  PrintLine("System version:", "%s", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::VersionSystem));
  PrintLine("FPGA version:", "%s", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::VersionFpga));
  PrintLine("Display:", "%s (%dx%d)", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::DisplayType), 
    BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::ScreenWidth),
    BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::ScreenHeight));
  PrintLine("Disk:", "%s (%dkB)", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::DiskType), 
    BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::DiskSectorSize)*
    BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::DiskSectorCount)/1024);
  PrintEndSection();

  PrintSection("Software");
  PrintLine("BIOS version:", "%04x", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::BiosVersion));
  PrintLine("BIOS checksum:", "%08x", *(uint32_t*)BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::FirmwareChecksum));
  PrintLine("Build rev:", "%s", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::BuildRevision));
  PrintLine("Build date:", "%s", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::BuildDate));
  PrintLine("Build user:", "%s", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::BuildUser));
  PrintLine("Build system:", "%s", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::BuildSystem));
  PrintEndSection();

  PrintSection("License");
  PrintLine("Serial number:", "%08x", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::SerialNumber));
  PrintLine("License number:", "%08x", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::LicenseNumber));
  PrintLine("License valid:", "%d", BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::LicenseValid));
  PrintEndSection();

  PrintSection("CPU");
  {
    TChipInfo chip = GetChipInfo();
    PrintLine("Chip:", "STM32F103 %s density", chip.density);
    PrintLine("CPUID:", "%08x", chip.cpuid);
    PrintLine("DBGMCU IDCODE:", "%08x", chip.idcode);
    PrintLine("Flash:", "%d kB", chip.flashKb);
    PrintLine("RAM:", "%d kB", chip.ramKb);
    PrintLine("Clock:", "%d MHz (%s)", chip.clockMhz, chip.clockSource);
    PrintLine("Stack pointer:", "%08x (%s)", chip.stack, StackLayout(chip.stack));
    PrintLine("Unique ID:", "%08x%08x%08x", chip.uid[2], chip.uid[1], chip.uid[0]);
  }
  PrintEndSection();

  mWriter.Close();
  BIOS::FAT::SetSharedBuffer(nullptr);
}

#ifdef _ARM
__attribute__((__section__(".entry")))
#endif
int _main(void)
{
    constexpr int Width = 228;
    constexpr int Height = 120;
    int screenWidth = BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::ScreenWidth);
    int screenHeight = BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::ScreenHeight);

    CRect rcMain(screenWidth/2 - Width/2, screenHeight/2 - Height/2, screenWidth/2 + Width/2, screenHeight/2 + Height/2);
    Window(rcMain, RGB565(0080d0));

    if (BIOS::SYS::GetAttribute(BIOS::SYS::EAttribute::BiosVersion) < 0x0107)
    {
      BIOS::DBG::Print("Wrong bios version.\n");
      BIOS::SYS::DelayMs(1000);
      return 0;
    }

    int page = 0;
    RedrawPage(rcMain, page);

    DumpAll();

    BIOS::KEY::EKey key;
    while ((key = KEY::GetKey()) != KEY::EKey::Escape)
    {
      if (key == KEY::Left && page > 0)
      {
        page--;
        WindowClear(rcMain);
        RedrawPage(rcMain, page);
      }
      if (key == KEY::Right && page < 3)
      {
        page++;
        WindowClear(rcMain);
        RedrawPage(rcMain, page);
      }
    }
    return 0;
}

void _HandleAssertion(const char* file, int line, const char* cond)
{
    BIOS::DBG::Print("Assertion failed! in %s [%d]: ", file, line);
    BIOS::DBG::Print("%s\n", cond);
    while (1);
}
