// main.cpp - entry point of the FOC48 SiLA 2 client GUI.
//
//   FOC48SilaGui.exe
//
// The window starts with 127.0.0.1:50052 and prefills the server UUID from
// %ProgramData%\FOC48\sila\server-uuid; both fields can be edited before
// Connect.
#include "MainWindow.hpp"

#include <commctrl.h>

#include <string>

#pragma comment(lib, "comctl32.lib")
#pragma comment(linker, "\"/manifestdependency:type='win32' \
name='Microsoft.Windows.Common-Controls' version='6.0.0.0' \
processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE /*previous*/, PWSTR /*command_line*/, int show_command)
{
	INITCOMMONCONTROLSEX controls{};
	controls.dwSize = sizeof(controls);
	controls.dwICC = ICC_WIN95_CLASSES | ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES;
	::InitCommonControlsEx(&controls);

	foc48::gui::MainWindow window(instance);
	if (!window.Create(show_command))
	{
		::MessageBoxW(nullptr, L"Could not create the FOC48 SiLA client window.", L"FOC48 SiLA client",
			MB_ICONERROR);
		return 1;
	}
	return window.Run();
}
