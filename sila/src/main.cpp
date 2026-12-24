// FOC48SilaServer.cpp - the SiLA 2 front end of the FOC48 imager.
//
//   FOC48SilaServer [--host <ip>] [--port <port>] [--data-dir <dir>]
//                   [--pipe <name>] [--no-supervise]
//
// Serves the FOC48Controller feature (features/FOC48Controller.sila.xml) over
// SiLA 2 (gRPC with TLS, as the standard requires).  The instrument itself -
// camera, plate, stimulation board, files - stays in FOC48.exe; this process
// reaches it over the automation pipe (see Foc48Pipe.hpp).
//
// Typical use:
//   * a scheduler / lab execution system (or a GUI acting as a SiLA client)
//     connects, acquires the lock and calls StartMeasurement, StopMeasurement,
//     UvOn/UvOff, SetExperimentName, SetPath, SetDuration;
//   * FOC48.exe starts this server itself at launch, so normally nobody has to
//     run it by hand.
//
// TLS: the server creates a SiLA certificate on first start and keeps it in
// --data-dir together with its UUID, so clients can pin the server.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <memory>
#include <print>
#include <string>
#include <string_view>
#include <thread>

#include "Foc48Controller.hpp"
#include "Foc48Pipe.hpp"
#include "StopSignal.hpp"

#include "sila/server.hpp"

namespace {

constexpr const char* kServerName = "FOC48";
constexpr const char* kServerType = "FOC48Controller";
constexpr const char* kServerVersion = "1.0";
constexpr const char* kVendorUrl = "https://github.com/meyerti/foc48";

// %ProgramData%\FOC48\sila - the UUID and certificate live here.
std::filesystem::path default_data_dir()
{
	if (const char* program_data = std::getenv("ProgramData"))
		return std::filesystem::path(program_data) / "FOC48" / "sila";
	return std::filesystem::path("foc48-sila-data");
}

std::string default_port()
{
	if (const char* port = std::getenv("FOC48_SILA_PORT"))
		return port;
	return "50052";
}

void usage()
{
	std::println(stderr,
		"usage: FOC48SilaServer [--host <ip>] [--port <port>] [--data-dir <dir>]\n"
		"                       [--pipe <name>] [--no-supervise]");
}

}  // namespace

int main(int argc, char** argv)
{
	// First: no thread must exist before the console handler is installed.
	const foc48::StopSignal stop;

	std::string host = "0.0.0.0";     // reachable from the lab network; use 127.0.0.1 to restrict
	std::string port = default_port();
	std::filesystem::path data_dir = default_data_dir();
	std::string pipe_name = foc48::PipeClient::kDefaultPipe;
	bool supervise = true;

	for (int i = 1; i < argc; ++i)
	{
		const std::string_view option = argv[i];
		const bool has_value = i + 1 < argc;
		if (option == "--host" && has_value)
			host = argv[++i];
		else if (option == "--port" && has_value)
			port = argv[++i];
		else if (option == "--data-dir" && has_value)
			data_dir = argv[++i];
		else if (option == "--pipe" && has_value)
			pipe_name = argv[++i];
		else if (option == "--no-supervise")
			supervise = false;
		else
		{
			usage();
			return 2;
		}
	}

	// One server per machine session: two of them would fight over the port and
	// the GUI's single pipe instance.
	HANDLE instance = ::CreateMutexW(NULL, TRUE, L"Local\\FOC48SilaServer");
	if (instance == NULL)
	{
		std::println(stderr, "FOC48SilaServer: CreateMutex failed ({})", ::GetLastError());
		return 1;
	}
	if (::GetLastError() == ERROR_ALREADY_EXISTS)
	{
		std::println(stderr, "FOC48SilaServer: already running - nothing to do");
		::CloseHandle(instance);
		return 0;
	}

	auto pipe = std::make_shared<foc48::PipeClient>(pipe_name);

	auto server = sila::ServerBuilder{}
		.listen(host + ":" + port)
		.identity({.name = kServerName,
			.type = kServerType,
			.description = "FOC48 48-well contractility imager: measurement control, UV illumination, "
				"experiment name, output path and duration.",
			.version = kServerVersion,
			.vendor_url = kVendorUrl})
		.persistence(data_dir)
		.add_feature(std::make_shared<foc48::Foc48Controller>(pipe))
		.build();

	if (!server)
	{
		std::println(stderr, "FOC48SilaServer: {}", server.error().to_string());
		::CloseHandle(instance);
		return 1;
	}

	if (auto started = server->start(); !started)
	{
		std::println(stderr, "FOC48SilaServer: {}", started.error().to_string());
		::CloseHandle(instance);
		return 1;
	}

	std::println("FOC48SilaServer: listening on {}:{}", host, server->bound_port());
	std::println("FOC48SilaServer: automation pipe {}", pipe_name);
	std::println("FOC48SilaServer: trust it with sila::Trust::pin(\"{}\")", server->uuid());
	std::println("FOC48SilaServer: data directory {}", data_dir.string());
	std::fflush(stdout);

	// Supervision: the GUI owns the hardware.  If it is gone for three polls in
	// a row, this server ends too - a scheduler then sees the instrument as
	// unavailable instead of talking to a dead feature.
	std::jthread supervisor;
	if (supervise)
	{
		supervisor = std::jthread([pipe](std::stop_token token)
			{
				int misses = 0;
				while (!token.stop_requested())
				{
					for (int i = 0; i < 50 && !token.stop_requested(); ++i)
						std::this_thread::sleep_for(std::chrono::milliseconds(100));
					if (token.stop_requested())
						return;
					try
					{
						pipe->call("ping");
						misses = 0;
					}
					catch (const std::exception& e)
					{
						if (++misses >= 3)
						{
							std::println(stderr, "FOC48SilaServer: FOC48.exe is gone ({}) - shutting down",
								e.what());
							foc48::StopSignal::notify();
							return;
						}
					}
				}
			});
	}

	const int received = stop.wait();   // Ctrl+C, console close or the supervisor
	std::println("FOC48SilaServer: stopping ({})", received == SIGINT ? "interrupt" : "terminate");

	if (supervisor.joinable())
	{
		supervisor.request_stop();
		supervisor.join();
	}

	server->shutdown(std::chrono::system_clock::now() + std::chrono::seconds(5));
	::ReleaseMutex(instance);
	::CloseHandle(instance);
	std::println("FOC48SilaServer: stopped");
	return 0;
}
