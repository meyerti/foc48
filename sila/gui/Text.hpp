// Text.hpp - UTF-8 <-> UTF-16 and small formatting helpers for the GUI.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdio>
#include <string>
#include <string_view>

namespace foc48::gui {

// SiLA strings are UTF-8; the Win32 W-API works with UTF-16.
inline std::wstring widen(std::string_view utf8)
{
	if (utf8.empty())
		return {};
	const int n = ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
	if (n <= 0)
		return {};
	std::wstring out(static_cast<std::size_t>(n), L'\0');
	::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), n);
	return out;
}

inline std::string narrow(std::wstring_view text)
{
	if (text.empty())
		return {};
	const int n = ::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0,
		nullptr, nullptr);
	if (n <= 0)
		return {};
	std::string out(static_cast<std::size_t>(n), '\0');
	::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), n, nullptr, nullptr);
	return out;
}

// Current local time as "YYYY-MM-DD hh:mm:ss".
inline std::wstring timestamp()
{
	SYSTEMTIME st{};
	::GetLocalTime(&st);
	wchar_t buffer[32] = {};
	::swprintf_s(buffer, L"%04u-%02u-%02u %02u:%02u:%02u", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute,
		st.wSecond);
	return buffer;
}

// Text of a window control.
inline std::wstring text_of(HWND control)
{
	const int length = ::GetWindowTextLengthW(control);
	std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
	::GetWindowTextW(control, text.data(), length + 1);
	text.resize(static_cast<std::size_t>(length));
	return text;
}

inline void set_text(HWND control, std::wstring_view text)
{
	::SetWindowTextW(control, std::wstring(text).c_str());
}

}  // namespace foc48::gui
