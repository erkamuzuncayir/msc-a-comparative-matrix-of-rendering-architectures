#include "Core/Application.h"
#include "Core/BenchmarkConfig.h"
#include "Core/BenchmarkManager.h"
#include "Utilities/Profiler.h"

#include <imgui.h>

namespace DP::Core {

// Initializes windowing, asset management, and the rendering subsystem.
void Application::Initialize() {
	if (g_BenchmarkConfig.windowWidth > 0) {
		m_config.initialWidth = g_BenchmarkConfig.windowWidth;
	}
	if (g_BenchmarkConfig.windowHeight > 0) {
		m_config.initialHeight = g_BenchmarkConfig.windowHeight;
	}

	InitializeGLFW();
	m_assetManager.Initialize(&m_renderer.GetRHI());
	m_renderer.Initialize(m_pWindow, m_config.initialWidth, m_config.initialHeight, m_config, &m_assetManager);
}

// Finalizes benchmark reporting and destroys renderer and window resources.
void Application::Shutdown() {
	BenchmarkManager::ProcessAndExport();
	m_renderer.Shutdown();
	ShutdownGLFW();
}

// Executes the primary frame loop, managing events, rendering, profiling, and benchmark triggers.
void Application::Run() {
	m_timer.Reset();

	bool	 minimized				  = false;
	bool	 paused					  = false;
	bool	 appShouldClose			  = false;
	uint64_t currentFrameIndex		  = 0;
	float	 warmupDurationElapsed	  = 0.0f;
	float	 benchmarkDurationElapsed = 0.0f;

	while (!appShouldClose && (0 == glfwWindowShouldClose(m_pWindow))) {
		glfwPollEvents();
		m_timer.Tick();

		if (minimized) {
			glfwWaitEventsTimeout(0.01f);
			continue;
		}

		const float dt = m_timer.DeltaTime();
		ProcessInput(dt);

		if (!paused) {
			Utilities::Profiler::BeginFrame();

			currentFrameIndex++;

			m_renderer.OnUpdate(dt);

			// Finalize CPU profiling scopes immediately after frame updates complete
			Utilities::Profiler::EndFrame();

			// Determine if warmup period is finished (either via frame count or duration)
			bool isWarmupFinished = false;
			if (g_BenchmarkConfig.warmupFrames > 0) {
				isWarmupFinished = (currentFrameIndex > static_cast<uint64_t>(g_BenchmarkConfig.warmupFrames));
			} else if (g_BenchmarkConfig.warmupDuration > 0.0f) {
				isWarmupFinished = (warmupDurationElapsed >= g_BenchmarkConfig.warmupDuration);
			} else {
				isWarmupFinished = true;
			}

			if (!isWarmupFinished) {
				warmupDurationElapsed += dt;
			} else {
				const auto		  renderStats = m_renderer.GetLastRenderStats();
				FrameMetricRecord record {
					.frameIndex		 = currentFrameIndex,
					.frameTimeMs	 = dt * 1000.0f,
					.fps			 = (dt > 0.00001f) ? (1.0f / dt) : 0.0f,
					.cpuActiveTimeMs = m_renderer.GetLastCpuTimeMs(),
					.cpuWaitTimeMs	 = m_renderer.GetLastCpuWaitTimeMs(),
					.gpuTimeMs		 = static_cast<float>(m_renderer.GetLastGpuTimeMs()),
					.gpuTimeNs		 = m_renderer.GetLastGpuTimeNs(),
					.drawCalls		 = renderStats.drawCalls,
					.activeEntities	 = renderStats.activeEntities,
					.lowPolyCount	 = renderStats.lowPolyCount,
					.midPolyCount	 = renderStats.midPolyCount,
					.highPolyCount	 = renderStats.highPolyCount,
					.totalIndices	 = renderStats.totalIndices,
					.totalTriangles	 = renderStats.totalTriangles
				};

				if (Utilities::Profiler::IsEnabled()) {
					for (const auto &scope : Utilities::Profiler::GetLastFrameStats().scopes) {
						record.scopeTimings[scope.name] = scope.durationMs;
					}
				}

				BenchmarkManager::RecordFrame(record);
				benchmarkDurationElapsed += dt;
			}

			// Automated benchmark exit checks
			if (g_BenchmarkConfig.benchmarkDuration > 0.0f &&
				benchmarkDurationElapsed >= g_BenchmarkConfig.benchmarkDuration) {
				appShouldClose = true;
			}

			if (g_BenchmarkConfig.benchmarkFrames > 0 &&
				isWarmupFinished &&
				BenchmarkManager::GetSampleCount() >= g_BenchmarkConfig.benchmarkFrames) {
				appShouldClose = true;
			}
		} else {
			glfwWaitEventsTimeout(0.01);
		}
	}
}

// Polls keyboard and mouse inputs to update camera transformation and window controls.
void Application::ProcessInput(const float deltaTime) {
	const bool sprint = m_keys[GLFW_KEY_LEFT_SHIFT] || m_keys[GLFW_KEY_RIGHT_SHIFT];

	const bool isRightMouseDown = m_mouseButtons[GLFW_MOUSE_BUTTON_RIGHT];
	const bool allowCameraMovement =
		isRightMouseDown || (!ImGui::GetCurrentContext() || !ImGui::GetIO().WantCaptureKeyboard);

	if (m_keys[GLFW_KEY_ESCAPE]) glfwSetWindowShouldClose(m_pWindow, GLFW_TRUE);

	if (m_keys[GLFW_KEY_F1] || m_keys[GLFW_KEY_GRAVE_ACCENT]) {
		m_renderer.ToggleUI();
		m_keys[GLFW_KEY_F1]			  = false;
		m_keys[GLFW_KEY_GRAVE_ACCENT] = false;
	}

	if (allowCameraMovement) {
		if (m_keys[GLFW_KEY_W]) {
			m_renderer.GetCamera().ProcessKeyboard(Graphics::CameraMovement::kForward, deltaTime, sprint);
		}
		if (m_keys[GLFW_KEY_S]) {
			m_renderer.GetCamera().ProcessKeyboard(Graphics::CameraMovement::kBackward, deltaTime, sprint);
		}
		if (m_keys[GLFW_KEY_A]) {
			m_renderer.GetCamera().ProcessKeyboard(Graphics::CameraMovement::kLeft, deltaTime, sprint);
		}
		if (m_keys[GLFW_KEY_D]) {
			m_renderer.GetCamera().ProcessKeyboard(Graphics::CameraMovement::kRight, deltaTime, sprint);
		}
		if (m_keys[GLFW_KEY_E]) {
			m_renderer.GetCamera().ProcessKeyboard(Graphics::CameraMovement::kUp, deltaTime, sprint);
		}
		if (m_keys[GLFW_KEY_Q]) {
			m_renderer.GetCamera().ProcessKeyboard(Graphics::CameraMovement::kDown, deltaTime, sprint);
		}
	}
}

// Handles window resize notifications from GLFW.
void Application::OnWindowResize(const int width, const int height) {
	(void)width;
	(void)height;
}

// Handles window focus gain/loss without pausing benchmark execution.
void Application::OnWindowFocus() {
	// Do not pause or freeze the application/benchmark when the window loses focus
}

// Triggers window close request.
void Application::OnWindowClose() const { glfwSetWindowShouldClose(m_pWindow, GLFW_TRUE); }

// Initializes GLFW context, creates application window, and registers event callbacks.
void Application::InitializeGLFW() {
	glfwInit();

	glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
	glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);

