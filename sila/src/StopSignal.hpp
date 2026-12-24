// StopSignal.hpp - Ctrl+C / console-close handling for FOC48SilaServer.
//
// Create it first in main(), before the server starts its threads.  Windows has
// no SIGTERM: a console control event (Ctrl+C, Ctrl+Break, closing the window)
// stands in for it.  notify() lets a supervisor thread (e.g. one that noticed
// that the GUI is gone) end the wait as well.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <csignal>
#include <semaphore>

namespace foc48 {

class StopSignal
{
public:
	StopSignal() { ::SetConsoleCtrlHandler(&handle, TRUE); }
	~StopSignal()
	{
		::SetConsoleCtrlHandler(&handle, FALSE);
	}
	StopSignal(const StopSignal&) = delete;
	StopSignal& operator=(const StopSignal&) = delete;

	// Blocks until Ctrl+C/Ctrl+Break, a console close/logoff/shutdown event or
	// notify(); returns SIGINT or SIGTERM.
	int wait() const
	{
		received().acquire();
		return signal().load();
	}

	// Ends wait() from another thread (used when the GUI disappeared).
	static void notify() { received().release(); }

private:
	static BOOL WINAPI handle(DWORD event)
	{
		signal().store(event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT ? SIGINT : SIGTERM);
		received().release();
		return TRUE;
	}
	static std::counting_semaphore<>& received()
	{
		static std::counting_semaphore<> semaphore{0};
		return semaphore;
	}
	static std::atomic<int>& signal()
	{
		static std::atomic<int> number{0};
		return number;
	}
};

}  // namespace foc48
