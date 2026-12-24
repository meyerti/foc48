// Foc48Pipe.cpp - named-pipe client to FOC48.exe (see Foc48Pipe.hpp).

#include "Foc48Pipe.hpp"

#include <windows.h>

#include <cstdlib>
#include <sstream>
#include <string>
#include <utility>

namespace foc48 {

namespace {

// The GUI serves one connection at a time; a short retry covers the moment it
// is still finishing the previous request.
HANDLE connect(const std::string& name)
{
	for (int attempt = 0; attempt < 20; ++attempt)
	{
		HANDLE h = ::CreateFileA(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, NULL,
			OPEN_EXISTING, 0, NULL);
		if (h != INVALID_HANDLE_VALUE)
			return h;
		if (::GetLastError() != ERROR_PIPE_BUSY)
			break;
		::WaitNamedPipeA(name.c_str(), 200);
	}
	return INVALID_HANDLE_VALUE;
}

void writeAll(HANDLE h, const std::string& data)
{
	size_t off = 0;
	while (off < data.size())
	{
		DWORD written = 0;
		if (!::WriteFile(h, data.data() + off, static_cast<DWORD>(data.size() - off), &written, NULL) || written == 0)
			throw PipeError("FOC48: writing to the automation pipe failed");
		off += written;
	}
	::FlushFileBuffers(h);
}

std::string readLine(HANDLE h)
{
	std::string line;
	char ch = 0;
	for (;;)
	{
		DWORD got = 0;
		if (!::ReadFile(h, &ch, 1, &got, NULL) || got == 0)
			throw PipeError("FOC48: the automation pipe was closed");
		if (ch == '\n')
			return line;
		if (ch != '\r')
			line.push_back(ch);
	}
}

}  // namespace

PipeClient::PipeClient(std::string pipeName) : pipeName_(std::move(pipeName))
{
	if (pipeName_.empty())
		pipeName_ = kDefaultPipe;
}

std::string PipeClient::call(const std::string& command, const std::string& arg,
	const std::vector<std::string>& more) const
{
	std::ostringstream req;
	req << command;
	if (!arg.empty() || !more.empty())
		req << '\t' << arg;
	for (const std::string& m : more)
		req << '\t' << m;
	req << '\n';

	HANDLE h = connect(pipeName_);
	if (h == INVALID_HANDLE_VALUE)
		throw PipeError("FOC48 is not running or does not accept automation requests");

	std::string answer;
	try
	{
		writeAll(h, req.str());
		answer = readLine(h);
	}
	catch (...)
	{
		::CloseHandle(h);
		throw;
	}
	::CloseHandle(h);

	if (answer.rfind("OK", 0) == 0)
	{
		if (answer.size() > 3 && answer[2] == '\t')
			return answer.substr(3);
		return std::string();
	}
	if (answer.rfind("ERR", 0) == 0)
		throw PipeError(answer.size() > 4 ? answer.substr(4) : "FOC48 reported an error");
	throw PipeError("FOC48: unexpected answer '" + answer + "'");
}

double PipeClient::progress() const
{
	return std::atof(call("progress").c_str());
}

long long PipeClient::frames() const
{
	return std::atoll(call("frames").c_str());
}

std::vector<std::string> PipeClient::last_result() const
{
	const std::string payload = call("last.result");
	std::vector<std::string> fields;
	std::string field;
	std::istringstream in(payload);
	while (std::getline(in, field, '\t'))
		fields.push_back(field);
	while (fields.size() < 7)
		fields.emplace_back();
	return fields;
}

}  // namespace foc48
