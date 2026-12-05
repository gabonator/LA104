#include <library.h>
#include "Sampler.h"

namespace Sampler
{
	BIOS::ADC::TSample::SampleType memory[Samples];
	uint32_t CopyCount = 0;
	
	void Copy()
	{
//		BIOS::ADC::Restart(); //TODO: order?
		for (int i=0; i<Samples; i++)
		{
			memory[i] = BIOS::ADC::Get();
		}

	}
	
  BIOS::ADC::TSample::SampleType& GetAt(int i)
  {
    return memory[i % Samples];
  }
}
