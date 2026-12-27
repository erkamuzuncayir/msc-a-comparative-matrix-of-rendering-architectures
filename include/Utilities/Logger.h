#pragma once

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <string>

#include "Common/Common.h"

namespace DP::Utilities {
#define DP_LOG_TRACE(msg) DP::Utilities::Logger::Trace(msg, __FILE__, __LINE__)
#define DP_LOG_DEBUG(msg) DP::Utilities::Logger::Debug(msg, __FILE__, __LINE__)
#define DP_LOG_INFO(msg)  DP::Utilities::Logger::Info(msg, __FILE__, __LINE__)
#define DP_LOG_WARN(msg)  DP::Utilities::Logger::Warn(msg, __FILE__, __LINE__)
#define DP_LOG_ERROR(msg) DP::Utilities::Logger::Error(msg, __FILE__, __LINE__)
#ifndef NDEBUG
#define DP_LOG_FATAL(msg)                                                                                              \
	do {                                                                                                               \
		DP::Utilities::Logger::Fatal(msg, __FILE__, __LINE__);                                                         \
		assert(!"FATAL ERROR! Look call stack and engine.log!");                                                       \
	} while (0)
#else
#define DP_LOG_FATAL(msg) DP::Utilities::Logger::Fatal(msg, __FILE__, __LINE__)
#endif

/// @brief Bitmask enumeration defining log severity levels.
enum class LogLevel : uint8_t {
	None  = 0,
	Trace = 1 << 1,
	Debug = 1 << 2,
	Info  = 1 << 3,
	Warn  = 1 << 4,
	Error = 1 << 5,
	Fatal = 1 << 6,
};

inline LogLevel operator|(LogLevel lhs, LogLevel rhs) {
	return static_cast<LogLevel>(static_cast<uint8_t>(lhs) | static_cast<uint8_t>(rhs));
}

inline LogLevel operator&(LogLevel lhs, LogLevel rhs) {
	return static_cast<LogLevel>(static_cast<uint8_t>(lhs) & static_cast<uint8_t>(rhs));
}

inline bool operator!(LogLevel level) { return static_cast<uint8_t>(level) == 0; }

/// @brief Core logging facility supporting console and rolling file output.
class Logger {
public:
	Logger() = delete;

	/// @brief Initializes file logging and sets rotation thresholds.
	/// @param logFilePath Path to the primary log file (default: "logs/engine.log").
	/// @param maxFiles Number of backup log files to retain during rotation.
	/// @param maxFileSizeBytes Maximum size in bytes before triggering rotation (default: 5 MB).
	/// @return ErrorCode::kOk on success, or ErrorCode::kAlreadyInitialized if called multiple times.
	static ErrorCode Initialize(
		const std::string &logFilePath = "logs/engine.log", size_t maxFiles = 5,
		uint64_t maxFileSizeBytes = 5uLL * 1024 * 1024
	);

	/// @brief Flushes pending buffer data and closes the log file stream.
	/// @return ErrorCode::kOk.
	static ErrorCode Shutdown();

	/// @brief Formats and outputs a log message to std::cerr and the log file.
	/// @param level Severity level of the entry.
	/// @param message Text message to record.
	/// @param file Source file name originating the log call.
	/// @param line Source line number originating the log call.
	static void Log(LogLevel level, const std::string &message, const char *file = nullptr, int line = 0);

	static void Trace(const std::string &msg, const char *file = nullptr, const int line = 0) {
		Log(LogLevel::Trace, msg, file, line);
	}

	static void Debug(const std::string &msg, const char *file = nullptr, const int line = 0) {
		Log(LogLevel::Debug, msg, file, line);
	}

	static void Info(const std::string &msg, const char *file = nullptr, const int line = 0) {
		Log(LogLevel::Info, msg, file, line);
	}

	static void Warn(const std::string &msg, const char *file = nullptr, const int line = 0) {
		Log(LogLevel::Warn, msg, file, line);
	}

	static void Error(const std::string &msg, const char *file = nullptr, const int line = 0) {
		Log(LogLevel::Error, msg, file, line);
	}

	static void Fatal(const std::string &msg, const char *file = nullptr, const int line = 0) {
		Log(LogLevel::Fatal, msg, file, line);
	}

private:
	static LogLevel		 s_logLevel;
	static std::ofstream s_file;
	static bool			 s_initialized;
	static std::string	 s_logFilePath;
	static size_t		 s_maxFiles;
	static uint64_t		 s_maxFileSizeBytes;

	static std::string FormatMessage(LogLevel level, const std::string &msg, const char *file, const int line);
	static std::string CurrentTimestampString();

	static bool RotateAtInitialize();
	static void RotateIfNeededLocked();
	static bool RotateNowLocked();
	static void CleanupOldBackupsLocked();
	static std::string BackupFileNameWithTimestampLocked();
};
} // namespace DP::Utilities