	GLFWmonitor *primaryMonitor = g_BenchmarkConfig.fullscreen ? glfwGetPrimaryMonitor() : nullptr;

	m_pWindow = glfwCreateWindow(m_config.initialWidth, m_config.initialHeight, m_config.name, primaryMonitor, nullptr);
	glfwSetWindowUserPointer(m_pWindow, this);
	glfwSetKeyCallback(m_pWindow, GLFWKeyCallback);
	glfwSetCursorPosCallback(m_pWindow, GLFWCursorPosCallback);
	glfwSetMouseButtonCallback(m_pWindow, GLFWMouseButtonCallback);
	glfwSetScrollCallback(m_pWindow, GLFWScrollCallback);
	glfwSetFramebufferSizeCallback(m_pWindow, GLFWFramebufferSizeCallback);
	glfwSetWindowFocusCallback(m_pWindow, GLFWWindowFocusCallback);
	glfwSetWindowCloseCallback(m_pWindow, GLFWWindowCloseCallback);
}

// Destroys GLFW window and shuts down GLFW.
void Application::ShutdownGLFW() const {
	glfwDestroyWindow(m_pWindow);
	glfwTerminate();
}

// GLFW callback routing key events to the application key state table.
void Application::GLFWKeyCallback(GLFWwindow *window, int key, int scancode, int action, int mods) {
	(void)scancode;
	(void)mods;

	auto *app = static_cast<Application *>(glfwGetWindowUserPointer(window));
	if (!app || key < 0 || key > GLFW_KEY_LAST) {
		return;
	}

	if (action == GLFW_PRESS) {
		app->m_keys[key] = true;
	} else if (action == GLFW_RELEASE) {
		app->m_keys[key] = false;
	}
}

