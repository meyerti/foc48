// MainWindow.cpp - window, layout and event handling of the FOC48 SiLA client.

#include "MainWindow.hpp"

#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>

#include <cstdlib>
#include <format>
#include <string>
#include <vector>

#include "Text.hpp"
#include "resource.h"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace foc48::gui {

namespace {

constexpr const wchar_t* kClassName = L"FOC48SilaGuiWindow";
constexpr const wchar_t* kTitle = L"FOC48 - SiLA 2 client";
constexpr int kWidth = 780;
constexpr int kHeight = 640;

// Editor style shared by the multi line boxes.
constexpr DWORD kReadOnlyBox = WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_READONLY |
	ES_AUTOVSCROLL | ES_LEFT;

// The "csv     : <path>" line of the LastResult text.
std::wstring csv_from_result(const std::wstring& text)
{
	std::size_t position = 0;
	while (position < text.size())
	{
		std::size_t end = text.find(L'\n', position);
		if (end == std::wstring::npos)
			end = text.size();
		const std::wstring line = text.substr(position, end - position);
		if (line.rfind(L"csv", 0) == 0)
		{
			const std::size_t colon = line.find(L':');
			if (colon != std::wstring::npos)
			{
				std::wstring value = line.substr(colon + 1);
				const std::size_t first = value.find_first_not_of(L" \t");
				if (first != std::wstring::npos)
					value.erase(0, first);
				return value;
			}
		}
		position = end + 1;
	}
	return {};
}

}  // namespace

MainWindow::MainWindow(HINSTANCE instance) : instance_(instance)
{
}

MainWindow::~MainWindow()
{
	if (session_)
		session_->Disconnect();
}

bool MainWindow::Create(int show_command)
{
	WNDCLASSEXW window_class{};
	window_class.cbSize = sizeof(window_class);
	window_class.style = CS_HREDRAW | CS_VREDRAW;
	window_class.lpfnWndProc = &MainWindow::WndProc;
	window_class.hInstance = instance_;
	window_class.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
	window_class.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
	window_class.lpszClassName = kClassName;
	window_class.hIcon = ::LoadIconW(nullptr, IDI_APPLICATION);
	window_class.hIconSm = window_class.hIcon;

	if (::RegisterClassExW(&window_class) == 0 && ::GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
		return false;

	RECT rect{0, 0, kWidth, kHeight};
	const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
	::AdjustWindowRectEx(&rect, style, FALSE, WS_EX_CONTROLPARENT);

	hwnd_ = ::CreateWindowExW(WS_EX_CONTROLPARENT, kClassName, kTitle, style, CW_USEDEFAULT, CW_USEDEFAULT,
		rect.right - rect.left, rect.bottom - rect.top, nullptr, nullptr, instance_, this);
	if (hwnd_ == nullptr)
		return false;

	::ShowWindow(hwnd_, show_command);
	::UpdateWindow(hwnd_);
	return true;
}

int MainWindow::Run()
{
	MSG message{};
	while (::GetMessageW(&message, nullptr, 0, 0) > 0)
	{
		if (::IsDialogMessageW(hwnd_, &message) != FALSE)
			continue;
		::TranslateMessage(&message);
		::DispatchMessageW(&message);
	}
	return static_cast<int>(message.wParam);
}

LRESULT CALLBACK MainWindow::WndProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
	if (message == WM_NCCREATE)
	{
		auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
		auto* self = static_cast<MainWindow*>(create->lpCreateParams);
		self->hwnd_ = hwnd;
		::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
	}
	auto* self = reinterpret_cast<MainWindow*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
	if (self == nullptr)
		return ::DefWindowProcW(hwnd, message, wparam, lparam);
	return self->Handle(message, wparam, lparam);
}

