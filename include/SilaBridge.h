#pragma once

#include <afxwin.h>

// ---------------------------------------------------------------------------
// Local automation bridge between the GUI application and the SiLA 2 server
// (FOC48SilaServer.exe).
//
// The GUI keeps owning the camera, the analysis and the files.  The bridge
// publishes the small command surface the SiLA server needs over a named pipe
// (\\.\pipe\foc48-sila) and marshals every request onto the UI thread, because
// all instrument state lives in CMainFrame:
//
//   request  (UTF-8, tab separated)   response (UTF-8, tab separated)
//   ---------------------------------------------------------------------
//   status                            OK  Idle | Measuring | Stopping
//   progress                          OK  <percent 0..100>
//   frames                            OK  <frames analysed>
//   experiment                        OK  <experiment name>
//   path                              OK  <output directory>
//   duration                          OK  <duration [s]>
//   uv                                OK  0 | 1
//   set.experiment  <name>            OK  <stored name>
//   set.path        <dir>             OK  <stored dir>
//   set.duration    <seconds>         OK  <stored seconds>
//   uv.on | uv.off                    OK  1 | 0
//   measure.start                     OK  started
//   measure.stop                      OK  <root name>
//   last.result                       OK  name, csv, stats, started, finished,
//                                         frames, status
//   shutdown                          OK  bye
//   anything else                     ERR <message>
//
// Rules kept from docs/SILA_SERVER.md:
//   * the pipe thread never touches MFC objects - it posts WM_SILA_REQUEST and
//     waits for the UI thread to fill the response;
//   * the bridge is optional: if it cannot start, the GUI keeps working.
// ---------------------------------------------------------------------------

// Posted by the pipe thread.  wParam = SilaRequest* (owned by the pipe thread).
#define WM_SILA_REQUEST (WM_APP + 101)

// One in-flight request: the pipe thread fills request, posts the message,
// waits for done and reads response.  The pipe thread owns the object.
struct SilaRequest
{
	CString request;
	CString response;
	HANDLE  done = NULL;      // auto-reset event
};

class SilaBridge
{
public:
	SilaBridge();
	~SilaBridge();

	// \\.\pipe\foc48-sila
	static const wchar_t* DefaultPipeName;

	// Creates the pipe thread.  pOwner must be the CMainFrame window that
	// handles WM_SILA_REQUEST.  Safe to call twice.
	bool Start(CWnd* pOwner, const CString& pipeName = DefaultPipeName);
	void Stop();
	bool IsRunning() const { return m_hThread != NULL; }

	const CString& PipeName() const { return m_pipeName; }

	// UI thread only: counts the served requests (diagnostics).
	long Served() const { return m_nServed; }
	void CountServed() { ++m_nServed; }

private:
	static unsigned __stdcall ThreadProc(void* pv);
	void Run();

	CWnd*   m_pOwner = NULL;
	CString m_pipeName;
	HANDLE  m_hThread = NULL;
	HANDLE  m_hStop = NULL;
	volatile long m_nServed = 0;
};
