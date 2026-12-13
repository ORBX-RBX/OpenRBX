#include "renderlib/Profiler.h"

#include <SDL3/SDL_cpuinfo.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>
#include <cpuinfo.h>
#include <cstdint>
#include <string>

#if CPUINFO_ARCH_X86 || CPUINFO_ARCH_X86_64
#ifdef _MSC_VER
#include <intrin.h>
#else
#include <cpuid.h>
#include <x86intrin.h>
#endif
#endif

namespace RBX::Render {

static int getCPUSpeed();
static std::string getCPUMake();
static std::string getMaxRes();
static int getRam();

std::optional<Gpu::Adapter> SpecData::adapter;

#if CPUINFO_ARCH_X86 || CPUINFO_ARCH_X86_64

using DelayFunction = void (*)(unsigned int uiParameter);

static void cpuid(unsigned int leaf, unsigned int registers[4])
{
#ifdef _MSC_VER
	__cpuid(reinterpret_cast<int*>(registers), (int) leaf);
#else
	__cpuid(leaf, registers[0], registers[1], registers[2], registers[3]);
#endif
}

static std::int64_t GetCyclesDifference(DelayFunction DelayFunction, unsigned int uiParameter)
{
	std::uint64_t t0 = __rdtsc();
	DelayFunction(uiParameter);
	return (std::int64_t) (__rdtsc() - t0);
}

static void Delay(unsigned int time)
{
	std::uint64_t ticks = (SDL_GetPerformanceFrequency() / 1000) * time;
	std::uint64_t StartCounter = SDL_GetPerformanceCounter();
	std::uint64_t EndCounter;

	do {
		EndCounter = SDL_GetPerformanceCounter();
	} while ((EndCounter - StartCounter) < ticks);
}

static void DelayOverhead(unsigned int time)
{
	std::uint64_t ticks = (SDL_GetPerformanceFrequency() / 1000) * time;
	std::uint64_t StartCounter = SDL_GetPerformanceCounter();
	std::uint64_t EndCounter;

	do {
		EndCounter = SDL_GetPerformanceCounter();
	} while ((EndCounter - StartCounter) == ticks);
}

static std::string getCPUMake()
{
	unsigned int registers[4];
	cpuid(0x80000000, registers);

	if (registers[0] >= 0x80000004) {
		unsigned int brand[13] = {};

		for (unsigned int i = 0; i < 3; i++) {
			cpuid(0x80000002 + i, brand + 4 * i);
		}

		const char* cpu_name = reinterpret_cast<const char*>(brand);

		if (cpu_name[0]) {
			return cpu_name;
		}
	}

	return "Could not determine CPU name";
}

static int measureCPUSpeed()
{
	std::int64_t total = 0;
	std::int64_t overhead = 0;

	for (int i = 0; i < 2; i++) {
		total += GetCyclesDifference(Delay, 50);
		overhead += GetCyclesDifference(DelayOverhead, 50);
	}

	total = (total - overhead) / 2;
	total = total / 50;
	total = total / 1000;

	if (total < 100 || total > 50000) {
		total = 1400;
	}

	return (int) total;
}

#else

static std::string getCPUMake()
{
	if (cpuinfo_initialize()) {
		const cpuinfo_package* package = cpuinfo_get_package(0);

		if (package && package->name[0]) {
			return package->name;
		}
	}

	return "Could not determine CPU name";
}

static int measureCPUSpeed()
{
	if (cpuinfo_initialize()) {
		const cpuinfo_core* core = cpuinfo_get_core(0);

		if (core) {
			int speed = (int) (core->frequency / 1000000);

			if (speed > 300) {
				return speed;
			}
		}
	}

	return 1400;
}

#endif

static int getCPUSpeed()
{
	static const int speed = measureCPUSpeed();
	return speed;
}

static std::string getMaxRes()
{
	const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());

	if (!mode) {
		return "0x0";
	}

	std::string w = std::to_string(mode->w);
	std::string h = std::to_string(mode->h);

	return w + "x" + h;
}

static int getRam()
{
	return SDL_GetSystemRAM();
}

SpecData::SpecData()
	: shaderModel(adapter ? 2.0f : 0.0f), videoMemory(adapter ? (int) (adapter->videoMemory / (1024 * 1024)) : 0),
	  CPUSpeed(getCPUSpeed()), glVendor(adapter ? adapter->vendor : "?"), gfxcard(adapter ? adapter->renderer : "?"),
	  cpu(getCPUMake()), ram(getRam()), resolution(getMaxRes())
{
}

} // namespace RBX::Render
