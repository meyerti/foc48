// SilaBridge.cpp : named-pipe bridge between FOC48.exe and FOC48SilaServer.exe
//
// See include/SilaBridge.h for the wire format.  This unit must stay free of
// MFC document/view logic: it only creates a pipe thread that forwards request
// lines to the window that owns the instrument state.

#include "SilaBridge.h"

#include <windows.h>
#include <process.h>     // _beginthreadex
#include <stdio.h>
#include <string>

const wchar_t* SilaBridge::DefaultPipeName = L"\\\\.\\pipe\\foc48-sila";

namespace {

// UTF-8 (wire) <-> CString (UI) ------------------------------------------------
CString Utf8ToCString(const std::string& in)
{
	if (in.empty())
		return CString();
	int n = ::MultiByteToWideChar(CP_UTF8, 0, in.data(), (int)in.size(), NULL, 0);
	if (n <= 0)
		return CString();
	CString out;
	::MultiByteToWideChar(CP_UTF8, 0, in.data(), (int)in.size(), out.GetBuffer(n), n);
	out.ReleaseBuffer(n);
	return out;
}

std::string CStringToUtf8(const CString& in)
{
	if (in.IsEmpty())
		return std::string();
	int n = ::WideCharToMultiByte(CP_UTF8, 0, in, in.GetLength(), NULL, 0, NULL, NULL);
	if (n <= 0)
		return std::string();
	std::string out((size_t)n, '\0');
	::WideCharToMultiByte(CP_UTF8, 0, in, in.GetLength(), &out[0], n, NULL, NULL);
	return out;
}

bool WriteAll(HANDLE h, const std::string& data)
{
	size_t off = 0;
	while (off < data.size())
	{
		DWORD written = 0;
		if (!::WriteFile(h, data.data() + off, (DWORD)(data.size() - off), &written, NULL) || written == 0)
			return false;
		off += written;
	}
	::FlushFileBuffers(h);
	return true;
}

}  // namespace

SilaBridge::SilaBridge()
{
}

SilaBridge::~SilaBridge()
{
	Stop();
}

bool SilaBridge::Start(CWnd* pOwner, const CString& pipeName)
{
	if (m_hThread != NULL)
		return true;
	if (pOwner == NULL || pOwner->GetSafeHwnd() == NULL)
		return false;

	m_pOwner = pOwner;
	m_pipeName = pipeName.IsEmpty() ? CString(DefaultPipeName) : pipeName;

	m_hStop = ::CreateEventW(NULL, TRUE, FALSE, NULL);
	if (m_hStop == NULL)
		return false;

	unsigned threadId = 0;
	m_hThread = (HANDLE)::_beginthreadex(NULL, 0, &SilaBridge::ThreadProc, this, 0, &threadId);
	if (m_hThread == NULL)
	{
		::CloseHandle(m_hStop);
		m_hStop = NULL;
		printf("SilaBridge: could not create the pipe thread\n");
		return false;
	}

	printf("SilaBridge: listening on %ls\n", m_pipeName.operator LPCWSTR());
	return true;
}

void SilaBridge::Stop()
{
	if (m_hThread == NULL)
		return;

	::SetEvent(m_hStop);
	// Unblock ConnectNamedPipe/ReadFile by connecting once ourselves.
	HANDLE hClient = ::CreateFileW(m_pipeName, GENERIC_READ | GENERIC_WRITE, 0, NULL,
		OPEN_EXISTING, 0, NULL);
	if (hClient != INVALID_HANDLE_VALUE)
	{
		char poke = '\n';
		DWORD written = 0;
		::WriteFile(hClient, &poke, 1, &written, NULL);
		::CloseHandle(hClient);
	}

	::WaitForSingleObject(m_hThread, 3000);
	::CloseHandle(m_hThread);
	m_hThread = NULL;

	if (m_hStop != NULL)
	{
		::CloseHandle(m_hStop);
		m_hStop = NULL;
	}
}

unsigned __stdcall SilaBridge::ThreadProc(void* pv)
{
	static_cast<SilaBridge*>(pv)->Run();
	return 0;
}

// Pipe worker.  One client at a time (the SiLA server); a new client waits for
// the previous one to disconnect, which keeps the command order.
void SilaBridge::Run()
{
	for (;;)
	{
		if (::WaitForSingleObject(m_hStop, 0) == WAIT_OBJECT_0)
			break;

		HANDLE hPipe = ::CreateNamedPipeW(
			m_pipeName,
			PIPE_ACCESS_DUPLEX,
			PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
			1,           // one instance
			64 * 1024,
			64 * 1024,
			0,
			NULL);
		if (hPipe == INVALID_HANDLE_VALUE)
		{
			printf("SilaBridge: CreateNamedPipe failed (%lu)\n", ::GetLastError());
			break;
		}

		BOOL connected = ::ConnectNamedPipe(hPipe, NULL);
		if (!connected && ::GetLastError() != ERROR_PIPE_CONNECTED)
		{
			::CloseHandle(hPipe);
			break;
		}

		std::string line;
		char ch = 0;
		for (;;)
		{
			DWORD got = 0;
			if (!::ReadFile(hPipe, &ch, 1, &got, NULL) || got == 0)
				break;   // client disconnected
			if (ch == '\n')
			{
				CString request = Utf8ToCString(line);
				line.clear();

				SilaRequest req;
				req.request = request;
				req.done = ::CreateEventW(NULL, FALSE, FALSE, NULL);
				if (req.done == NULL)
					break;

				if (m_pOwner != NULL && ::IsWindow(m_pOwner->GetSafeHwnd()) &&
					::PostMessage(m_pOwner->GetSafeHwnd(), WM_SILA_REQUEST, (WPARAM)&req, 0))
				{
					::WaitForSingleObject(req.done, 120000);
				}
				else
				{
					req.response = L"ERR\tFOC48 window is not available";
				}
				::CloseHandle(req.done);

				WriteAll(hPipe, CStringToUtf8(req.response) + "\n");
			}
			else if (ch != '\r')
			{
				line.push_back(ch);
				if (line.size() > 8192)
					line.clear();     // garbage guard
			}
		}

		::DisconnectNamedPipe(hPipe);
		::CloseHandle(hPipe);
	}
}
