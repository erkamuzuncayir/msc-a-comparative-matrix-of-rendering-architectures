#pragma once
#include <GLFW/glfw3.h>

#include "Core/AssetManager.h"
#include "Core/Types.h"
#include "Graphics/Renderer.h"
#include "Utilities/Timer.h"

#include <array>

namespace DP::Core {

/**
 * @brief Manages the main application lifecycle, window management, and frame loop.
 */
class Application {
public:
	Application() = default;
	~Application() = default;

	/**
	 * @brief Initializes window subsystem, asset manager, and renderer.
	 */
	void Initialize();

	/**
	 * @brief Shuts down renderer, GLFW window, and exports benchmark metrics.
	 */
	void Shutdown();

	/**
	 * @brief Runs the main loop handling input, timing, updates, and frame rendering.
	 */
	void Run();

private:
	/**
	 * @brief Polls and processes keyboard and mouse inputs for camera navigation and actions.
	 * @param deltaTime Elapsed time in seconds since the previous frame.
	 */
	void ProcessInput(float deltaTime);

	/**
	 * @brief Callback invoked when the window is resized.
	 * @param width New window width in pixels.
	 * @param height New window height in pixels.
	 */
	void OnWindowResize(int width, int height);

	/**
	 * @brief Callback invoked when the window receives focus.
	 */
	void OnWindowFocus();

	/**
	 * @brief Callback invoked when the window close event is triggered.
	 */
	void OnWindowClose() const;

	/**
	 * @brief Initializes the GLFW library and creates the window.
	 */
	void InitializeGLFW();

	/**
	 * @brief Destroys the GLFW window and terminates GLFW.
	 */
	void ShutdownGLFW() const;

	static void GLFWKeyCallback(GLFWwindow *window, int key, int scancode, int action, int mods);
	static void GLFWCursorPosCallback(GLFWwindow *window, double xPos, double yPos);
	static void GLFWMouseButtonCallback(GLFWwindow *window, int button, int action, int mods);
	static void GLFWScrollCallback(GLFWwindow *window, double xOffset, double yOffset);
	static void GLFWFramebufferSizeCallback(GLFWwindow *window, int width, int height);
	static void GLFWWindowFocusCallback(GLFWwindow *window, int focused);
	static void GLFWWindowCloseCallback(GLFWwindow *window);

	GLFWwindow		  *m_pWindow {nullptr};
	Graphics::Renderer m_renderer {};
	AssetManager	   m_assetManager {};
	Utilities::Timer   m_timer {};
	ApplicationConfig  m_config {.name = "DissertationProject", .initialWidth = 1920, .initialHeight = 1080};

	std::array<bool, GLFW_KEY_LAST + 1>			 m_keys {false};
	std::array<bool, GLFW_MOUSE_BUTTON_LAST + 1> m_mouseButtons {false};
};

} // namespace DP::Core
