// SilaSession.hpp - the SiLA 2 client side of the FOC48 GUI.
//
// The GUI never talks to FOC48.exe directly: it is a pure SiLA 2 client of
// FOC48SilaServer.exe (see sila/README.md).  All gRPC calls are blocking, so
// they run on worker threads and the results are posted to the window as
// WM_SILA_EVENT messages; the GUI thread only draws.
//
// Threads:
//   worker_            one command at a time (connect, set*, start/stop, uv)
//   status_thread_     subscription to the observable property Status
//   progress_thread_   subscription to the observable property Progress
//   uv_thread_         subscription to the observable property UvState
#pragma once

#include <FOC48Controller.sila.hpp>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "sila/channel.hpp"
#include "sila/client_subscription.hpp"
#include "sila/error.hpp"

namespace foc48::gui {

namespace fc = sila::gen::de::meyerti::instruments::foc48_controller::v1;

// wParam: Event, lParam: EventData* (the receiver deletes it).
inline constexpr UINT WM_SILA_EVENT = WM_APP + 300;

enum class Event : WPARAM
{
	Connected = 1,
	Disconnected,
	Error,
	Status,
	Progress,
	UvState,
	Config,
	Result,
	Log,
	Busy,
};

struct EventData
{
	std::wstring text;
	double number = 0.0;
	bool flag = false;
};

class SilaSession
{
public:
	explicit SilaSession(HWND notify);
	~SilaSession();

	SilaSession(const SilaSession&) = delete;
	SilaSession& operator=(const SilaSession&) = delete;

	// Queues the connection; the result arrives as Connected or Error.
	void Connect(std::string address, std::string uuid);
	void Disconnect();

	[[nodiscard]] bool connected() const;
	[[nodiscard]] bool busy() const;

	// Commands; each one posts Busy(true), the result and Busy(false).
	void SetExperimentName(std::string name);
	void SetPath(std::string path);
	void SetDuration(double seconds);
	void StartMeasurement();
	void StopMeasurement();
	void SetUv(bool on);
	void RefreshResult();

private:
	struct Job
	{
		enum class Kind
		{
			Connect,
			SetExperimentName,
			SetPath,
			SetDuration,
			StartMeasurement,
			StopMeasurement,
			UvOn,
			UvOff,
			RefreshResult,
		};

		Kind kind = Kind::RefreshResult;
		std::string text;
		std::string text2;      // Connect: the server UUID
		double number = 0.0;
	};

	void post(Event kind, std::wstring text = std::wstring(), double number = 0.0, bool flag = false);
	void enqueue(Job job);
	void run(std::stop_token stop);
	void execute(const Job& job);

	// Observable properties: each runs in its own thread (blocking streams).
	void start_subscriptions(sila::Channel channel);
	void subscribe_status(sila::Channel channel);
	void subscribe_progress(sila::Channel channel);
	void subscribe_uv(sila::Channel channel);
	void cancel_subscriptions();
	void join_subscriptions();

	// Helpers used by execute(); they throw sila::SilaException/pipe errors.
	void set_experiment_name(fc::FOC48ControllerClient& client, const std::string& name);
	void set_path(fc::FOC48ControllerClient& client, const std::string& path);
	void set_duration(fc::FOC48ControllerClient& client, double seconds);
	void start_measurement(fc::FOC48ControllerClient& client);
	void stop_measurement(fc::FOC48ControllerClient& client);
	void set_uv(fc::FOC48ControllerClient& client, bool on);
	void read_configuration(fc::FOC48ControllerClient& client);
	void read_result(fc::FOC48ControllerClient& client);
	std::wstring configuration_text();

	void log(std::wstring text);

	HWND notify_ = nullptr;

	mutable std::mutex mutex_;
	std::condition_variable_any cv_;
	std::deque<Job> jobs_;
	std::jthread worker_;
	bool connected_ = false;
	bool busy_ = false;

	std::shared_ptr<sila::Channel> channel_;
	std::shared_ptr<sila::Subscription<std::string>> status_sub_;
	std::shared_ptr<sila::Subscription<double>> progress_sub_;
	std::shared_ptr<sila::Subscription<bool>> uv_sub_;
	std::jthread status_thread_;
	std::jthread progress_thread_;
	std::jthread uv_thread_;
	std::wstring experiment_;
	std::wstring path_;
	std::wstring last_csv_;
	double duration_ = 0.0;
};

}  // namespace foc48::gui
