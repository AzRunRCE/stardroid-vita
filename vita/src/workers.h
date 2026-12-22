#pragma once
// Splits a loop over the three CPU cores an application may use on the Vita. On a PC
// (tests) the same code runs on plain threads.
#include <atomic>
#include <exception>
#include <stdexcept>
#ifdef __vita__
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr.h>
#else
#include <condition_variable>
#include <mutex>
#include <thread>
#endif

namespace vita_fast {

class Semaphore {
#ifdef __vita__
	SceUID id = sceKernelCreateSema("StarDroidWorkers", 0, 0, 64, nullptr);
public:
	void post(int count) { sceKernelSignalSema(id, count); }
	void wait() { sceKernelWaitSema(id, 1, nullptr); }
#else
	std::mutex mutex;
	std::condition_variable condition;
	int value = 0;
public:
	void post(int count) {
		{ std::lock_guard<std::mutex> lock(mutex); value += count; }
		condition.notify_all();
	}
	void wait() {
		std::unique_lock<std::mutex> lock(mutex);
		condition.wait(lock, [this] { return value > 0; });
		--value;
	}
#endif
};

class Workers {
	static constexpr int kHelpers = 2;  // plus the calling thread
	Semaphore start, done;
	int helpers = 0;
	std::atomic<int> next{0};
	int count = 0;
	void (*call)(void*, int) = nullptr;
	void* context = nullptr;
	std::atomic<bool> failed{false};
	std::exception_ptr error;

	void work() {
		try {
			for (int i; (i = next.fetch_add(1)) < count;) call(context, i);
		} catch (...) {
			next.store(count);
			if (!failed.exchange(true)) error = std::current_exception();
		}
#ifdef __vita__
		__asm__ volatile("dsb" ::: "memory");  // textures are written uncached
#endif
	}

	[[noreturn]] void serve() {
		for (;;) {
			start.wait();
			work();
			done.post(1);
		}
	}

#ifdef __vita__
	static int entry(SceSize, void* argument) { (*static_cast<Workers**>(argument))->serve(); }
#endif

	Workers() {
		for (int i = 0; i != kHelpers; ++i) {
#ifdef __vita__
			const int core = i ? SCE_KERNEL_CPU_MASK_USER_2 : SCE_KERNEL_CPU_MASK_USER_1;
			SceUID thread = sceKernelCreateThread("StarDroidWorker", entry, 0x10000100, 128 * 1024, 0, core, nullptr);
			Workers* self = this;
			if (thread < 0 || sceKernelStartThread(thread, sizeof(self), &self) < 0) continue;
#else
			std::thread([this] { serve(); }).detach();
#endif
			++helpers;
		}
	}

public:
	static Workers& get() {
		static Workers* workers = new Workers();  // lives as long as the process
		return *workers;
	}

	// The calling thread must always be the same one; calls cannot be nested.
	void run(int items, void (*function)(void*, int), void* argument) {
		launch(items, function, argument, items == 1 ? 0 : helpers);
		join();
	}

	// Gives the items to the helpers alone and returns; join() lends the calling thread
	// to what is left, then waits. Until then the argument must stay alive, and run()
	// first waits for these items.
	void launch(int items, void (*function)(void*, int), void* argument) {
		launch(items, function, argument, helpers);
	}

	void join() {
		if (!launched) return;
		launched = false;
		work();
		for (int i = 0; i != woken; ++i) done.wait();
		if (failed.load()) {
			std::exception_ptr thrown;
			std::swap(thrown, error);
			std::rethrow_exception(thrown);
		}
	}

private:
	bool launched = false;
	int woken = 0;

	void launch(int items, void (*function)(void*, int), void* argument, int helpers_woken) {
		join();
		if (items <= 0) return;
		count = items;
		call = function;
		context = argument;
		failed.store(false);
		next.store(0);
		woken = helpers_woken;
		launched = true;
		if (woken) start.post(woken);
	}
};

// Calls function(0) ... function(count - 1), in any order and on several cores.
template<typename F>
void parallel(int count, F&& function) {
	Workers::get().run(count, [](void* f, int i) { (*static_cast<std::remove_reference_t<F>*>(f))(i); }, &function);
}

// Same over rows, by bands.
template<typename F>
void parallel_rows(int rows, int band, F&& function) {
	parallel((rows + band - 1) / band, [&](int i) { function(i * band, std::min(rows, (i + 1) * band)); });
}

// Like parallel, but on the two other cores while this thread goes on, until join().
// function must stay alive until then.
template<typename F>
void launch(int count, F& function) {
	Workers::get().launch(count, [](void* f, int i) { (*static_cast<F*>(f))(i); }, &function);
}

inline void join() { Workers::get().join(); }

}  // namespace vita_fast
