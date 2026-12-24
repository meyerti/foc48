// MainWindow.hpp - the FOC48 SiLA 2 client GUI (plain Win32, no MFC/Qt).
//
// The window is a pure SiLA 2 client: every action is a SiLA command or a
// subscription on FOC48SilaServer.exe.  It never touches the camera.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <memory>
#include <string>

#include "SilaSession.hpp"

namespace foc48::gui {

class MainWindow
{
public:
	explicit MainWindow(HINSTANCE instance);
	~MainWindow();

	bool Create(int show_command);
	int Run();

private:
	static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);
	LRESULT Handle(UINT message, WPARAM wparam, LPARAM lparam);

	void create_children();
	void prefill_uuid();

	void on_connect();
	void on_disconnect();
	void on_browse_path();
	void on_session_event(Event kind, EventData* data);

	void update_enabled();
	void log_line(const std::wstring& line);
	void show_status(const std::wstring& status, bool measuring);
	void show_progress(double percent);
	void show_configuration(const std::wstring& text);
	void open_result_folder();

	HWND add_control(const wchar_t* class_name, const wchar_t* text, DWORD style, int x, int y, int width,
		int height, int id);

	HINSTANCE instance_ = nullptr;
	HWND hwnd_ = nullptr;
	HFONT font_ = nullptr;
	std::unique_ptr<SilaSession> session_;

	// connection
	HWND address_ = nullptr;
	HWND uuid_ = nullptr;
	HWND connect_ = nullptr;
	HWND connect_state_ = nullptr;

	// configuration
	HWND experiment_ = nullptr;
	HWND path_ = nullptr;
	HWND duration_ = nullptr;

	// measurement
	HWND start_ = nullptr;
	HWND stop_ = nullptr;
	HWND status_ = nullptr;
	HWND progress_ = nullptr;
	HWND progress_text_ = nullptr;

	// UV
	HWND uv_on_ = nullptr;
	HWND uv_off_ = nullptr;
	HWND uv_state_ = nullptr;

	// result + log
	HWND result_ = nullptr;
	HWND result_refresh_ = nullptr;
	HWND result_folder_ = nullptr;
	HWND log_ = nullptr;

	bool connected_ = false;
	bool busy_ = false;
	bool measuring_ = false;
	std::wstring last_csv_;
};

}  // namespace foc48::gui
