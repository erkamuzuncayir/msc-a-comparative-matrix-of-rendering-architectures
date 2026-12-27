#pragma once

#include <glm/glm.hpp>

namespace DP::Graphics {

/**
 * @enum CameraMovement
 * @brief Directional movement vectors for camera translation.
 */
enum class CameraMovement { kForward, kBackward, kLeft, kRight, kUp, kDown };

/**
 * @class Camera
 * @brief Manages 3D view and perspective projection matrices, orientation vectors, and keyboard/mouse navigation.
 */
class Camera {
public:
	Camera();

	void SetAspectRatio(float width, float height);
	void SetPerspective(float fov, float aspect, float near, float far);
	void
	SetLookAt(const glm::vec3 &position, const glm::vec3 &target, const glm::vec3 &up = glm::vec3(0.0f, 1.0f, 0.0f));

	void ProcessKeyboard(CameraMovement direction, float deltaTime, bool sprint = false);
	void ProcessMouseMovement(float xOffset, float yOffset, bool constrainPitch = true);
	void ProcessMouseScroll(float yOffset);

	void Reset(
		const glm::vec3 &position = glm::vec3(0.0f, 70.0f, -300.0f),
		const glm::vec3 &target	  = glm::vec3(0.0f, 35.0f, 0.0f)
	);

	[[nodiscard]] const glm::mat4 &GetViewMatrix() const;
	[[nodiscard]] const glm::mat4 &GetProjectionMatrix() const;
	[[nodiscard]] const glm::vec3 &GetPosition() const;
	[[nodiscard]] float			   GetFOV() const;
	[[nodiscard]] float			   GetAspect() const;
	[[nodiscard]] float			   GetNear() const;
	[[nodiscard]] float			   GetFar() const;
	[[nodiscard]] float			   GetYaw() const;
	[[nodiscard]] float			   GetPitch() const;
	[[nodiscard]] float			   GetMovementSpeed() const;

	void SetPosition(const glm::vec3 &pos);
	void SetYaw(float yaw);
	void SetPitch(float pitch);
	void SetMovementSpeed(float speed);
	void SetMouseSensitivity(float sensitivity);

private:
	void UpdateCameraVectors();
	void UpdateViewMatrix();

	glm::mat4 m_projectionMatrix {1.0f};
	glm::mat4 m_viewMatrix {1.0f};

	glm::vec3 m_position {0.0f, 70.0f, -300.0f};
	glm::vec3 m_front {0.0f, -0.134f, 0.991f};
	glm::vec3 m_up {0.0f, 1.0f, 0.0f};
	glm::vec3 m_right {1.0f, 0.0f, 0.0f};
	glm::vec3 m_worldUp {0.0f, 1.0f, 0.0f};

	float m_yaw {90.0f};
	float m_pitch {-7.7f};
	float m_movementSpeed {60.0f};
	float m_sprintMultiplier {2.5f};
	float m_mouseSensitivity {0.1f};

	float m_fov {45.0f};
	float m_aspect {16.0f / 9.0f};
	float m_near {0.1f};
	float m_far {5000.0f};
};
} // namespace DP::Graphics