// GLFW callback routing mouse cursor movement to camera rotation when right mouse button is held.
void Application::GLFWCursorPosCallback(GLFWwindow *window, double xPos, double yPos) {
	auto *app = static_cast<Application *>(glfwGetWindowUserPointer(window));
	if (app && app->m_mouseButtons[GLFW_MOUSE_BUTTON_RIGHT]) {
		static double lastX		 = xPos;
		static double lastY		 = yPos;
		static bool	  firstMouse = true;

		if (firstMouse) {
			lastX	   = xPos;
			lastY	   = yPos;
			firstMouse = false;
		}

		float xOffset = static_cast<float>(xPos - lastX);
		float yOffset = static_cast<float>(yPos - lastY);
		lastX		  = xPos;
		lastY		  = yPos;

		app->m_renderer.GetCamera().ProcessMouseMovement(xOffset, yOffset);
	}
}

// GLFW callback updating mouse button state array.
void Application::GLFWMouseButtonCallback(GLFWwindow *window, int button, int action, int mods) {
	(void)mods;
	auto *app = static_cast<Application *>(glfwGetWindowUserPointer(window));
	if (!app || button < 0 || button > GLFW_MOUSE_BUTTON_LAST) {
		return;
	}

	app->m_mouseButtons[button] = (action != GLFW_RELEASE);
}

// GLFW callback routing scroll wheel events to camera zoom/FOV changes.
void Application::GLFWScrollCallback(GLFWwindow *window, double xOffset, double yOffset) {
	(void)xOffset;
	auto *app = static_cast<Application *>(glfwGetWindowUserPointer(window));
	if (app) {
		app->m_renderer.GetCamera().ProcessMouseScroll(static_cast<float>(yOffset));
	}
}

// GLFW callback invoked on framebuffer dimension changes.
void Application::GLFWFramebufferSizeCallback(GLFWwindow *window, int width, int height) {
	auto *app = static_cast<Application *>(glfwGetWindowUserPointer(window));
	if (app) {
		app->OnWindowResize(width, height);
	}
}

// GLFW callback invoked on window focus state change.
void Application::GLFWWindowFocusCallback(GLFWwindow *window, int focused) {
	(void)focused;
	auto *app = static_cast<Application *>(glfwGetWindowUserPointer(window));
	if (app) {
		app->OnWindowFocus();
	}
}

// GLFW callback invoked when window close is requested.
void Application::GLFWWindowCloseCallback(GLFWwindow *window) {
	auto *app = static_cast<Application *>(glfwGetWindowUserPointer(window));
	if (app) {
		app->OnWindowClose();
	}
}

} // namespace DP::Core
