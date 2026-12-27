#pragma once
#include <cstddef>
#include <functional>

namespace DP {
/// @brief Standard engine-wide result and error codes.
/// @note Sentinel values (e.g., kFatalStart, kWarnStart) define severity thresholds
///       used by DP_LOG macros for log level classification via range inequality checks.
enum class ErrorCode {
	kFatalStart,
	kAlreadyInitialized,
	kErrorStart,
	kIOErrorOccurred,
	kFileIsEmpty,
	kWarnStart,
	kDebugStart,
	kTraceStart,
	kOkStart,
	kOk,
};

namespace Utilities {
/// @brief Combines a new value into an existing hash seed using the Golden Ratio multiplier.
/// @details Implements the standard Boost-style hash combination formula (0x9e3779b9)
///          utilized by Vulkan RHI descriptors and pipeline state caching to minimize collisions.
template <typename T> void HashCombine(std::size_t &seed, const T &v) {
	std::hash<T> hasher;
	seed ^= hasher(v) + 0x9e3779b9 + (seed << 6) + (seed >> 2);
}
} // namespace Utilities
} // namespace DP