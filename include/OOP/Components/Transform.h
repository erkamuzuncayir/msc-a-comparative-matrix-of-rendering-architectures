#pragma once

#ifdef DP_OOP_CPU

#include <algorithm>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <vector>

namespace DP::OOP {
class GameObject;
}

namespace DP::OOP::Components {

/**
 * @class Transform
 * @brief Spatial transform component maintaining local/world transformation matrices and parent-child scene graph relationships.
 */
class Transform {
	glm::vec3 m_position {0.0F, 0.0F, 0.0F};
	glm::vec3 m_rotation {0.0F, 0.0F, 0.0F};
	glm::vec3 m_scale {1.0F, 1.0F, 1.0F};

	GameObject				*m_owner {nullptr};
	Transform				*m_pParent {nullptr};
	std::vector<Transform *> m_children;
	mutable glm::mat4		 m_localMatrix {1.0F};
	mutable glm::mat4		 m_worldMatrix {1.0F};
	mutable bool			 m_isDirty {true};

public:
	Transform() = default;
	Transform(const Transform &)            = delete;
	Transform &operator=(const Transform &) = delete;
	Transform(Transform &&)                 = delete;
	Transform &operator=(Transform &&)      = delete;
	~Transform() {
		if (m_pParent) {
			auto &siblings = m_pParent->m_children;
			siblings.erase(std::remove(siblings.begin(), siblings.end(), this), siblings.end());
			m_pParent = nullptr;
		}
		for (auto *child : m_children) {
			if (child) child->m_pParent = nullptr;
		}
		m_children.clear();
	}

	void		SetOwner(GameObject *owner) { m_owner = owner; }
	[[nodiscard]] GameObject *GetOwner() const { return m_owner; }

	void SetPosition(const glm::vec3 &pos) {
		m_position = pos;
		m_isDirty  = true;
	}

	void SetRotation(const glm::vec3 &rot) {
		m_rotation = rot;
		m_isDirty  = true;
	}

	void SetScale(const glm::vec3 &scl) {
		m_scale	  = scl;
		m_isDirty = true;
	}

	[[nodiscard]] const glm::vec3 &GetPosition() const { return m_position; }
	[[nodiscard]] const glm::vec3 &GetRotation() const { return m_rotation; }
	[[nodiscard]] const glm::vec3 &GetScale() const { return m_scale; }

	void SetParent(Transform *parent) {
		if (m_pParent == parent) return;
		if (m_pParent) {
			auto &siblings = m_pParent->m_children;
			siblings.erase(std::remove(siblings.begin(), siblings.end(), this), siblings.end());
		}
		m_pParent = parent;
		if (nullptr != m_pParent) {
			m_pParent->m_children.push_back(this);
		}
		m_isDirty = true;
	}
	[[nodiscard]] Transform					   *GetParent() const { return m_pParent; }
	[[nodiscard]] const std::vector<Transform *> &GetChildren() const { return m_children; }

	[[nodiscard]] const glm::mat4 &GetLocalMatrix() const {
		if (m_isDirty) {
			glm::mat4 transform {1.0F};
			transform = glm::translate(transform, m_position);

			transform = glm::rotate(transform, glm::radians(m_rotation.x), glm::vec3(1.0F, 0.0F, 0.0F));
			transform = glm::rotate(transform, glm::radians(m_rotation.y), glm::vec3(0.0F, 1.0F, 0.0F));
			transform = glm::rotate(transform, glm::radians(m_rotation.z), glm::vec3(0.0F, 0.0F, 1.0F));

			transform = glm::scale(transform, m_scale);

			m_localMatrix = transform;
			m_isDirty	  = false;
		}
		return m_localMatrix;
	}

	[[nodiscard]] const glm::mat4 &GetModelMatrix() const {
		// Traditional OOP Scene Graph hierarchy traversal (pointer chasing)
		if (nullptr != m_pParent) {
			m_worldMatrix = m_pParent->GetModelMatrix() * GetLocalMatrix();
		} else {
			m_worldMatrix = GetLocalMatrix();
		}
		return m_worldMatrix;
	}

	[[nodiscard]] const glm::mat4 &GetWorldMatrix() const { return GetModelMatrix(); }
};
} // namespace DP::OOP::Components
#endif
