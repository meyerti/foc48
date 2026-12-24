// Foc48Pipe.hpp - client side of the FOC48 automation pipe.
//
// The GUI (FOC48.exe) owns the camera and the analysis; the SiLA server only
// asks it to do things.  include/SilaBridge.h in the GUI project documents the
// wire format: one UTF-8 line per request, one line per response, fields
// separated by TAB, "OK" or "ERR" first.
//
//   status, progress, frames, experiment, path, duration, uv,
//   set.experiment, set.path, set.duration, uv.on, uv.off,
//   measure.start, measure.stop, last.result
//
// Every method throws foc48::PipeError when the GUI is not running, the pipe
// call fails, or the GUI answered "ERR".
#pragma once

#include <stdexcept>
#include <string>
#include <vector>

namespace foc48 {

class PipeError : public std::runtime_error
{
public:
	using std::runtime_error::runtime_error;
};

class PipeClient
{
public:
	// Default pipe name, must match SilaBridge::DefaultPipeName in the GUI.
	static constexpr const char* kDefaultPipe = "\\\\.\\pipe\\foc48-sila";

	explicit PipeClient(std::string pipeName = kDefaultPipe);

	const std::string& name() const { return pipeName_; }

	// One request/response round trip.  Returns the payload without the "OK"
	// marker ("OK\tpayload" -> "payload").  Throws PipeError on failure.
	std::string call(const std::string& command,
		const std::string& arg = std::string(),
		const std::vector<std::string>& more = std::vector<std::string>()) const;

	// Convenience helpers used by the feature implementation.
	std::string status() const { return call("status"); }
	double progress() const;
	long long frames() const;
	std::vector<std::string> last_result() const;

private:
	std::string pipeName_;
};

}  // namespace foc48
