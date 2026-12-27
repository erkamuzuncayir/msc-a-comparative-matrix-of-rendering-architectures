#pragma once
#include <cstdint>
#include <random>

namespace DP::Common {
/// @brief Deterministic pseudo-random number generator wrapper using std::mt19937.
/// @note Ensures identical, reproducible spatial entity placement, archetype selection,
///       and material distributions across both OOP and DOP benchmark evaluations.
class Random {
public:
	Random() = delete;

	/// @brief Seeds the Mersenne Twister engine with a fixed value for reproducible benchmarks.
	/// @param seed Initial RNG seed (defaults to benchmark baseline 1337).
	static void Seed(const uint32_t seed = 1337) { s_engine.seed(seed); }

	/// @brief Generates a uniformly distributed floating-point number in [min, max].
	/// @param min Lower bound inclusive.
	/// @param max Upper bound inclusive.
	/// @return Generated float value.
	static float RandomFloat(const float min, const float max) {
		return std::uniform_real_distribution<float>(min, max)(s_engine);
	}

	/// @brief Generates a uniformly distributed integer in [0, maxExcl - 1].
	/// @param maxExcl Upper exclusive limit (e.g. container size).
	/// @return Random index; returns 0 if maxExcl == 0 to prevent distribution underflow.
	static size_t RandomSizeT(const size_t maxExcl) {
		if (maxExcl == 0) return 0;
		return std::uniform_int_distribution<size_t>(0, maxExcl - 1)(s_engine);
	}

private:
	inline static std::mt19937 s_engine {1337};
};
} // namespace DP::Common