LRESULT MainWindow::Handle(UINT message, WPARAM wparam, LPARAM lparam)
{
	switch (message)
	{
	case WM_CREATE:
	{
		create_children();
		session_ = std::make_unique<SilaSession>(hwnd_);
		prefill_uuid();
		update_enabled();
		log_line(L"ready - enter the server address and UUID, then press Connect");
		return 0;
	}
	case WM_COMMAND:
		switch (LOWORD(wparam))
		{
		case IDC_CONNECT:
			connected_ ? on_disconnect() : on_connect();
			return 0;
		case IDC_EXP_APPLY:
			if (session_)
				session_->SetExperimentName(narrow(text_of(experiment_)));
			return 0;
		case IDC_PATH_BROWSE:
			on_browse_path();
			return 0;
		case IDC_PATH_APPLY:
			if (session_)
				session_->SetPath(narrow(text_of(path_)));
			return 0;
		case IDC_DURATION_APPLY:
			if (session_)
			{
				const std::wstring text = text_of(duration_);
				session_->SetDuration(std::wcstod(text.c_str(), nullptr));
			}
			return 0;
		case IDC_START:
			if (session_)
				session_->StartMeasurement();
			return 0;
		case IDC_STOP:
			if (session_)
				session_->StopMeasurement();
			return 0;
		case IDC_UV_ON:
			if (session_)
				session_->SetUv(true);
			return 0;
		case IDC_UV_OFF:
			if (session_)
				session_->SetUv(false);
			return 0;
		case IDC_RESULT_REFRESH:
			if (session_)
				session_->RefreshResult();
			return 0;
		case IDC_RESULT_FOLDER:
			open_result_folder();
			return 0;
		case IDC_LOG_CLEAR:
			set_text(log_, L"");
			return 0;
		default:
			break;
		}
		return 0;
	case WM_SILA_EVENT:
	{
		auto* data = reinterpret_cast<EventData*>(lparam);
		on_session_event(static_cast<Event>(wparam), data);
		delete data;
		return 0;
	}
	case WM_CLOSE:
		if (session_)
			session_->Disconnect();
		::DestroyWindow(hwnd_);
		return 0;
	case WM_DESTROY:
		::PostQuitMessage(0);
		return 0;
	default:
		break;
	}
	return ::DefWindowProcW(hwnd_, message, wparam, lparam);
}

HWND MainWindow::add_control(const wchar_t* class_name, const wchar_t* text, DWORD style, int x, int y, int width,
	int height, int id)
{
	HWND control = ::CreateWindowExW(0, class_name, text, WS_CHILD | WS_VISIBLE | style, x, y, width, height, hwnd_,
		reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance_, nullptr);
	if (control != nullptr && font_ != nullptr)
		::SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
	return control;
}

void MainWindow::create_children()
{
	font_ = reinterpret_cast<HFONT>(::GetStockObject(DEFAULT_GUI_FONT));

	constexpr DWORD label = SS_LEFT;
	constexpr DWORD edit = WS_BORDER | ES_AUTOHSCROLL;
	constexpr DWORD button = BS_PUSHBUTTON;
	constexpr DWORD group = BS_GROUPBOX;

	// --- connection ------------------------------------------------------
	add_control(L"STATIC", L"Server", label, 12, 12, 70, 18, -1);
	address_ = add_control(L"EDIT", L"127.0.0.1:50052", edit, 86, 10, 200, 24, IDC_ADDRESS);
	add_control(L"STATIC", L"UUID", label, 296, 12, 44, 18, -1);
	uuid_ = add_control(L"EDIT", L"", edit, 344, 10, 330, 24, IDC_UUID);
	connect_ = add_control(L"BUTTON", L"Connect", button, 682, 10, 86, 26, IDC_CONNECT);
	connect_state_ = add_control(L"STATIC", L"not connected", label, 86, 40, 680, 18, IDC_CONNECT_STATE);

	// --- configuration ---------------------------------------------------
	add_control(L"BUTTON", L" Configuration ", group, 8, 66, 764, 112, -1);
	add_control(L"STATIC", L"Experiment", label, 20, 90, 80, 18, -1);
	experiment_ = add_control(L"EDIT", L"", edit, 104, 88, 300, 24, IDC_EXP);
	add_control(L"BUTTON", L"Apply", button, 412, 88, 64, 24, IDC_EXP_APPLY);
	add_control(L"STATIC", L"Save path", label, 20, 120, 80, 18, -1);
	path_ = add_control(L"EDIT", L"", edit, 104, 118, 480, 24, IDC_PATH);
	add_control(L"BUTTON", L"Browse", button, 592, 118, 60, 24, IDC_PATH_BROWSE);
	add_control(L"BUTTON", L"Apply", button, 660, 118, 100, 24, IDC_PATH_APPLY);
	add_control(L"STATIC", L"Duration [s]", label, 20, 150, 80, 18, -1);
	duration_ = add_control(L"EDIT", L"", edit, 104, 148, 80, 24, IDC_DURATION);
	add_control(L"BUTTON", L"Apply", button, 192, 148, 64, 24, IDC_DURATION_APPLY);

	// --- measurement -----------------------------------------------------
	add_control(L"BUTTON", L" Measurement ", group, 8, 184, 764, 112, -1);
	start_ = add_control(L"BUTTON", L"Start measurement", button, 20, 204, 120, 30, IDC_START);
	stop_ = add_control(L"BUTTON", L"Stop", button, 150, 204, 100, 30, IDC_STOP);
	add_control(L"STATIC", L"Status", label, 264, 210, 46, 18, -1);
	status_ = add_control(L"STATIC", L"Idle", label, 314, 210, 440, 18, IDC_STATUS);
	progress_ = add_control(PROGRESS_CLASSW, L"", PBS_SMOOTH, 20, 242, 740, 20, IDC_PROGRESS);
	progress_text_ = add_control(L"STATIC", L"0.0 %", label, 20, 266, 300, 18, IDC_PROGRESS_TEXT);

	// --- UV --------------------------------------------------------------
	add_control(L"BUTTON", L" UV illumination ", group, 8, 300, 764, 52, -1);
	uv_on_ = add_control(L"BUTTON", L"UV on", button, 20, 316, 90, 26, IDC_UV_ON);
	uv_off_ = add_control(L"BUTTON", L"UV off", button, 118, 316, 90, 26, IDC_UV_OFF);
	uv_state_ = add_control(L"STATIC", L"UV off", label, 220, 321, 300, 18, IDC_UV_STATE);

	// --- last result -----------------------------------------------------
	add_control(L"BUTTON", L" Last result ", group, 8, 358, 764, 142, -1);
	result_ = add_control(L"EDIT", L"", kReadOnlyBox, 20, 378, 600, 112, IDC_RESULT);
	result_refresh_ = add_control(L"BUTTON", L"Refresh", button, 632, 378, 130, 26, IDC_RESULT_REFRESH);
	result_folder_ = add_control(L"BUTTON", L"Open folder", button, 632, 412, 130, 26, IDC_RESULT_FOLDER);

	// --- log -------------------------------------------------------------
	add_control(L"STATIC", L"Log", label, 12, 506, 40, 18, -1);
	add_control(L"BUTTON", L"Clear", button, 680, 502, 80, 22, IDC_LOG_CLEAR);
	log_ = add_control(L"EDIT", L"", kReadOnlyBox, 12, 526, 756, 104, IDC_LOG);

	::SendMessageW(progress_, PBM_SETRANGE32, 0, 1000);   // 0.1 % resolution
	::SendMessageW(progress_, PBM_SETPOS, 0, 0);
}

