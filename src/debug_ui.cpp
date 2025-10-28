#include "debug_ui.h"
#include "logger.h"

#include "imgui.h"
#include "imgui_impl_dx11.h"

DebugUI::DebugUI() {
}

DebugUI::~DebugUI() {
    Shutdown();
}

bool DebugUI::Initialize(ID3D11Device* device, ID3D11DeviceContext* context) {
    if (m_initialized) {
        LogWarning("DebugUI already initialized");
        return true;
    }

    m_device = device;
    m_context = context;

    // Setup Dear ImGui context
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavNoCaptureKeyboard;  // Don't capture keyboard in VR

    // Setup ImGui style - make it more visible in VR
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 0.0f;
    style.WindowBorderSize = 1.0f;
    style.WindowPadding = ImVec2(8, 8);
    style.FramePadding = ImVec2(4, 3);
    style.ItemSpacing = ImVec2(8, 4);

    // Increase font size for VR readability (we'll scale the window too)
    io.FontGlobalScale = 1.5f;

    // Initialize ImGui D3D11 backend
    if (!ImGui_ImplDX11_Init(device, context)) {
        LogError("Failed to initialize ImGui D3D11 backend");
        ImGui::DestroyContext();
        return false;
    }

    m_initialized = true;
    LogInfo("DebugUI initialized successfully");
    return true;
}

void DebugUI::Shutdown() {
    if (!m_initialized) return;

    ImGui_ImplDX11_Shutdown();
    ImGui::DestroyContext();

    m_initialized = false;
    m_device = nullptr;
    m_context = nullptr;
}

void DebugUI::BeginFrame(float displayWidth, float displayHeight) {
    if (!m_initialized) return;

    // Set display size for ImGui
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(displayWidth, displayHeight);
    io.DeltaTime = 1.0f / 60.0f;  // Assume 60Hz for now

    ImGui_ImplDX11_NewFrame();
    ImGui::NewFrame();
}

void DebugUI::RenderOverlay(float fps, double camera0Latency, double camera1Latency,
                           int camera0Frames, int camera1Frames) {
    if (!m_initialized || !m_visible) return;

    // Accumulate latency samples
    m_camera0LatencySum += camera0Latency;
    m_camera1LatencySum += camera1Latency;
    m_latencySampleCount++;

    // Update displayed latency once per second (every 60 frames)
    if (m_latencySampleCount >= LATENCY_WINDOW_SIZE) {
        m_displayedCamera0Latency = m_camera0LatencySum / m_latencySampleCount;
        m_displayedCamera1Latency = m_camera1LatencySum / m_latencySampleCount;

        // Reset for next window
        m_camera0LatencySum = 0.0;
        m_camera1LatencySum = 0.0;
        m_latencySampleCount = 0;
    }

    // Get current display size from ImGui
    ImGuiIO& io = ImGui::GetIO();
    float displayWidth = io.DisplaySize.x;
    float displayHeight = io.DisplaySize.y;

    // Position overlay in upper-center area (more visible in VR than corners)
    float windowWidth = 400.0f;
    float xPos = (displayWidth - windowWidth) * 0.5f;  // Center horizontally
    float yPos = displayHeight * 0.15f;  // 15% down from top

    ImGui::SetNextWindowPos(ImVec2(xPos, yPos), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(windowWidth, 0), ImGuiCond_Always);  // Auto height

    // Semi-transparent background
    ImGui::SetNextWindowBgAlpha(0.8f);

    ImGuiWindowFlags window_flags =
        ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoCollapse;

    if (ImGui::Begin("Stats", nullptr, window_flags)) {
        // Display header
        ImGui::TextColored(ImVec4(0.0f, 1.0f, 0.5f, 1.0f), "VR Passthrough Stats");
        ImGui::Separator();

        // Display FPS with color coding
        ImVec4 fpsColor;
        if (fps >= 50.0f) {
            fpsColor = ImVec4(0.0f, 1.0f, 0.0f, 1.0f);  // Green: good
        } else if (fps >= 30.0f) {
            fpsColor = ImVec4(1.0f, 1.0f, 0.0f, 1.0f);  // Yellow: acceptable
        } else {
            fpsColor = ImVec4(1.0f, 0.0f, 0.0f, 1.0f);  // Red: poor
        }
        ImGui::Text("FPS:");
        ImGui::SameLine();
        ImGui::TextColored(fpsColor, "%.1f", fps);

        ImGui::Spacing();

        // Camera 0 (Left) stats
        ImGui::Text("Left Cam:");
        ImGui::Text("  Frames: %d", camera0Frames);
        ImGui::Text("  Latency: %.1f ms", m_displayedCamera0Latency * 1000.0);

        ImGui::Spacing();

        // Camera 1 (Right) stats
        ImGui::Text("Right Cam:");
        ImGui::Text("  Frames: %d", camera1Frames);
        ImGui::Text("  Latency: %.1f ms", m_displayedCamera1Latency * 1000.0);
    }
    ImGui::End();
}

void DebugUI::EndFrame() {
    if (!m_initialized) return;

    ImGui::Render();
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
}

void DebugUI::ToggleVisibility() {
    m_visible = !m_visible;
    LogInfo("Debug overlay %s", m_visible ? "enabled" : "disabled");
}
