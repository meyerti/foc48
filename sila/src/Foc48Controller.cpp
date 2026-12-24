// Foc48Controller.cpp - SiLA 2 feature implementation for the FOC48 imager.

#include "Foc48Controller.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <format>
#include <optional>
#include <print>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "sila/blocking.hpp"
#include "sila/cancellation.hpp"
#include "sila/error.hpp"

namespace foc48 {

namespace {

using namespace std::chrono_literals;

// Result of one pipe round trip (see Foc48Pipe.hpp).
struct Outcome
{
	bool ok = false;
	std::string payload;
	std::string error;
};

// Runs one request against the GUI.  Called on the blocking pool.
Outcome run_pipe(const std::shared_ptr<PipeClient>& pipe, const std::string& command, const std::string& arg = {})
{
	try
	{
		return Outcome{true, pipe->call(command, arg), std::string()};
	}
	catch (const std::exception& e)
	{
		return Outcome{false, std::string(), e.what()};
	}
}

bool contains(const std::string& haystack, std::string_view needle)
{
	return haystack.find(needle) != std::string::npos;
}

// Maps the GUI's human readable error to the defined execution errors of the
// feature definition; anything unknown becomes an UndefinedExecutionError.
sila::Error start_error(const std::string& message)
{
	using Error = fc::DefinedExecutionErrorId;
	if (contains(message, "already running"))
		return fc::make_error(Error::MeasurementAlreadyRunning, message);
	if (contains(message, "camera"))
		return fc::make_error(Error::CameraNotReady, message);
	if (contains(message, "path"))
		return fc::make_error(Error::InvalidConfiguration, message);
	return sila::UndefinedExecutionError{message};
}

sila::Error path_error(const std::string& message)
{
	using Error = fc::DefinedExecutionErrorId;
	if (contains(message, "create") || contains(message, "could not"))
		return fc::make_error(Error::OutputError, message);
	return fc::make_error(Error::InvalidPath, message);
}

// Unix seconds -> SiLA Timestamp (UTC).  0 becomes the default timestamp.
sila::Timestamp to_timestamp(double unix_seconds)
{
	sila::Timestamp ts;
	if (unix_seconds <= 0.0)
		return ts;
	const std::time_t t = static_cast<std::time_t>(unix_seconds);
	std::tm utc{};
	gmtime_s(&utc, &t);
	ts.year = static_cast<std::uint32_t>(utc.tm_year + 1900);
	ts.month = static_cast<std::uint32_t>(utc.tm_mon + 1);
	ts.day = static_cast<std::uint32_t>(utc.tm_mday);
	ts.hour = static_cast<std::uint32_t>(utc.tm_hour);
	ts.minute = static_cast<std::uint32_t>(utc.tm_min);
	ts.second = static_cast<std::uint32_t>(utc.tm_sec);
	ts.millisecond = static_cast<std::uint32_t>((unix_seconds - static_cast<double>(t)) * 1000.0);
	return ts;
}

// "C:\labhub\FOC48_DATA\exp\20261224a" -> "20261224a"
std::string file_stem(const std::string& path)
{
	const std::size_t slash = path.find_last_of("\\/");
	std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
	const std::size_t dot = name.find_last_of('.');
	if (dot != std::string::npos)
		name.erase(dot);
	return name;
}

// Splits a pipe payload into its TAB separated fields.
std::vector<std::string> split_tabs(const std::string& payload)
{
	std::vector<std::string> fields;
	std::string field;
	std::istringstream in(payload);
	while (std::getline(in, field, '\t'))
		fields.push_back(field);
	return fields;
}

}  // namespace

Foc48Controller::Foc48Controller(std::shared_ptr<PipeClient> pipe) : pipe_(std::move(pipe))
{
	// Observable properties start with a defined value; the poller refreshes
	// them from the GUI as soon as it answers.
	Status_value.set(std::string("Idle"));
	Progress_value.set(0.0);
	UvState_value.set(false);
	poller_ = std::jthread([this](std::stop_token stop) {
		while (!stop.stop_requested())
		{
			poll();
			std::this_thread::sleep_for(1s);
		}
	});
}

Foc48Controller::~Foc48Controller()
{
	if (poller_.joinable())
	{
		poller_.request_stop();
		poller_.join();
	}
}

// Keeps Status/Progress/UvState in sync with the GUI.  A missing GUI is not an
// error: the last known values stay and the client sees the last state.
void Foc48Controller::poll()
{
	try
	{
		Status_value.set_if_changed(pipe_->status());
		Progress_value.set_if_changed(pipe_->progress());
		UvState_value.set_if_changed(pipe_->call("uv") == "1");
	}
	catch (const std::exception&)
	{
		// GUI not running (yet) - keep the current values.
	}
}

// ---------------------------------------------------------------------------
// Commands
// ---------------------------------------------------------------------------

sila::Task<fc::StartMeasurement_Responses> Foc48Controller::StartMeasurement(
	fc::StartMeasurement_Parameters /*parameters*/,
	sila::ObservableCommandContext<fc::StartMeasurement_IntermediateResponses>& context)
{
	using Error = fc::DefinedExecutionErrorId;

	// The GUI starts the camera and arms the stop timer for the configured
	// duration; the call returns as soon as the measurement runs.
	const Outcome started = co_await sila::blocking(
		[pipe = pipe_](sila::CancellationToken) { return run_pipe(pipe, "measure.start"); },
		context.cancellation_token());
	if (!started.ok)
		co_return std::unexpected(start_error(started.error));

	context.set_running();

	// Follow the run: status, progress and the frame counter once per second.
	for (;;)
	{
		const Outcome poll = co_await sila::blocking(
			[pipe = pipe_](sila::CancellationToken) {
				Outcome out;
				try
				{
					out.payload = std::format("{}\t{}\t{}", pipe->status(), pipe->progress(), pipe->frames());
					out.ok = true;
				}
				catch (const std::exception& e)
				{
					out.error = e.what();
				}
				return out;
			},
			context.cancellation_token());
		if (!poll.ok)
			co_return std::unexpected(sila::UndefinedExecutionError{poll.error});

		std::string status;
		std::string progress_text;
		std::string frames_text;
		{
			std::istringstream in(poll.payload);
			std::getline(in, status, '\t');
			std::getline(in, progress_text, '\t');
			std::getline(in, frames_text, '\t');
		}
		const double progress = std::atof(progress_text.c_str());
		const long long frames = std::atoll(frames_text.c_str());

		context.report_progress(std::clamp(progress / 100.0, 0.0, 1.0));
		context.send_intermediate(fc::StartMeasurement_IntermediateResponses{
			.ProgressPercent = std::clamp(progress, 0.0, 100.0), .Frames = frames });

		if (status != "Measuring")
			break;

		co_await context.sleep_for(1s);   // throws sila::Cancelled on cancel/shutdown
	}

	// The GUI saved the files and knows the result.
	const Outcome result = co_await sila::blocking(
		[pipe = pipe_](sila::CancellationToken) { return run_pipe(pipe, "last.result"); },
		context.cancellation_token());
	if (!result.ok)
		co_return std::unexpected(fc::make_error(Error::OutputError, result.error));

	const std::vector<std::string> f = split_tabs(result.payload);
	co_return fc::StartMeasurement_Responses{
		.MeasurementName = file_stem(f[0]),
		.CsvPath = f[1],
		.FinalStatus = f.size() > 6 ? f[6] : std::string("Unknown") };
}

sila::Task<fc::StopMeasurement_Responses> Foc48Controller::StopMeasurement(
	fc::StopMeasurement_Parameters /*parameters*/, sila::CallContext& context)
{
	const Outcome stopped = co_await sila::blocking(
		[pipe = pipe_](sila::CancellationToken) { return run_pipe(pipe, "measure.stop"); },
		context.cancellation_token());
	if (!stopped.ok)
	{
		if (contains(stopped.error, "no measurement"))
			co_return std::unexpected(fc::make_error(fc::DefinedExecutionErrorId::NoMeasurementRunning, stopped.error));
		co_return std::unexpected(sila::UndefinedExecutionError{stopped.error});
	}
	co_return fc::StopMeasurement_Responses{.Stopped = true};
}

sila::Task<fc::UvOn_Responses> Foc48Controller::UvOn(fc::UvOn_Parameters /*parameters*/,
	sila::CallContext& context)
{
	const Outcome on = co_await sila::blocking(
		[pipe = pipe_](sila::CancellationToken) { return run_pipe(pipe, "uv.on"); },
		context.cancellation_token());
	if (!on.ok)
		co_return std::unexpected(fc::make_error(
			fc::DefinedExecutionErrorId::StimulationBoardNotAvailable, on.error));
	co_return fc::UvOn_Responses{.UvIsOn = on.payload == "1"};
}

sila::Task<fc::UvOff_Responses> Foc48Controller::UvOff(fc::UvOff_Parameters /*parameters*/,
	sila::CallContext& context)
{
	const Outcome off = co_await sila::blocking(
		[pipe = pipe_](sila::CancellationToken) { return run_pipe(pipe, "uv.off"); },
		context.cancellation_token());
	if (!off.ok)
		co_return std::unexpected(fc::make_error(
			fc::DefinedExecutionErrorId::StimulationBoardNotAvailable, off.error));
	co_return fc::UvOff_Responses{.UvIsOn = off.payload == "1"};
}

// ---------------------------------------------------------------------------
// Configuration commands: they only change what the next measurement uses.
// ---------------------------------------------------------------------------

sila::Task<fc::SetExperimentName_Responses> Foc48Controller::SetExperimentName(
	fc::SetExperimentName_Parameters parameters, sila::CallContext& context)
{
	const Outcome o = co_await sila::blocking(
		[pipe = pipe_, name = parameters.ExperimentName](sila::CancellationToken) {
			return run_pipe(pipe, "set.experiment", name);
		},
		context.cancellation_token());
	if (!o.ok)
		co_return std::unexpected(fc::make_error(fc::DefinedExecutionErrorId::InvalidInput, o.error));
	co_return fc::SetExperimentName_Responses{.StoredExperimentName = o.payload};
}

sila::Task<fc::SetPath_Responses> Foc48Controller::SetPath(fc::SetPath_Parameters parameters,
	sila::CallContext& context)
{
	const Outcome o = co_await sila::blocking(
		[pipe = pipe_, path = parameters.Path](sila::CancellationToken) {
			return run_pipe(pipe, "set.path", path);
		},
		context.cancellation_token());
	if (!o.ok)
		co_return std::unexpected(path_error(o.error));
	co_return fc::SetPath_Responses{.StoredPath = o.payload};
}

sila::Task<fc::SetDuration_Responses> Foc48Controller::SetDuration(fc::SetDuration_Parameters parameters,
	sila::CallContext& context)
{
	const Outcome o = co_await sila::blocking(
		[pipe = pipe_, seconds = std::format("{}", parameters.Duration)](sila::CancellationToken) {
			return run_pipe(pipe, "set.duration", seconds);
		},
		context.cancellation_token());
	if (!o.ok)
		co_return std::unexpected(fc::make_error(fc::DefinedExecutionErrorId::InvalidDuration, o.error));
	co_return fc::SetDuration_Responses{.StoredDuration = std::atof(o.payload.c_str())};
}

// ---------------------------------------------------------------------------
// Properties.  The generated base already exposes Status_value, Progress_value
// and UvState_value (observable); the getters below read through the pipe.
// ---------------------------------------------------------------------------

sila::Task<fc::ExperimentName_Response> Foc48Controller::Get_ExperimentName(sila::CallContext& context)
{
	const Outcome o = co_await sila::blocking(
		[pipe = pipe_](sila::CancellationToken) { return run_pipe(pipe, "experiment"); },
		context.cancellation_token());
	if (!o.ok)
		co_return std::unexpected(sila::UndefinedExecutionError{o.error});
	co_return o.payload;
}

sila::Task<fc::Path_Response> Foc48Controller::Get_Path(sila::CallContext& context)
{
	const Outcome o = co_await sila::blocking(
		[pipe = pipe_](sila::CancellationToken) { return run_pipe(pipe, "path"); },
		context.cancellation_token());
	if (!o.ok)
		co_return std::unexpected(sila::UndefinedExecutionError{o.error});
	co_return o.payload;
}

sila::Task<fc::Duration_Response> Foc48Controller::Get_Duration(sila::CallContext& context)
{
	const Outcome o = co_await sila::blocking(
		[pipe = pipe_](sila::CancellationToken) { return run_pipe(pipe, "duration"); },
		context.cancellation_token());
	if (!o.ok)
		co_return std::unexpected(sila::UndefinedExecutionError{o.error});
	co_return std::atof(o.payload.c_str());
}

sila::Task<fc::LastResult_Response> Foc48Controller::Get_LastResult(sila::CallContext& context)
{
	const Outcome o = co_await sila::blocking(
		[pipe = pipe_](sila::CancellationToken) { return run_pipe(pipe, "last.result"); },
		context.cancellation_token());
	if (!o.ok)
		co_return std::unexpected(sila::UndefinedExecutionError{o.error});

	const std::vector<std::string> f = split_tabs(o.payload);
	auto field = [&f](std::size_t i) { return i < f.size() ? f[i] : std::string(); };

	co_return fc::MeasurementResult{
		.MeasurementName = file_stem(field(0)),
		.CsvPath = field(1),
		.StatsPath = field(2),
		.StartedAt = to_timestamp(std::atof(field(3).c_str())),
		.FinishedAt = to_timestamp(std::atof(field(4).c_str())),
		.Frames = std::atoll(field(5).c_str()),
		.Status = field(6)};
}

}  // namespace foc48