// ---------------------------------------------------------------------------
// Connection and helpers
// ---------------------------------------------------------------------------

void MainWindow::prefill_uuid()
{
	wchar_t program_data[MAX_PATH] = {};
	const DWORD length = ::GetEnvironmentVariableW(L"ProgramData", program_data, MAX_PATH);
	if (length == 0 || length >= MAX_PATH)
		return;

	const std::wstring file = std::wstring(program_data) + L"\\FOC48\\sila\\server-uuid";
	HANDLE handle = ::CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
		FILE_ATTRIBUTE_NORMAL, nullptr);
	if (handle == INVALID_HANDLE_VALUE)
	{
		log_line(L"no server UUID file yet - paste the UUID the server prints");
		return;
	}

	std::string uuid;
	char buffer[256] = {};
	DWORD got = 0;
	while (::ReadFile(handle, buffer, sizeof(buffer), &got, nullptr) && got > 0)
		uuid.append(buffer, got);
	::CloseHandle(handle);
	while (!uuid.empty() && (uuid.back() == '\r' || uuid.back() == '\n' || uuid.back() == ' '))
		uuid.pop_back();
	if (uuid.empty())
		return;

	set_text(uuid_, widen(uuid));
	log_line(L"UUID loaded from " + file);
}

void MainWindow::on_connect()
{
	const std::wstring address = text_of(address_);
	const std::wstring uuid = text_of(uuid_);
	if (address.empty() || uuid.empty())
	{
		log_line(L"server address and UUID are required");
		return;
	}
	set_text(connect_state_, L"connecting ...");
	if (session_)
		session_->Connect(narrow(address), narrow(uuid));
}

void MainWindow::on_disconnect()
{
	if (session_)
		session_->Disconnect();
}

void MainWindow::on_browse_path()
{
	BROWSEINFOW browse{};
	browse.hwndOwner = hwnd_;
	browse.lpszTitle = L"Select the FOC48 save root";
	browse.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;

	PIDLIST_ABSOLUTE id = ::SHBrowseForFolderW(&browse);
	if (id == nullptr)
		return;
	wchar_t folder[MAX_PATH] = {};
	if (::SHGetPathFromIDListW(id, folder) != FALSE)
		set_text(path_, folder);
	::CoTaskMemFree(id);
}

