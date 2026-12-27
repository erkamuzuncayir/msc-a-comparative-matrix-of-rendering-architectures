#include "Graphics/Camera.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace DP::Graphics {
Camera::Camera() {
	UpdateCameraVectors();
	SetPerspective(m_fov, m_aspect, m_near, m_far);
}

void Camera::SetAspectRatio(const float width, const float height) {
	m_aspect = width / std::max(1.0f, height);
	SetPerspective(m_fov, m_aspect, m_near, m_far);
}

void Camera::SetPerspective(const float fov, const float aspect, const float near, const float far) {
	m_fov			   = fov;
	m_aspect		   = aspect;
	m_near			   = near;
	m_far			   = far;
	m_projectionMatrix = glm::perspective(glm::radians(fov), aspect, near, far);
	// Invert Y axis for Vulkan clip space coordinates
	m_projectionMatrix[1][1] *= -1.0f;
}

void Camera::SetLookAt(const glm::vec3 &position, const glm::vec3 &target, const glm::vec3 &up) {
	m_position = position;
	m_worldUp  = up;
	if (glm::vec3 direction = target - position; glm::length(direction) > 0.0001f) {
		direction = glm::normalize(direction);
		m_pitch	  = glm::degrees(std::asin(std::clamp(direction.y, -1.0f, 1.0f)));
		m_yaw	  = glm::degrees(std::atan2(direction.z, direction.x));
	}
	UpdateCameraVectors();
}

void Camera::ProcessKeyboard(const CameraMovement direction, const float deltaTime, const bool sprint) {
	const float velocity = m_movementSpeed * deltaTime * (sprint ? m_sprintMultiplier : 1.0f);
	switch (direction) {
		case CameraMovement::kForward: m_position += m_front * velocity; break;
		case CameraMovement::kBackward: m_position -= m_front * velocity; break;
		case CameraMovement::kLeft: m_position += m_right * velocity; break;
		case CameraMovement::kRight: m_position -= m_right * velocity; break;
		case CameraMovement::kUp: m_position += m_worldUp * velocity; break;
		case CameraMovement::kDown: m_position -= m_worldUp * velocity; break;
	}
	UpdateViewMatrix();
}

void Camera::ProcessMouseMovement(float xOffset, float yOffset, const bool constrainPitch) {
	xOffset *= m_mouseSensitivity;
	yOffset *= m_mouseSensitivity;

	m_yaw += xOffset;
	m_pitch += yOffset;

	if (constrainPitch) {
		m_pitch = std::clamp(m_pitch, -89.0f, 89.0f);
	}

	UpdateCameraVectors();
}

void Camera::ProcessMouseScroll(const float yOffset) {
	m_movementSpeed = std::clamp(m_movementSpeed + yOffset * 5.0f, 5.0f, 500.0f);
}

void Camera::Reset(const glm::vec3 &position, const glm::vec3 &target) {
	SetLookAt(position, target, glm::vec3(0.0f, 1.0f, 0.0f));
}

const glm::mat4 &Camera::GetViewMatrix() const { return m_viewMatrix; }
const glm::mat4 &Camera::GetProjectionMatrix() const { return m_projectionMatrix; }
const glm::vec3 &Camera::GetPosition() const { return m_position; }
float			 Camera::GetFOV() const { return m_fov; }
float			 Camera::GetAspect() const { return m_aspect; }
float			 Camera::GetNear() const { return m_near; }
float			 Camera::GetFar() const { return m_far; }
float			 Camera::GetYaw() const { return m_yaw; }
float			 Camera::GetPitch() const { return m_pitch; }
float			 Camera::GetMovementSpeed() const { return m_movementSpeed; }

void Camera::SetPosition(const glm::vec3 &pos) {
	m_position = pos;
	UpdateViewMatrix();
}

void Camera::SetYaw(const float yaw) {
	m_yaw = yaw;
	UpdateCameraVectors();
}

void Camera::SetPitch(const float pitch) {
	m_pitch = std::clamp(pitch, -89.0f, 89.0f);
	UpdateCameraVectors();
}

void Camera::SetMovementSpeed(const float speed) { m_movementSpeed = std::max(0.1f, speed); }
void Camera::SetMouseSensitivity(const float sensitivity) { m_mouseSensitivity = std::max(0.001f, sensitivity); }

void Camera::UpdateCameraVectors() {
	glm::vec3 front;
	front.x = std::cos(glm::radians(m_yaw)) * std::cos(glm::radians(m_pitch));
	front.y = std::sin(glm::radians(m_pitch));
	front.z = std::sin(glm::radians(m_yaw)) * std::cos(glm::radians(m_pitch));
	m_front = glm::normalize(front);
	m_right = glm::normalize(glm::cross(m_front, m_worldUp));
	m_up	= glm::normalize(glm::cross(m_right, m_front));
	UpdateViewMatrix();
}

void Camera::UpdateViewMatrix() { m_viewMatrix = glm::lookAt(m_position, m_position + m_front, m_up); }
} // namespace DP::Graphics