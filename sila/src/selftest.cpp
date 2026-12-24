// selftest.cpp - minimal SiLA 2 client for the FOC48SilaServer.
//
//   foc48-sila-selftest <host:port> <server-uuid> [duration]
//
// Reads the configuration properties, then runs one short measurement and
// prints its progress.  It exists to prove the whole chain works:
//
//   scheduler/GUI -> SiLA 2 (this client) -> FOC48SilaServer -> pipe -> FOC48.exe
//
// Nothing here is used by the laboratory at runtime.
#include <FOC48Controller.sila.hpp>

#include <chrono>
#include <cstdlib>
#include <expected>
#include <print>
#include <string>
#include <utility>

#include "sila/channel.hpp"
#include "sila/error.hpp"

namespace fc = sila::gen::de::meyerti::instruments::foc48_controller::v1;

namespace {

// Synchronous client calls return std::expected<T, sila::Error>.
template <class T>
T expect(std::expected<T, sila::Error> value, const char* what)
{
	if (!value)
	{
		std::println(stderr, "{}: {}", what, value.error().to_string());
		std::exit(1);
	}
	return *std::move(value);
}

}  // namespace

int main(int argc, char** argv)
{
	if (argc < 3)
	{
		std::println(stderr, "usage: foc48-sila-selftest <host:port> <server-uuid> [duration]");
		return 2;
	}

	const double duration = argc > 3 ? std::atof(argv[3]) : 5.0;

	auto channel = sila::Channel::connect(argv[1], sila::Trust::pin(argv[2]));
	if (!channel)
	{
		std::println(stderr, "connect: {}", channel.error().to_string());
		return 1;
	}
	const fc::FOC48ControllerClient client(*channel);

	std::println("experiment : {}", expect(client.Get_ExperimentName_sync(), "Get_ExperimentName"));
	std::println("path       : {}", expect(client.Get_Path_sync(), "Get_Path"));
	std::println("duration   : {:.1f} s", expect(client.Get_Duration_sync(), "Get_Duration"));

	std::println("set duration {:.1f} s -> {:.1f} s", duration,
		expect(client.SetDuration_sync({.Duration = duration}), "SetDuration").StoredDuration);
	std::println("set experiment 'silatest' -> {}", 
		expect(client.SetExperimentName_sync({.ExperimentName = "silatest"}), "SetExperimentName")
			.StoredExperimentName);

	auto run = expect(client.StartMeasurement_sync({}), "StartMeasurement");
	while (auto info = run->next_info_sync())
	{
		std::println("progress   : {:5.1f} %  (state {})", 100.0 * info->progress.value_or(0.0),
			static_cast<int>(info->state));
	}
	const auto result = expect(run->result_sync(), "StartMeasurement result");
	std::println("measurement: {} [{}]", result.MeasurementName, result.FinalStatus);
	std::println("csv        : {}", result.CsvPath);

	if (const auto last = client.Get_LastResult_sync(); last)
		std::println("last result: {} frames, {:04}-{:02}-{:02} {:02}:{:02}:{:02} UTC",
			last->Frames, last->FinishedAt.year, last->FinishedAt.month, last->FinishedAt.day,
			last->FinishedAt.hour, last->FinishedAt.minute, last->FinishedAt.second);
	else
		std::println(stderr, "Get_LastResult: {}", last.error().to_string());

	return 0;
}
