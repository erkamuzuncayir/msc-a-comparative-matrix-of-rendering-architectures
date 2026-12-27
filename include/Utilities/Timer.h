#pragma once
#include <chrono>

namespace DP::Utilities {
/// @brief High-precision monotonic timer for frame delta and simulation tracking.
/// @note Uses std::chrono::steady_clock to prevent temporal distortion from OS clock adjustments.
class Timer {
public:
	Timer();
	Timer(const Timer &)			= delete;
	Timer &operator=(const Timer &) = delete;
	Timer(Timer &&)					= delete;
	Timer &operator=(Timer &&)		= delete;

	~Timer() = default;

	/// @brief Returns total active running time in seconds (excluding paused periods).
	[[nodiscard]] float TotalTime() const;

	/// @brief Returns elapsed time between the last two Tick() calls in seconds.
	[[nodiscard]] float DeltaTime() const;

	/// @brief Resets the timer baseline and clears accumulated paused duration.
	void Reset();

	/// @brief Resumes the timer and accumulates the elapsed paused duration into m_pausedTimeSum.
	void Start();

	/// @brief Pauses the timer, recording the stop timestamp.
	void Stop();

	/// @brief Advances the clock by one frame, updating delta time. Call once per frame loop.
	void Tick();

private:
	std::chrono::steady_clock::time_point m_baseTime;
	std::chrono::steady_clock::time_point m_stopTime;
	std::chrono::steady_clock::time_point m_prevTime;
	std::chrono::steady_clock::duration	  m_pausedTimeSum;

	double m_deltaTime {0.0};
	bool   m_stopped {false};
};
} // namespace DP::Utilities