void MainWindow::open_result_folder()
{
	if (last_csv_.empty())
	{
		log_line(L"no result file yet");
		return;
	}
	std::wstring folder = last_csv_;
	const std::size_t slash = folder.find_last_of(L"\\/");
	if (slash != std::wstring::npos)
		folder.erase(slash);
	::ShellExecuteW(hwnd_, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void MainWindow::update_enabled()
{
	const BOOL is_connected = connected_ ? TRUE : FALSE;
	const BOOL can_command = (connected_ && !busy_) ? TRUE : FALSE;

	set_text(connect_, connected_ ? L"Disconnect" : L"Connect");
	::EnableWindow(address_, connected_ ? FALSE : TRUE);
	::EnableWindow(uuid_, connected_ ? FALSE : TRUE);

	for (const int id : {IDC_EXP, IDC_EXP_APPLY, IDC_PATH, IDC_PATH_BROWSE, IDC_PATH_APPLY, IDC_DURATION,
			 IDC_DURATION_APPLY, IDC_RESULT_FOLDER})
		::EnableWindow(::GetDlgItem(hwnd_, id), is_connected);

	for (const int id : {IDC_START, IDC_STOP, IDC_UV_ON, IDC_UV_OFF, IDC_RESULT_REFRESH})
		::EnableWindow(::GetDlgItem(hwnd_, id), can_command);
}

void MainWindow::log_line(const std::wstring& line)
{
	const std::wstring text = timestamp() + L"  " + line + L"\r\n";
	const int length = ::GetWindowTextLengthW(log_);
	::SendMessageW(log_, EM_SETSEL, static_cast<WPARAM>(length), static_cast<LPARAM>(length));
	::SendMessageW(log_, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(text.c_str()));
}

// ---------------------------------------------------------------------------
// Presentation of the session events
// ---------------------------------------------------------------------------

void MainWindow::show_status(const std::wstring& status, bool measuring)
{
	set_text(status_, status);
	measuring_ = measuring;
}

void MainWindow::show_progress(double percent)
{
	if (percent < 0.0)
		percent = 0.0;
	if (percent > 100.0)
		percent = 100.0;
	::SendMessageW(progress_, PBM_SETPOS, static_cast<WPARAM>(percent * 10.0 + 0.5), 0);
	set_text(progress_text_, std::format(L"{:.1f} %", percent));
}

void MainWindow::show_configuration(const std::wstring& text)
{
	std::vector<std::wstring> lines;
	std::wstring current;
	for (const wchar_t character : text)
	{
		if (character == L'\n')
		{
			lines.push_back(current);
			current.clear();
		}
		else
		{
			current.push_back(character);
		}
	}
	lines.push_back(current);

	if (lines.size() > 0)
		set_text(experiment_, lines[0]);
	if (lines.size() > 1)
		set_text(path_, lines[1]);
	if (lines.size() > 2)
		set_text(duration_, lines[2]);
}

void MainWindow::on_session_event(Event kind, EventData* data)
{
	if (data == nullptr)
		return;

	switch (kind)
	{
	case Event::Connected:
		connected_ = true;
		set_text(connect_state_, L"connected");
		log_line(L"connected");
		update_enabled();
		break;
	case Event::Disconnected:
		connected_ = false;
		busy_ = false;
		set_text(connect_state_, L"not connected");
		show_status(L"Idle", false);
		show_progress(0.0);
		set_text(uv_state_, L"UV off");
		update_enabled();
		break;
	case Event::Error:
		log_line(L"error: " + data->text);
		if (!connected_)
			set_text(connect_state_, L"not connected (see log)");
		break;
	case Event::Status:
		show_status(data->text, data->text == L"Measuring");
		break;
	case Event::Progress:
		show_progress(data->number);
		break;
	case Event::UvState:
		set_text(uv_state_, data->flag ? L"UV on" : L"UV off");
		break;
	case Event::Config:
		show_configuration(data->text);
		break;
	case Event::Result:
		set_text(result_, data->text);
		last_csv_ = csv_from_result(data->text);
		break;
	case Event::Log:
		log_line(data->text);
		break;
	case Event::Busy:
		busy_ = data->flag;
		update_enabled();
		break;
	}
}

}  // namespace foc48::gui
