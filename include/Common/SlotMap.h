#pragma once
#include <cstdint>
#include <format>
#include <functional>
#include <vector>

#include "Utilities/Logger.h"

namespace DP::Common {
/// @brief Maximum supported slots per map (2^24 - 1 = 16,777,215), constrained by the 24-bit handle index.
constexpr static uint32_t kMaxCapacity = 0xFFFFFF;

/// @brief Generational handle providing safe, non-owning references to SlotMap resources.
/// @details Packs a 24-bit slot index and an 8-bit generation counter into 32 bits.
///          Prevents the ABA problem and dangling handle access when slots are recycled.
struct SlotHandle {
	static constexpr uint32_t kInvalidIndex = kMaxCapacity;

	// 24 bits for up to 16.7M elements; 8 bits for 256 generational lifecycles per slot
	uint32_t index : 24;
	uint32_t generation : 8;

	SlotHandle() : index(kInvalidIndex), generation(0) {}

	SlotHandle(const uint32_t idx, const uint32_t gen) : index(idx), generation(gen) {}

	bool IsValid() const { return index != kInvalidIndex; }

	bool operator==(const SlotHandle &other) const { return index == other.index && generation == other.generation; }
	bool operator!=(const SlotHandle &other) const { return !(*this == other); }

	bool operator<(const SlotHandle &other) const {
		if (index != other.index) {
			return index < other.index;
		}
		return generation < other.generation;
	}
};

/// @brief Generational arena allocator offering O(1) insertion, deletion, and lookup.
/// @details Used by VulkanRHI to manage GPU resources (buffers, textures, pipelines)
///          without pointer invalidation during dynamic reallocations.
/// @tparam T The stored resource type.
template <typename T> class SlotMap {
public:
	/// @brief Inserts an item by move, recycling an empty slot or expanding the dense storage.
	/// @return Valid SlotHandle tied to the allocated slot and its current generation.
	SlotHandle Add(T &&item) {
		if (!m_freeList.empty()) {
			const uint32_t index = m_freeList.back();
			m_freeList.pop_back();
			m_slots[index].item	  = std::move(item);
			m_slots[index].active = true;
			return {index, m_slots[index].generation};
		}

		const auto index = static_cast<uint32_t>(m_slots.size());
		if (index >= kMaxCapacity) {
			DP_LOG_FATAL(std::format("SlotMap capacity exceeded! (Max {})", kMaxCapacity));
		}

		m_slots.push_back(Slot {.item = std::move(item), .active = true, .generation = 0});
		return {index, 0};
	}

	/// @brief Inserts an item by copy, recycling an empty slot or expanding the dense storage.
	/// @return Valid SlotHandle tied to the allocated slot and its current generation.
	SlotHandle Add(const T &item) {
		if (!m_freeList.empty()) {
			const uint32_t index = m_freeList.back();
			m_freeList.pop_back();
			m_slots[index].item	  = item;
			m_slots[index].active = true;
			return {index, m_slots[index].generation};
		}

		const auto index = static_cast<uint32_t>(m_slots.size());
		if (index >= kMaxCapacity) {
			DP_LOG_FATAL(std::format("SlotMap capacity exceeded! (Max {})", kMaxCapacity));
		}

		m_slots.push_back(Slot {.item = item, .active = true, .generation = 0});
		return {index, 0};
	}

	/// @brief Deactivates the slot and increments its generation counter, invalidating existing handles.
	/// @param handle Handle of the item to release.
	void Remove(SlotHandle handle) {
		if (!Has(handle)) {
			return;
		}

		m_slots[handle.index].item	 = T {};
		m_slots[handle.index].active = false;
		++m_slots[handle.index].generation;
		m_freeList.push_back(handle.index);
	}

	/// @brief Checks whether the handle points to an active slot with a matching generation counter.
	bool Has(SlotHandle handle) const {
		if (handle.index >= m_slots.size()) {
			return false;
		}
		const auto &slot = m_slots[handle.index];

		return slot.active && slot.generation == handle.generation;
	}

	/// @brief Retrieves a mutable reference to the resource. Terminates via DP_LOG_FATAL if handle is stale.
	T &Get(SlotHandle handle) {
		if (!Has(handle)) {
			DP_LOG_FATAL("Invalid handle or resource already destroyed!");
		}
		return m_slots[handle.index].item;
	}

	/// @brief Retrieves an immutable reference to the resource. Terminates via DP_LOG_FATAL if handle is stale.
	const T &Get(SlotHandle handle) const {
		if (!Has(handle)) {
			DP_LOG_FATAL("Invalid handle or resource already destroyed!");
		}
		return m_slots[handle.index].item;
	}

	void ForEach(const std::function<void(T &)> &func) {
		for (auto &slot : m_slots) {
			if (slot.active) {
				func(slot.item);
			}
		}
	}

	void Clear() {
		m_slots.clear();
		m_freeList.clear();
	}

private:
	struct Slot {
		T		item;
		bool	active	   = false;
		uint8_t generation = 0;
	};

	std::vector<Slot>	  m_slots;
	std::vector<uint32_t> m_freeList;
};
} // namespace DP::Common

template <> struct std::hash<DP::Common::SlotHandle> {
	std::size_t operator()(const DP::Common::SlotHandle &handle) const noexcept {
		const uint32_t packedValue =
			(static_cast<uint32_t>(handle.generation) << static_cast<uint32_t>(24)) | handle.index;
		return std::hash<uint32_t> {}(packedValue);
	}
};
