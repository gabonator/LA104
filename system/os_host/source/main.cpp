#include "source/bios/Bios.h"
#include "source/main/Execute.h"
#include "crc.h"
#include "tokenizer.h"
#include "source/bios/pipe.h"

int main()
{                   
  BIOS::SYS::Init();
  BIOS::FAT::Init();
#ifdef ENABLE_PIPE
  PIPE::Init(true);
  PIPE::TakeBootRequest();
#endif

  int len = (uint8_t*)&_addressRomEnd-(uint8_t*)&_addressRomBegin;
  uint32_t check = crc32b((uint8_t*)&_addressRomBegin, len);
  if (check != 0)
  {
      BIOS::DBG::Print("CRC error!");
      while (BIOS::KEY::GetKey() != BIOS::KEY::F1);
  }

#ifndef DISABLE_USB
  BIOS::USB::Enable();
  BIOS::USB::InitializeMass();
#endif

  BIOS::OS::SetArgument((char*)"");

  char shell[64] = "shell.elf";
  // TODO: read the keys directly!!
#ifdef LA104
  while (BIOS::KEY::GetKey() == BIOS::KEY::F3)
#endif
#ifdef DS213
  while (BIOS::KEY::GetKey() == BIOS::KEY::F4)
#endif
#if defined(DS203) || defined(DS203HD)
  while (BIOS::KEY::GetKey() == BIOS::KEY::F4)
#endif
  {
      BIOS::DBG::Print("Safe mode, press F1 to continue.\n");
      while (BIOS::KEY::GetKey() != BIOS::KEY::F1);
  }

  while (1)
  {
#ifdef ENABLE_PIPE
    // app started over USB disk pipe, PIPE.SYS may have been recreated
    PIPE::gExitRequest = false;
    if (PIPE::gRunRequest[0])
    {
      BIOS::OS::SetArgument(PIPE::gRunRequest);
      PIPE::gRunRequest[0] = 0;
    }
    PIPE::Init(false);
#endif
    if (strlen(BIOS::OS::GetArgument()) == 0)
      BIOS::OS::SetArgument(shell);

    uint32_t address = 0;
    char filename[64];
    {
      CTokenizer tok(BIOS::OS::GetArgument());
      tok.GetToken(filename, 63);

      uint8_t gFlashSharedBuffer[BIOS::MEMORY::SharedBufferSize]; 
      BIOS::MEMORY::SetSharedBuffer(gFlashSharedBuffer);

      uint8_t gFatSharedBuffer[BIOS::FAT::SharedBufferSize]; 
      BIOS::FAT::SetSharedBuffer(gFatSharedBuffer);


      if (!BIOS::OS::LoadExecutable(filename, address, false))
        address = 0;    

      BIOS::MEMORY::SetSharedBuffer(nullptr);
      BIOS::FAT::SetSharedBuffer(nullptr);
    }

    if (!address)
    {
      BIOS::DBG::Print("Press F1 to retry.\n");
      while (BIOS::KEY::GetKey() != BIOS::KEY::F1)
      {
#ifdef ENABLE_PIPE
        if (PIPE::gRunRequest[0])
          break; // new app requested over USB pipe
#endif
      }
      continue;
    }
                           
    // keep argument - for file viewer
    BIOS::OS::HasArgument();
#ifdef ENABLE_PIPE
    PIPE::gAppRunning = true;
#endif
    BIOS::SYS::Execute(address);
#ifdef ENABLE_PIPE
    PIPE::gAppRunning = false;
#endif

    if (BIOS::OS::HasArgument())
      strcpy(shell, filename);
    else
      BIOS::OS::SetArgument((char*)"");
  }

  return 0;
}

extern "C" 
{

void Halt()
{
  BIOS::DBG::Print("Application halted");
  while(1);
}

void _HandleAssertion(const char* file, int line, const char* cond)
{
  // prevent sprintf buffer overflow
  BIOS::DBG::Print("\n\nAssertion failed in ");
  BIOS::DBG::Print(file);
  BIOS::DBG::Print(" [%d]: ", line);
  BIOS::DBG::Print(cond);
  BIOS::DBG::Print("\n");
  Halt();
}

void NMIException(void)
{
  BIOS::DBG::Print("NMIException");    
  Halt();
}

void MemManageException(void)
{
  BIOS::DBG::Print("MemManageException\n");    
  Halt();
}

void BusFaultException(void)
{
  BIOS::DBG::Print("BusFaultException\n");    
  Halt();
}

void UsageFaultException(void)
{
  BIOS::DBG::Print("UsageFaultException\n");    
  Halt();
}

#include "crash.h"

}