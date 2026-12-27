#pragma once

#include <filesystem>
#include <fstream>
#include <vector>

#include "Logger.h"

namespace DP::Utilities {
/// @brief Static helper utilities for file I/O operations.
class IOUtilities {
public:
	IOUtilities() = delete;

	/// @brief Reads an entire binary file into a byte buffer.
	/// @param path Filesystem path of the file to load.
	/// @param buffer Destination buffer resized to match the file size.
	/// @return ErrorCode::kOk on success, or an appropriate error code on failure.
	static ErrorCode ReadBinaryFile(const std::filesystem::path &path, std::vector<char> &buffer) {
		std::ifstream file(path, std::ios::ate | std::ios::binary);

		if (!file.is_open()) {
			DP_LOG_ERROR("Failed to open file: " + path.string());
			return ErrorCode::kIOErrorOccurred;
		}

		const std::streampos fileSize = file.tellg();
		if (fileSize == -1) {
			DP_LOG_ERROR("Failed to read file size.");
			return ErrorCode::kIOErrorOccurred;
		}

		if (fileSize == 0) {
			buffer.clear();
			return ErrorCode::kFileIsEmpty;
		}

		try {
			buffer.resize(fileSize);
		} catch (const std::bad_alloc &) {
			DP_LOG_ERROR("Not enough memory to load file.");
			return ErrorCode::kIOErrorOccurred;
		}

		file.seekg(0);
		file.read(buffer.data(), fileSize);

		if (!file || file.gcount() != fileSize) {
			DP_LOG_ERROR("File read failed or incomplete.");
			return ErrorCode::kIOErrorOccurred;
		}

		return ErrorCode::kOk;
	}
};
} // namespace DP::Utilities
