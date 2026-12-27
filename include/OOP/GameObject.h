#pragma once

#ifdef DP_OOP_CPU
#include "OOP/Components/Renderable.h"
#include "OOP/Components/Transform.h"

#include <cmath>
#include <glm/glm.hpp>
#include <memory>
#include <string>
#include <utility>

namespace DP::OOP {
/**
 * @class GameObject
 * @brief Primary entity node in the OOP scene graph encapsulating transform, renderable component, and hierarchical lifecycle.
 */
class GameObject {
protected:
	std::string								m_name {};
	std::unique_ptr<Components::Transform>	m_pTransform {nullptr};
	std::unique_ptr<Components::Renderable> m_pRenderable {nullptr};
	bool									m_isActive {true};

	glm::vec3 m_basePosition {0.0F};
	uint32_t  m_waveIndex {0};
	float	  m_wavePhase {0.0F};
	float	  m_timeElapsed {0.0F};

public:
	explicit GameObject(std::string name)
		: m_name(std::move(name)), m_pTransform(std::make_unique<Components::Transform>()) {
		m_pTransform->SetOwner(this);
	}

	virtual ~GameObject() = default;

	GameObject(const GameObject &)				  = delete;
	GameObject &operator=(const GameObject &)	  = delete;
	GameObject(GameObject &&) noexcept			  = default;
	GameObject &operator=(GameObject &&) noexcept = default;

	virtual void Update(float deltaTime) {
		// Synchronize animation time with parent if attached
		if ((m_pTransform->GetParent() != nullptr) && (m_pTransform->GetParent()->GetOwner() != nullptr)) {
			m_timeElapsed = m_pTransform->GetParent()->GetOwner()->m_timeElapsed;
		} else {
			m_timeElapsed += deltaTime;
		}

		const float moveX = std::sin((m_timeElapsed * 2.0F) + static_cast<float>(m_waveIndex) * 0.1F) * 0.5F;
		const float moveY = std::cos((m_timeElapsed * 3.0F) + m_wavePhase) * 1.5F;
		m_pTransform->SetPosition(m_basePosition + glm::vec3(moveX, moveY, 0.0F));

		if (m_pRenderable != nullptr) {
			m_pRenderable->Update(deltaTime);
		}
	}

	[[nodiscard]] Components::Transform		  &GetTransform() { return *m_pTransform; }
	[[nodiscard]] const Components::Transform &GetTransform() const { return *m_pTransform; }

	[[nodiscard]] Components::Renderable *GetRenderable() const { return m_pRenderable.get(); }

	void SetRenderable(std::unique_ptr<Components::Renderable> renderable) { m_pRenderable = std::move(renderable); }

	[[nodiscard]] const std::string &GetName() const { return m_name; }
	void							 SetName(const std::string &name) { m_name = name; }
	void							 SetActive(const bool active) { m_isActive = active; }
	[[nodiscard]] bool				 IsActive() const { return m_isActive; }

	// Recursive hierarchy active state traversal (Pointer chasing behavior)
	[[nodiscard]] bool IsActiveInHierarchy() const {
		if (!m_isActive) return false;
		if (m_pTransform->GetParent() && m_pTransform->GetParent()->GetOwner()) {
			return m_pTransform->GetParent()->GetOwner()->IsActiveInHierarchy();
		}
		return true;
	}

	void SetBasePosition(const glm::vec3 &pos) {
		m_basePosition = pos;
		m_pTransform->SetPosition(pos);
	}
	void SetWaveParams(uint32_t index, float phase) {
		m_waveIndex = index;
		m_wavePhase = phase;
	}
};
} // namespace DP::OOP
#endif
