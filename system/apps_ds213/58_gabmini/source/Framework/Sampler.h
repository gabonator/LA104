// Number of samples kept in RAM (override with -DSAMPLER_SAMPLES=n if an
// app layout has less RAM available)
#ifndef SAMPLER_SAMPLES
#define SAMPLER_SAMPLES BIOS::ADC::NumSamples
#endif

namespace Sampler
{
	const int Samples = SAMPLER_SAMPLES;
	extern uint32_t CopyCount;     // number of complete captures, for remote control
	void Copy();
	BIOS::ADC::TSample::SampleType& GetAt(int);
}
