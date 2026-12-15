#include "util/WorkerPool.h"

#include <algorithm>
#include <bit>
#include <chrono>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <sched.h>
#endif

#if defined(_M_X64) || defined(__x86_64__)
#include <immintrin.h>
#endif

namespace RBX {

static void spinPause()
{
#if defined(_M_X64) || defined(__x86_64__)
	_mm_pause();
#elif defined(__aarch64__)
	__asm__ __volatile__("yield");
#endif
}

static int availableProcessors()
{
#ifdef _WIN32
	DWORD_PTR processMask;
	DWORD_PTR systemMask;

	if (GetProcessAffinityMask(GetCurrentProcess(), &processMask, &systemMask)) {
		return std::popcount(processMask);
	}
#elif !defined(__EMSCRIPTEN__)
	cpu_set_t set;

	if (sched_getaffinity(0, sizeof(set), &set) == 0) {
		return CPU_COUNT(&set);
	}
#endif

	return (int) std::thread::hardware_concurrency();
}

WorkerPool& WorkerPool::singleton()
{
	static WorkerPool pool;

	return pool;
}

WorkerPool::WorkerPool()
	: blockCapacity(0), sequence(0), generation(0), active(0), busy(false), quit(false), task(nullptr),
	  context(nullptr), count(0), blockSize(1), numBlocks(0)
{
	int numWorkers = std::clamp(availableProcessors() / 2, 1, 8) - 1;

	for (int i = 0; i < numWorkers; ++i) {
		workers.emplace_back([this, i] { run(i + 1); });
	}
}

WorkerPool::~WorkerPool()
{
	quit = true;

	generation.fetch_add(1, std::memory_order_release);
	generation.notify_all();

	for (std::thread& worker : workers) {
		worker.join();
	}
}

void WorkerPool::work(int index)
{
	int block = (int) ((long long) numBlocks * index / getNumThreads());

	for (int i = 0; i < numBlocks; ++i) {
		unsigned long long claim = blockClaims[block].load(std::memory_order_relaxed);

		if (claim != sequence &&
			blockClaims[block].compare_exchange_strong(claim, sequence, std::memory_order_relaxed)) {
			int begin = block * blockSize;

			task(context, begin, std::min(count, begin + blockSize));
		}

		if (++block == numBlocks) {
			block = 0;
		}
	}
}

void WorkerPool::run(int index)
{
	unsigned int seen = 0;

	for (;;) {
		std::chrono::steady_clock::time_point idle = std::chrono::steady_clock::now();
		unsigned int current;
		int spins = 0;

		while ((current = generation.load(std::memory_order_acquire)) == seen) {
			spinPause();

			if (++spins == 256) {
				spins = 0;

				if (std::chrono::steady_clock::now() - idle > std::chrono::milliseconds(1)) {
					generation.wait(seen, std::memory_order_acquire);
				}
			}
		}

		seen = current;

		if (quit) {
			return;
		}

		work(index);

		active.fetch_sub(1, std::memory_order_release);
	}
}

void WorkerPool::parallelFor(int _count, int _blockSize, Task _task, void* _context)
{
	if (workers.empty() || _count <= _blockSize || busy.exchange(true, std::memory_order_acquire)) {
		if (_count > 0) {
			_task(_context, 0, _count);
		}

		return;
	}

	task = _task;
	context = _context;
	count = _count;
	blockSize = _blockSize;
	numBlocks = (_count + _blockSize - 1) / _blockSize;

	if (numBlocks > blockCapacity) {
		blockClaims = std::make_unique<std::atomic<unsigned long long>[]>(numBlocks);
		blockCapacity = numBlocks;

		for (int i = 0; i < numBlocks; ++i) {
			blockClaims[i].store(sequence, std::memory_order_relaxed);
		}
	}

	++sequence;

	active.store((int) workers.size(), std::memory_order_relaxed);

	generation.fetch_add(1, std::memory_order_release);
	generation.notify_all();

	work(0);

	int spins = 0;

	while (active.load(std::memory_order_acquire) != 0) {
		if (++spins < 8192) {
			spinPause();
		}
		else {
			std::this_thread::yield();
		}
	}

	busy.store(false, std::memory_order_release);
}

} // namespace RBX
