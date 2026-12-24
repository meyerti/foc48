// SilaSession.cpp - SiLA 2 client session of the FOC48 GUI.

#include "SilaSession.hpp"

#include <chrono>
#include <cstdlib>
#include <expected>
#include <format>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include "Text.hpp"
#include "sila/client_context.hpp"

namespace foc48::gui {

namespace {

std::wstring widen_error(const sila::Error& error)
{
	return widen(error.to_string());
}

// "02:03" style duration for the remaining-time hint.
std::wstring remaining_text(const std::optional<std::chrono::nanoseconds>& remaining)
{
	if (!remaining)
		return {};
	const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(*remaining).count();
	return std::format(L"{:02}:{:02}", seconds / 60, seconds % 60);
}

}  // namespace

SilaSession::SilaSession(HWND notify) : notify_(notify)
{
	worker_ = std::jthread([this](std::stop_token stop) { run(stop); });
}

SilaSession::~SilaSession()
{
	Disconnect();
	worker_.request_stop();
	cv_.notify_all();
	if (worker_.joinable())
		worker_.join();
}

bool SilaSession::connected() const
{
	std::lock_guard lock(mutex_);
	return connected_;
}

bool SilaSession::busy() const
{
	std::lock_guard lock(mutex_);
	return busy_;
}

void SilaSession::post(Event kind, std::wstring text, double number, bool flag)
{
	auto* data = new EventData{std::move(text), number, flag};
	if (!::PostMessageW(notify_, WM_SILA_EVENT, static_cast<WPARAM>(kind), reinterpret_cast<LPARAM>(data)))
		delete data;   // window is gone
}

void SilaSession::log(std::wstring text)
{
	post(Event::Log, std::move(text));
}

void SilaSession::enqueue(Job job)
{
	{
		std::lock_guard lock(mutex_);
		jobs_.push_back(std::move(job));
	}
	cv_.notify_all();
}

void SilaSession::run(std::stop_token stop)
{
	for (;;)
	{
		Job job;
		{
			std::unique_lock lock(mutex_);
			cv_.wait(lock, stop, [this] { return !jobs_.empty(); });
			if (jobs_.empty())
				return;          // stop requested and nothing left
			job = std::move(jobs_.front());
			jobs_.pop_front();
			busy_ = true;
		}
		post(Event::Busy, std::wstring(), 0.0, true);
		try
		{
			execute(job);
		}
		catch (const std::exception& e)
		{
			post(Event::Error, widen(e.what()));
		}
		catch (...)
		{
			post(Event::Error, L"unknown failure");
		}
		{
			std::lock_guard lock(mutex_);
			busy_ = false;
		}
		post(Event::Busy, std::wstring(), 0.0, false);
	}
}

// ---------------------------------------------------------------------------
// Public commands: everything is queued, the worker does the gRPC call.
// ---------------------------------------------------------------------------

void SilaSession::Connect(std::string address, std::string uuid)
{
	Job job;
	job.kind = Job::Kind::Connect;
	job.text = std::move(address);
	job.text2 = std::move(uuid);
	enqueue(std::move(job));
}

void SilaSession::Disconnect()
{
	{
		std::lock_guard lock(mutex_);
		if (!connected_ && !channel_)
			return;
		connected_ = false;
	}
	cancel_subscriptions();
	join_subscriptions();
	{
		std::lock_guard lock(mutex_);
		channel_.reset();
	}
	post(Event::Disconnected);
	log(L"disconnected");
}

void SilaSession::SetExperimentName(std::string name)
{
	Job job;
	job.kind = Job::Kind::SetExperimentName;
	job.text = std::move(name);
	enqueue(std::move(job));
}

void SilaSession::SetPath(std::string path)
{
	Job job;
	job.kind = Job::Kind::SetPath;
	job.text = std::move(path);
	enqueue(std::move(job));
}

void SilaSession::SetDuration(double seconds)
{
	Job job;
	job.kind = Job::Kind::SetDuration;
	job.number = seconds;
	enqueue(std::move(job));
}

void SilaSession::StartMeasurement()
{
	Job job;
	job.kind = Job::Kind::StartMeasurement;
	enqueue(std::move(job));
}

void SilaSession::StopMeasurement()
{
	Job job;
	job.kind = Job::Kind::StopMeasurement;
	enqueue(std::move(job));
}

void SilaSession::SetUv(bool on)
{
	Job job;
	job.kind = on ? Job::Kind::UvOn : Job::Kind::UvOff;
	enqueue(std::move(job));
}

void SilaSession::RefreshResult()
{
	Job job;
	job.kind = Job::Kind::RefreshResult;
	enqueue(std::move(job));
}

void SilaSession::execute(const Job& job)
{
	std::shared_ptr<sila::Channel> channel;
	{
		std::lock_guard lock(mutex_);
		channel = channel_;
	}

	if (job.kind == Job::Kind::Connect)
	{
		// A fresh connection replaces the previous one.
		if (channel)
		{
			cancel_subscriptions();
			join_subscriptions();
		}
		auto connected = sila::Channel::connect(job.text, sila::Trust::pin(job.text2));
		if (!connected)
		{
			post(Event::Error, L"connect: " + widen_error(connected.error()));
			return;
		}
		{
			std::lock_guard lock(mutex_);
			channel_ = std::make_shared<sila::Channel>(*connected);
			connected_ = true;
		}
		fc::FOC48ControllerClient client(*channel);
		log(std::format(L"connected to {} (pin {})", widen(job.text), widen(job.text2)));
		post(Event::Connected);
		start_subscriptions(*channel_);
		read_configuration(client);
		read_result(client);
		return;
	}

	if (!channel)
		throw std::runtime_error("not connected to the SiLA server");

	fc::FOC48ControllerClient client(*channel);
	switch (job.kind)
	{
	case Job::Kind::SetExperimentName:
		set_experiment_name(client, job.text);
		break;
	case Job::Kind::SetPath:
		set_path(client, job.text);
		break;
	case Job::Kind::SetDuration:
		set_duration(client, job.number);
		break;
	case Job::Kind::StartMeasurement:
		start_measurement(client);
		break;
	case Job::Kind::StopMeasurement:
		stop_measurement(client);
		break;
	case Job::Kind::UvOn:
		set_uv(client, true);
		break;
	case Job::Kind::UvOff:
		set_uv(client, false);
		break;
	case Job::Kind::RefreshResult:
		read_configuration(client);
		read_result(client);
		break;
	case Job::Kind::Connect:
		break;
	}
}

// ---------------------------------------------------------------------------
// Command helpers (worker thread)
// ---------------------------------------------------------------------------

void SilaSession::set_experiment_name(fc::FOC48ControllerClient& client, const std::string& name)
{
	auto stored = client.SetExperimentName_sync(fc::SetExperimentName_Parameters{.ExperimentName = name});
	if (!stored)
		throw std::runtime_error("SetExperimentName: " + stored.error().to_string());
	{
		std::lock_guard lock(mutex_);
		experiment_ = widen(stored->StoredExperimentName);
	}
	log(L"experiment: " + widen(stored->StoredExperimentName));
	post(Event::Config, configuration_text());
}

void SilaSession::set_path(fc::FOC48ControllerClient& client, const std::string& path)
{
	auto stored = client.SetPath_sync(fc::SetPath_Parameters{.Path = path});
	if (!stored)
		throw std::runtime_error("SetPath: " + stored.error().to_string());
	{
		std::lock_guard lock(mutex_);
		path_ = widen(stored->StoredPath);
	}
	log(L"path: " + widen(stored->StoredPath));
	post(Event::Config, configuration_text());
}

void SilaSession::set_duration(fc::FOC48ControllerClient& client, double seconds)
{
	auto stored = client.SetDuration_sync(fc::SetDuration_Parameters{.Duration = seconds});
	if (!stored)
		throw std::runtime_error("SetDuration: " + stored.error().to_string());
	{
		std::lock_guard lock(mutex_);
		duration_ = stored->StoredDuration;
	}
	log(std::format(L"duration: {:.1f} s", stored->StoredDuration));
	post(Event::Config, configuration_text());
}

void SilaSession::set_uv(fc::FOC48ControllerClient& client, bool on)
{
	bool is_on = false;
	if (on)
	{
		auto result = client.UvOn_sync({});
		if (!result)
			throw std::runtime_error("UvOn: " + result.error().to_string());
		is_on = result->UvIsOn;
	}
	else
	{
		auto result = client.UvOff_sync({});
		if (!result)
			throw std::runtime_error("UvOff: " + result.error().to_string());
		is_on = result->UvIsOn;
	}
	log(std::format(L"UV {}", is_on ? L"on" : L"off"));
	post(Event::UvState, std::wstring(), 0.0, is_on);
}

void SilaSession::stop_measurement(fc::FOC48ControllerClient& client)
{
	auto stopped = client.StopMeasurement_sync({});
	if (!stopped)
		throw std::runtime_error("StopMeasurement: " + stopped.error().to_string());
	log(stopped->Stopped ? L"measurement stopped" : L"measurement was not running");
	post(Event::Status, std::wstring(), 0.0, false);
	post(Event::Progress, std::wstring(), 0.0, false);
	read_result(client);
}

// StartMeasurement is observable: follow its state stream, then read the result.
void SilaSession::start_measurement(fc::FOC48ControllerClient& client)
{
	auto execution = client.StartMeasurement_sync({});
	if (!execution)
		throw std::runtime_error("StartMeasurement: " + execution.error().to_string());

	log(L"measurement started");
	post(Event::Status, L"Measuring", 0.0, true);

	while (auto info = execution->next_info_sync())
	{
		if (!info)
			throw std::runtime_error("StartMeasurement info: " + info.error().to_string());
		if (!*info)
			break;                       // final state reported
		if ((*info)->progress)
			post(Event::Progress, std::wstring(), *(*info)->progress * 100.0, false);
	}

	auto result = execution->result_sync();
	if (!result)
		throw std::runtime_error("StartMeasurement result: " + result.error().to_string());

	log(std::format(L"measurement finished: {} [{}]", widen(result->MeasurementName),
		widen(result->FinalStatus)));
	post(Event::Progress, std::wstring(), 100.0, false);
	post(Event::Status, std::wstring(), 0.0, false);
	read_configuration(client);
	read_result(client);
}

void SilaSession::read_configuration(fc::FOC48ControllerClient& client)
{
	if (auto name = client.Get_ExperimentName_sync(); name)
	{
		std::lock_guard lock(mutex_);
		experiment_ = widen(*name);
	}
	if (auto path = client.Get_Path_sync(); path)
	{
		std::lock_guard lock(mutex_);
		path_ = widen(*path);
	}
	if (auto duration = client.Get_Duration_sync(); duration)
	{
		std::lock_guard lock(mutex_);
		duration_ = *duration;
	}
	post(Event::Config, configuration_text());
}

void SilaSession::read_result(fc::FOC48ControllerClient& client)
{
	auto result = client.Get_LastResult_sync();
	if (!result)
	{
		post(Event::Result, L"no result yet");
		return;
	}
	{
		std::lock_guard lock(mutex_);
		last_csv_ = widen(result->CsvPath);
	}
	const std::wstring text = std::format(
		L"name    : {}\ncsv     : {}\nstats   : {}\nframes  : {}\nstatus  : {}\n"
		L"started : {:04}-{:02}-{:02} {:02}:{:02}:{:02} UTC\n"
		L"finished: {:04}-{:02}-{:02} {:02}:{:02}:{:02} UTC",
		widen(result->MeasurementName), widen(result->CsvPath), widen(result->StatsPath), result->Frames,
		widen(result->Status), result->StartedAt.year, result->StartedAt.month, result->StartedAt.day,
		result->StartedAt.hour, result->StartedAt.minute, result->StartedAt.second, result->FinishedAt.year,
		result->FinishedAt.month, result->FinishedAt.day, result->FinishedAt.hour, result->FinishedAt.minute,
		result->FinishedAt.second);
	post(Event::Result, text);
}

std::wstring SilaSession::configuration_text()
{
	std::lock_guard lock(mutex_);
	return std::format(L"{}\n{}\n{:.1f}", experiment_, path_, duration_);
}

// ---------------------------------------------------------------------------
// Observable properties: Status, Progress and UvState are streamed by the
// server.  Every stream blocks, so each gets its own thread; cancel() is
// thread-safe and ends the stream.
// ---------------------------------------------------------------------------

void SilaSession::start_subscriptions(sila::Channel channel)
{
	status_thread_ = std::jthread([this, channel](std::stop_token) { subscribe_status(channel); });
	progress_thread_ = std::jthread([this, channel](std::stop_token) { subscribe_progress(channel); });
	uv_thread_ = std::jthread([this, channel](std::stop_token) { subscribe_uv(channel); });
}

void SilaSession::subscribe_status(sila::Channel channel)
{
	fc::FOC48ControllerClient client(channel);
	auto stream = client.Subscribe_Status_sync();
	if (!stream)
	{
		post(Event::Error, L"Subscribe_Status: " + widen_error(stream.error()));
		return;
	}
	auto subscription = std::make_shared<sila::Subscription<std::string>>(std::move(*stream));
	{
		std::lock_guard lock(mutex_);
		status_sub_ = subscription;
	}
	for (;;)
	{
		auto value = subscription->next_sync();
		if (!value)
		{
			post(Event::Error, L"Status: " + widen_error(value.error()));
			break;
		}
		if (!*value)
			break;                       // stream ended (cancel or disconnect)
		post(Event::Status, widen(**value));
	}
	std::lock_guard lock(mutex_);
	status_sub_.reset();
}

void SilaSession::subscribe_progress(sila::Channel channel)
{
	fc::FOC48ControllerClient client(channel);
	auto stream = client.Subscribe_Progress_sync();
	if (!stream)
	{
		post(Event::Error, L"Subscribe_Progress: " + widen_error(stream.error()));
		return;
	}
	auto subscription = std::make_shared<sila::Subscription<double>>(std::move(*stream));
	{
		std::lock_guard lock(mutex_);
		progress_sub_ = subscription;
	}
	for (;;)
	{
		auto value = subscription->next_sync();
		if (!value)
		{
			post(Event::Error, L"Progress: " + widen_error(value.error()));
			break;
		}
		if (!*value)
			break;
		post(Event::Progress, std::wstring(), **value, false);
	}
	std::lock_guard lock(mutex_);
	progress_sub_.reset();
}

void SilaSession::subscribe_uv(sila::Channel channel)
{
	fc::FOC48ControllerClient client(channel);
	auto stream = client.Subscribe_UvState_sync();
	if (!stream)
	{
		post(Event::Error, L"Subscribe_UvState: " + widen_error(stream.error()));
		return;
	}
	auto subscription = std::make_shared<sila::Subscription<bool>>(std::move(*stream));
	{
		std::lock_guard lock(mutex_);
		uv_sub_ = subscription;
	}
	for (;;)
	{
		auto value = subscription->next_sync();
		if (!value)
		{
			post(Event::Error, L"UvState: " + widen_error(value.error()));
			break;
		}
		if (!*value)
			break;
		post(Event::UvState, std::wstring(), 0.0, **value);
	}
	std::lock_guard lock(mutex_);
	uv_sub_.reset();
}

void SilaSession::cancel_subscriptions()
{
	std::shared_ptr<sila::Subscription<std::string>> status;
	std::shared_ptr<sila::Subscription<double>> progress;
	std::shared_ptr<sila::Subscription<bool>> uv;
	{
		std::lock_guard lock(mutex_);
		status = status_sub_;
		progress = progress_sub_;
		uv = uv_sub_;
	}
	if (status)
		status->cancel();
	if (progress)
		progress->cancel();
	if (uv)
		uv->cancel();
}

void SilaSession::join_subscriptions()
{
	auto join = [](std::jthread& thread)
	{
		if (!thread.joinable())
			return;
		thread.request_stop();
		thread.join();
	};
	join(status_thread_);
	join(progress_thread_);
	join(uv_thread_);
}

}  // namespace foc48::gui
