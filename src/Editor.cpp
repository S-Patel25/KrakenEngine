#include "../include/Editor.h"
#include "../include/EditorCommands.h"
#include "../include/EditorLog.h"
#include "../include/SceneSerializer.h"
#include "../include/AssetIds.h"
#include "../vendor/imgui/imgui.h"
#include "../vendor/imgui/imgui_internal.h"
#include "../vendor/imgui/backends/imgui_impl_win32.h"
#include "../vendor/imgui/backends/imgui_impl_dx11.h"
#include "../vendor/imguizmo/ImGuizmo.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <stdexcept>

namespace fs = std::filesystem;

static float RadToDeg(float r) { return r * 57.2957795f; }
static float DegToRad(float d) { return d * 0.0174532925f; }

static ImVec4 Hex(unsigned rgb, float a = 1.0f) {
    return ImVec4(((rgb >> 16) & 255) / 255.f, ((rgb >> 8) & 255) / 255.f, (rgb & 255) / 255.f, a);
}

static std::string FindProjectRoot() {
    auto looksLikeRoot = [](const fs::path& dir) {
        return fs::exists(dir / "engine.vcxproj")
            || fs::exists(dir / "scenes" / "temple.json")
            || fs::exists(dir / "assets" / "models");
    };
    char exe[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    fs::path cursor = fs::path(exe).parent_path();
    for (int i = 0; i < 6; i++) {
        if (looksLikeRoot(cursor))
            return cursor.generic_string();
        if (!cursor.has_parent_path()) break;
        cursor = cursor.parent_path();
    }
    fs::path cwd = fs::current_path();
    if (looksLikeRoot(cwd))
        return cwd.generic_string();
    return fs::path(exe).parent_path().generic_string();
}

static const char* FileNameOf(const std::string& path) {
    size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path.c_str() : path.c_str() + slash + 1;
}

static void TooltipPath(const std::string& path) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
        ImGui::SetTooltip("%s", path.c_str());
}

bool Editor::Init(HWND hwnd, Renderer& renderer, ResourceManager& resources) {
    m_hwnd = hwnd;
    m_projectRoot = resources.ProjectRoot().empty() ? FindProjectRoot() : resources.ProjectRoot();
    m_iniPath = (fs::path(m_projectRoot) / "imgui.ini").string();

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = m_iniPath.c_str();
    io.FontGlobalScale = 1.0f;

    LoadFonts(hwnd);
    ApplyTheme();

    if (!ImGui_ImplWin32_Init(hwnd))
        return false;
    if (!ImGui_ImplDX11_Init(renderer.GetDevice(), renderer.GetContext()))
        return false;

    LoadBranding(renderer, resources);

    m_camera.SetFlyMode(true);
    m_camera.SetPosition(XMVectorSet(-6.2f, 3.4f, -4.8f, 0));
    m_camera.SetLook(0.42f, -0.10f);
    m_camera.MoveSpeed = m_cameraSpeed;
    m_scenePath = AssetIds::TempleScene;
    m_initialized = true;
    Log(EditorLogLevel::Info, "Kraken Engine editor initialized");
    return true;
}

void Editor::Shutdown() {
    if (!m_initialized) return;
    ReleaseMouseCapture(m_hwnd);
    m_logo = Texture();
    m_icon = Texture();
    m_brandingLoaded = false;
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    m_initialized = false;
}

void Editor::LoadFonts(HWND hwnd) {
    ImGuiIO& io = ImGui::GetIO();
    m_dpiScale = ImGui_ImplWin32_GetDpiScaleForHwnd(hwnd);
    if (m_dpiScale < 0.5f) m_dpiScale = 1.0f;

    auto loadFont = [&](const char* relative, float size) -> ImFont* {
        fs::path path = fs::path(m_projectRoot) / relative;
        if (!fs::exists(path)) return nullptr;
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        cfg.OversampleV = 2;
        cfg.PixelSnapH = false;
        return io.Fonts->AddFontFromFileTTF(path.string().c_str(), size * m_dpiScale, &cfg);
    };

    m_fontUi = loadFont("assets/editor/fonts/Inter-Regular.ttf", 15.0f);
    m_fontHeading = loadFont("assets/editor/fonts/Inter-SemiBold.ttf", 16.0f);
    if (!m_fontHeading)
        m_fontHeading = loadFont("assets/editor/fonts/Inter-Medium.ttf", 16.0f);
    m_fontMono = loadFont("assets/editor/fonts/JetBrainsMono-Regular.ttf", 13.0f);

    if (!m_fontUi) {
        ImFontConfig fallback;
        fallback.SizePixels = 15.0f * m_dpiScale;
        m_fontUi = io.Fonts->AddFontDefault(&fallback);
        Log(EditorLogLevel::Warning, "Inter Regular failed to load; using fallback font");
    }
    if (!m_fontHeading) m_fontHeading = m_fontUi;
    if (!m_fontMono) m_fontMono = m_fontUi;
    io.FontDefault = m_fontUi;
}

void Editor::LoadBranding(Renderer& renderer, ResourceManager& resources) {
    auto loadTex = [&](const char* relative) {
        std::string path = resources.ResolvePath(relative);
        std::wstring wide(path.begin(), path.end());
        return Texture::Load(renderer.GetDevice(), wide);
    };
    try {
        m_logo = loadTex("assets/editor/branding/kraken_logo.png");
    }
    catch (const std::exception& e) {
        Log(EditorLogLevel::Warning, std::string("Kraken logo failed to load: ") + e.what());
    }
    try {
        m_icon = loadTex("assets/editor/branding/kraken_icon.png");
    }
    catch (const std::exception& e) {
        Log(EditorLogLevel::Warning, std::string("Kraken icon failed to load: ") + e.what());
    }
    m_brandingLoaded = m_logo.SRV() || m_icon.SRV();
}

void Editor::ApplyTheme() {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 3.0f;
    style.ChildRounding = 3.0f;
    style.FrameRounding = 3.0f;
    style.GrabRounding = 3.0f;
    style.TabRounding = 3.0f;
    style.PopupRounding = 3.0f;
    style.WindowBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f;
    style.WindowPadding = ImVec2(10, 8);
    style.FramePadding = ImVec2(8, 5);
    style.ItemSpacing = ImVec2(8, 6);
    style.ItemInnerSpacing = ImVec2(6, 4);
    style.IndentSpacing = 16.0f;
    style.ScrollbarSize = 12.0f;
    style.GrabMinSize = 10.0f;
    style.ScaleAllSizes(m_dpiScale);

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text] = Hex(0xE4E4E7);
    c[ImGuiCol_TextDisabled] = Hex(0xA1A1AA);
    c[ImGuiCol_WindowBg] = Hex(0x20232A);
    c[ImGuiCol_ChildBg] = Hex(0x181A1F);
    c[ImGuiCol_PopupBg] = Hex(0x20232A, 0.98f);
    c[ImGuiCol_Border] = Hex(0x343740);
    c[ImGuiCol_FrameBg] = Hex(0x111318);
    c[ImGuiCol_FrameBgHovered] = Hex(0x1A1D24);
    c[ImGuiCol_FrameBgActive] = Hex(0x22262F);
    c[ImGuiCol_TitleBg] = Hex(0x181A1F);
    c[ImGuiCol_TitleBgActive] = Hex(0x20232A);
    c[ImGuiCol_MenuBarBg] = Hex(0x181A1F);
    c[ImGuiCol_Header] = Hex(0x292D35);
    c[ImGuiCol_HeaderHovered] = Hex(0x343A46);
    c[ImGuiCol_HeaderActive] = Hex(0x3C4554);
    c[ImGuiCol_Button] = Hex(0x292D35);
    c[ImGuiCol_ButtonHovered] = Hex(0x343A46);
    c[ImGuiCol_ButtonActive] = Hex(0x3C4554);
    c[ImGuiCol_Tab] = Hex(0x181A1F);
    c[ImGuiCol_TabHovered] = Hex(0x343A46);
    c[ImGuiCol_TabActive] = Hex(0x292D35);
    c[ImGuiCol_CheckMark] = Hex(0x82AAFF);
    c[ImGuiCol_SliderGrab] = Hex(0x82AAFF);
    c[ImGuiCol_SliderGrabActive] = Hex(0xA8C4FF);
    c[ImGuiCol_Separator] = Hex(0x343740);
    c[ImGuiCol_ResizeGrip] = Hex(0x82AAFF, 0.25f);
    c[ImGuiCol_ResizeGripHovered] = Hex(0x82AAFF, 0.55f);
    c[ImGuiCol_ResizeGripActive] = Hex(0x82AAFF, 0.80f);
    c[ImGuiCol_DockingPreview] = Hex(0x82AAFF, 0.40f);
    c[ImGuiCol_TextSelectedBg] = Hex(0x82AAFF, 0.28f);
    c[ImGuiCol_NavHighlight] = Hex(0x82AAFF);
}

void Editor::BeginFrame() {
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    ImGuizmo::BeginFrame();
}

void Editor::EndFrame(Renderer& renderer) {
    renderer.BeginBackbufferPass();
    ImGui::Render();
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
}

void Editor::Log(EditorLogLevel level, const std::string& text) {
    m_logs.push_back({ level, text });
    if (m_logs.size() > 500)
        m_logs.erase(m_logs.begin(), m_logs.begin() + 100);
}

void Editor::ReleaseMouseCapture(HWND hwnd) {
    if (m_navigating) {
        m_navigating = false;
        ClipCursor(nullptr);
        ShowCursor(TRUE);
        ReleaseCapture();
    }
    (void)hwnd;
}

void Editor::UpdateCamera(float dt, HWND hwnd) {
    if (Playing()) {
        ReleaseMouseCapture(hwnd);
        return;
    }
    ImGuiIO& io = ImGui::GetIO();
    bool allow = m_viewportHovered || m_viewportFocused || m_navigating;
    bool rmb = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;

    if (!allow || io.WantTextInput || GetForegroundWindow() != hwnd) {
        ReleaseMouseCapture(hwnd);
        return;
    }

    if (m_viewportHovered && io.MouseWheel != 0.f) {
        m_cameraSpeed = std::clamp(m_cameraSpeed + io.MouseWheel * 0.8f, 0.5f, 40.f);
        m_camera.MoveSpeed = m_cameraSpeed;
    }

    if (rmb && (m_viewportHovered || m_navigating)) {
        if (!m_navigating) {
            m_navigating = true;
            ShowCursor(FALSE);
            SetCapture(hwnd);
        }
        RECT rc;
        GetClientRect(hwnd, &rc);
        POINT center = { (rc.right - rc.left) / 2, (rc.bottom - rc.top) / 2 };
        ClientToScreen(hwnd, &center);
        POINT cursor;
        GetCursorPos(&cursor);
        float dx = (float)(cursor.x - center.x);
        float dy = (float)(cursor.y - center.y);
        m_camera.SetLook(m_camera.GetYaw() + dx * m_camera.LookSpeed,
            std::clamp(m_camera.GetPitch() + dy * m_camera.LookSpeed,
                -XMConvertToRadians(89.f), XMConvertToRadians(89.f)));
        SetCursorPos(center.x, center.y);

        float yaw = m_camera.GetYaw();
        float pitch = m_camera.GetPitch();
        XMVECTOR forward = XMVector3TransformCoord(XMVectorSet(0, 0, 1, 0),
            XMMatrixRotationRollPitchYaw(pitch, yaw, 0));
        XMVECTOR right = XMVectorSet(cosf(yaw), 0, -sinf(yaw), 0);
        XMVECTOR up = XMVectorSet(0, 1, 0, 0);
        float speed = m_cameraSpeed * ((GetAsyncKeyState(VK_SHIFT) & 0x8000) ? 2.5f : 1.f) * dt;
        XMVECTOR pos = m_camera.GetPosition();
        if (!io.WantCaptureKeyboard || m_navigating) {
            if (GetAsyncKeyState('W') & 0x8000) pos = XMVectorAdd(pos, XMVectorScale(forward, speed));
            if (GetAsyncKeyState('S') & 0x8000) pos = XMVectorAdd(pos, XMVectorScale(forward, -speed));
            if (GetAsyncKeyState('D') & 0x8000) pos = XMVectorAdd(pos, XMVectorScale(right, speed));
            if (GetAsyncKeyState('A') & 0x8000) pos = XMVectorAdd(pos, XMVectorScale(right, -speed));
            if (GetAsyncKeyState('E') & 0x8000) pos = XMVectorAdd(pos, XMVectorScale(up, speed));
            if (GetAsyncKeyState('Q') & 0x8000) pos = XMVectorAdd(pos, XMVectorScale(up, -speed));
        }
        m_camera.SetPosition(pos);
    }
    else {
        ReleaseMouseCapture(hwnd);
    }

    if (m_viewportW > 0 && m_viewportH > 0)
        m_camera.Resize(m_viewportW, m_viewportH);
}

void Editor::ApplyCamera(Renderer& renderer) const {
    XMVECTOR eye = m_camera.GetPosition();
    XMMATRIX rot = XMMatrixRotationRollPitchYaw(m_camera.GetPitch(), m_camera.GetYaw(), 0.f);
    XMVECTOR at = XMVectorAdd(eye, XMVector3TransformCoord(XMVectorSet(0, 0, 1, 0), rot));
    renderer.SetCamera(eye, at, XMVectorSet(0, 1, 0, 0));
    renderer.SetProjection(XMConvertToRadians(62.f), 0.1f, 200.f);
}

void Editor::BuildDefaultLayout(unsigned int dockId, const ImVec2& size) {
    ImGui::DockBuilderRemoveNode(dockId);
    ImGui::DockBuilderAddNode(dockId, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockId, size);

    float width = size.x > 1.f ? size.x : 1600.f;
    float hierarchyW = 250.0f * m_dpiScale;
    float inspectorW = 348.0f * m_dpiScale;
    if (hierarchyW + inspectorW + 420.0f > width) {
        hierarchyW = width * 0.18f;
        inspectorW = width * 0.28f;
    }
    float leftRatio = hierarchyW / width;
    float rightRatio = inspectorW / (width - hierarchyW);

    ImGuiID left, right, bottom, center, rightBottom;
    ImGui::DockBuilderSplitNode(dockId, ImGuiDir_Left, leftRatio, &left, &center);
    ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, rightRatio, &right, &center);
    ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.26f, &bottom, &center);
    ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.38f, &rightBottom, &right);
    ImGui::DockBuilderDockWindow("Hierarchy", left);
    ImGui::DockBuilderDockWindow("Viewport", center);
    ImGui::DockBuilderDockWindow("Inspector", right);
    ImGui::DockBuilderDockWindow("Rendering", rightBottom);
    ImGui::DockBuilderDockWindow("Console", bottom);
    ImGui::DockBuilderDockWindow("Statistics", bottom);
    ImGui::DockBuilderDockWindow("Content Browser", bottom);
    ImGui::DockBuilderFinish(dockId);
}

void Editor::DrawDockspace() {
    ImGuiWindowFlags flags = ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoDocking
        | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus;

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::SetNextWindowViewport(vp->ID);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("EditorDockRoot", nullptr, flags);
    ImGui::PopStyleVar(3);

    ImGuiID dockId = ImGui::GetID("KrakenDockSpace");
    if (m_resetLayout || (!m_layoutBuilt && ImGui::DockBuilderGetNode(dockId) == nullptr)) {
        BuildDefaultLayout(dockId, vp->WorkSize);
        m_layoutBuilt = true;
        m_resetLayout = false;
        ShowHierarchy = ShowInspector = ShowViewport = true;
        ShowConsole = ShowStats = ShowRenderSettings = true;
        ShowContentBrowser = true;
    }
    else {
        m_layoutBuilt = true;
    }
}

void Editor::DrawMenuBar(Scene& scene, ResourceManager& resources) {
    if (!ImGui::BeginMenuBar()) return;

    if (m_icon.SRV()) {
        const float iconSize = 16.0f * m_dpiScale;
        const ImVec2 cursor = ImGui::GetCursorPos();
        const float yOff = (ImGui::GetFrameHeight() - iconSize) * 0.5f;
        ImGui::SetCursorPosY(cursor.y + (yOff > 0.0f ? yOff : 0.0f));
        ImGui::Image((ImTextureID)m_icon.SRV(), ImVec2(iconSize, iconSize));
        ImGui::SetCursorPos(ImVec2(cursor.x + iconSize + 8.0f * m_dpiScale, cursor.y));
    }
    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("New Scene", "Ctrl+N", false, !Playing()))
            NewScene(scene, resources);
        if (ImGui::MenuItem("Open Scene", "Ctrl+O", false, !Playing()))
            OpenScene(scene, resources);
        if (ImGui::MenuItem("Save Scene", "Ctrl+S", false, !Playing()))
            SaveScene(scene, resources);
        if (ImGui::MenuItem("Save Scene As", "Ctrl+Shift+S", false, !Playing()))
            SaveSceneAs(scene, resources);
        ImGui::Separator();
        if (ImGui::MenuItem("Exit"))
            m_wantsClose = true;
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Edit")) {
        std::string undoLabel = std::string("Undo ") + m_history.UndoName();
        std::string redoLabel = std::string("Redo ") + m_history.RedoName();
        if (ImGui::MenuItem(undoLabel.c_str(), "Ctrl+Z", false, !Playing() && m_history.CanUndo()))
            Undo(scene, resources);
        if (ImGui::MenuItem(redoLabel.c_str(), "Ctrl+Y", false, !Playing() && m_history.CanRedo()))
            Redo(scene, resources);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Entity")) {
        if (ImGui::MenuItem("Empty", nullptr, false, !Playing())) CreateAuthoredEntity(scene, resources, "Empty");
        if (ImGui::MenuItem("Cube", nullptr, false, !Playing())) CreateAuthoredEntity(scene, resources, "Cube");
        if (ImGui::MenuItem("Plane", nullptr, false, !Playing())) CreateAuthoredEntity(scene, resources, "Plane");
        if (ImGui::MenuItem("Cylinder", nullptr, false, !Playing())) CreateAuthoredEntity(scene, resources, "Cylinder");
        if (ImGui::MenuItem("Sphere", nullptr, false, !Playing())) CreateAuthoredEntity(scene, resources, "Sphere");
        if (ImGui::MenuItem("Point Light", nullptr, false, !Playing())) CreateAuthoredEntity(scene, resources, "Point Light");
        if (ImGui::MenuItem("Directional Light", nullptr, false, !Playing())) CreateAuthoredEntity(scene, resources, "Directional Light");
        if (ImGui::MenuItem("Camera", nullptr, false, !Playing())) CreateAuthoredEntity(scene, resources, "Camera");
        ImGui::Separator();
        if (ImGui::MenuItem("Rename", nullptr, false, !Playing() && m_selected != 0)) {
            auto entity = scene.Find(m_selected);
            if (scene.IsValid(entity)) {
                strncpy_s(m_renameBuf, scene.Registry().get<TagComponent>(entity).name.c_str(), _TRUNCATE);
                m_openRename = true;
            }
        }
        if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, !Playing() && m_selected != 0)) DuplicateSelected(scene);
        if (ImGui::MenuItem("Delete", "Del", false, !Playing() && m_selected != 0)) DeleteSelected(scene);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("View")) {
        ImGui::MenuItem("Hierarchy", nullptr, &ShowHierarchy);
        ImGui::MenuItem("Inspector", nullptr, &ShowInspector);
        ImGui::MenuItem("Viewport", nullptr, &ShowViewport);
        ImGui::MenuItem("Rendering", nullptr, &ShowRenderSettings);
        ImGui::MenuItem("Console", nullptr, &ShowConsole);
        ImGui::MenuItem("Statistics", nullptr, &ShowStats);
        ImGui::MenuItem("Content Browser", nullptr, &ShowContentBrowser);
        ImGui::Separator();
        if (ImGui::MenuItem("Reset Layout"))
            m_resetLayout = true;
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Help")) {
        if (ImGui::MenuItem("About Kraken Engine"))
            m_showAbout = true;
        ImGui::EndMenu();
    }
    ImGui::EndMenuBar();
}

void Editor::DrawToolbar(Scene& scene, ResourceManager& resources) {
    const float padX = 10.0f * m_dpiScale;
    const float padY = 6.0f * m_dpiScale;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(padX, padY));
    const float toolbarH = ImGui::GetFrameHeight() + padY * 2.0f;
    ImGui::BeginChild("ToolbarBar", ImVec2(0, toolbarH), true, ImGuiWindowFlags_NoScrollbar);
    if (ImGui::Button("Save Scene") && !Playing())
        SaveScene(scene, resources);
    ImGui::SameLine(0.0f, 10.0f * m_dpiScale);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(m_sceneName.c_str());
    ImGui::SameLine(0.0f, 8.0f * m_dpiScale);
    ImGui::TextDisabled("|");
    ImGui::SameLine(0.0f, 8.0f * m_dpiScale);
    if (m_dirty)
        ImGui::TextColored(Hex(0x82AAFF), "Unsaved changes");
    else
        ImGui::TextUnformatted("Scene saved");
    if (!m_status.empty()) {
        ImGui::SameLine(0.0f, 8.0f * m_dpiScale);
        ImGui::TextDisabled("|");
        ImGui::SameLine(0.0f, 8.0f * m_dpiScale);
        ImGui::TextUnformatted(m_status.c_str());
    }

    ImGui::SameLine(0.0f, 16.0f * m_dpiScale);
    auto tool = [&](const char* label, bool active) {
        if (active) ImGui::PushStyleColor(ImGuiCol_Button, Hex(0x82AAFF, 0.35f));
        bool pressed = ImGui::Button(label);
        if (active) ImGui::PopStyleColor();
        return pressed;
    };
    if (tool("Select", m_gizmoOp == GizmoOperation::Select)) m_gizmoOp = GizmoOperation::Select;
    ImGui::SameLine();
    if (tool("Move", m_gizmoOp == GizmoOperation::Translate)) m_gizmoOp = GizmoOperation::Translate;
    ImGui::SameLine();
    if (tool("Rotate", m_gizmoOp == GizmoOperation::Rotate)) m_gizmoOp = GizmoOperation::Rotate;
    ImGui::SameLine();
    if (tool("Scale", m_gizmoOp == GizmoOperation::Scale)) m_gizmoOp = GizmoOperation::Scale;
    ImGui::SameLine();
    if (tool(m_gizmoMode == GizmoMode::Local ? "Local" : "World", false))
        m_gizmoMode = m_gizmoMode == GizmoMode::Local ? GizmoMode::World : GizmoMode::Local;
    ImGui::SameLine();
    if (tool("Snap", m_snapEnabled)) m_snapEnabled = !m_snapEnabled;
    ImGui::SameLine(0.0f, 16.0f * m_dpiScale);
    if (!Playing()) {
        if (ImGui::Button("Play")) m_playRequested = true;
    }
    else {
        if (ImGui::Button("Stop")) m_stopRequested = true;
    }

    char speedBuf[48];
    sprintf_s(speedBuf, Playing() ? "PLAY" : "Camera speed %.1f", m_cameraSpeed);
    const float speedW = ImGui::CalcTextSize(speedBuf).x;
    ImGui::SameLine();
    float rightX = ImGui::GetWindowWidth() - padX - speedW;
    if (rightX > ImGui::GetCursorPosX())
        ImGui::SetCursorPosX(rightX);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(speedBuf);
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

void Editor::DrawAboutDialog() {
    if (m_showAbout)
        ImGui::OpenPopup("About Kraken Engine");
    ImGui::SetNextWindowSize(ImVec2(460.0f * m_dpiScale, 0.0f), ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal("About Kraken Engine", &m_showAbout, ImGuiWindowFlags_AlwaysAutoResize)) {
        if (m_logo.SRV()) {
            float logo = 72.0f * m_dpiScale;
            ImGui::Image((ImTextureID)m_logo.SRV(), ImVec2(logo, logo));
            ImGui::SameLine();
        }
        ImGui::BeginGroup();
        if (m_fontHeading) ImGui::PushFont(m_fontHeading);
        ImGui::TextUnformatted("Kraken Engine");
        if (m_fontHeading) ImGui::PopFont();
        ImGui::TextWrapped("A custom C++17 game engine powered by DirectX 11.");
        ImGui::EndGroup();
        ImGui::Separator();
        ImGui::Text("Version: 0.2.1");
        ImGui::Text("Rendering API: DirectX 11");
        ImGui::TextUnformatted("Third-party dependencies:");
        ImGui::BulletText("Dear ImGui 1.91.9 docking");
        ImGui::BulletText("EnTT 3.16.0");
        ImGui::BulletText("nlohmann/json 3.11.3");
        ImGui::BulletText("Inter and JetBrains Mono (SIL OFL)");
        ImGui::Spacing();
        if (ImGui::Button("Close", ImVec2(120.0f * m_dpiScale, 0))) {
            m_showAbout = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

bool Editor::SaveScene(Scene& scene, ResourceManager& resources) {
    if (m_scenePath.empty())
        return SaveSceneAs(scene, resources);
    std::string path = resources.ResolvePath(m_scenePath);
    std::string error;
    if (!SceneSerializer::Save(scene, path, error)) {
        m_status = "Save failed";
        Log(EditorLogLevel::Error, error);
        return false;
    }
    m_dirty = false;
    m_status = "Scene saved";
    Log(EditorLogLevel::Info, "Saved scene to " + path);
    return true;
}

bool Editor::ConfirmClose() {
    if (!m_dirty) return true;
    m_showClosePrompt = true;
    return false;
}

void Editor::DrawHierarchy(Scene& scene, ResourceManager& resources) {
    if (!ShowHierarchy) return;
    ImGui::Begin("Hierarchy", &ShowHierarchy);
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##filter", "Search entities", m_filter, sizeof(m_filter));
    ImGui::Separator();
    if (ImGui::BeginPopupContextWindow("HierarchyContext", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
        if (ImGui::MenuItem("Empty", nullptr, false, !Playing())) CreateAuthoredEntity(scene, resources, "Empty");
        if (ImGui::MenuItem("Cube", nullptr, false, !Playing())) CreateAuthoredEntity(scene, resources, "Cube");
        if (ImGui::MenuItem("Plane", nullptr, false, !Playing())) CreateAuthoredEntity(scene, resources, "Plane");
        if (ImGui::MenuItem("Cylinder", nullptr, false, !Playing())) CreateAuthoredEntity(scene, resources, "Cylinder");
        if (ImGui::MenuItem("Sphere", nullptr, false, !Playing())) CreateAuthoredEntity(scene, resources, "Sphere");
        if (ImGui::MenuItem("Point Light", nullptr, false, !Playing())) CreateAuthoredEntity(scene, resources, "Point Light");
        if (ImGui::MenuItem("Directional Light", nullptr, false, !Playing())) CreateAuthoredEntity(scene, resources, "Directional Light");
        if (ImGui::MenuItem("Camera", nullptr, false, !Playing())) CreateAuthoredEntity(scene, resources, "Camera");
        ImGui::EndPopup();
    }

    if (m_selected != 0 && !scene.IsValid(scene.Find(m_selected)))
        m_selected = 0;

    auto view = scene.Registry().view<IDComponent, TagComponent>();
    std::vector<entt::entity> entities;
    for (auto e : view) entities.push_back(e);
    std::sort(entities.begin(), entities.end(), [&](entt::entity a, entt::entity b) {
        return view.get<IDComponent>(a).id < view.get<IDComponent>(b).id;
    });

    std::string filter = m_filter;
    for (char& c : filter) c = (char)tolower((unsigned char)c);

    for (auto entity : entities) {
        const auto& id = view.get<IDComponent>(entity);
        const auto& tag = view.get<TagComponent>(entity);
        std::string name = tag.name;
        std::string lower = name;
        for (char& c : lower) c = (char)tolower((unsigned char)c);
        if (!filter.empty() && lower.find(filter) == std::string::npos)
            continue;

        ImGui::PushID((int)id.id);
        bool selected = m_selected == id.id;
        if (ImGui::Selectable(name.c_str(), selected))
            m_selected = id.id;
        if (ImGui::BeginPopupContextItem("EntityContext")) {
            m_selected = id.id;
            if (ImGui::MenuItem("Rename", nullptr, false, !Playing())) {
                strncpy_s(m_renameBuf, tag.name.c_str(), _TRUNCATE);
                m_openRename = true;
            }
            if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, !Playing())) DuplicateSelected(scene);
            if (ImGui::MenuItem("Delete", "Del", false, !Playing())) DeleteSelected(scene);
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    if (m_openRename) {
        ImGui::OpenPopup("RenameEntity");
        m_openRename = false;
    }
    if (ImGui::BeginPopupModal("RenameEntity", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::InputText("Name", m_renameBuf, sizeof(m_renameBuf));
        if (ImGui::Button("OK")) {
            auto entity = scene.Find(m_selected);
            if (scene.IsValid(entity) && !Playing()) {
                EntitySnapshot before = CaptureEntity(scene, m_selected);
                scene.Registry().get<TagComponent>(entity).name = m_renameBuf;
                RecordEntityEdit(scene, before, "Rename");
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel"))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::End();
}

static bool DragAxis(const char* axis, float& value, float speed, const ImVec4& accent) {
    ImGui::PushStyleColor(ImGuiCol_Border, accent);
    ImGui::PushStyleColor(ImGuiCol_Text, accent);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(axis);
    ImGui::PopStyleColor();
    ImGui::SameLine(0.0f, 4.0f);
    ImGui::SetNextItemWidth(-1);
    ImGui::PushID(axis);
    bool changed = ImGui::DragFloat("##v", &value, speed);
    ImGui::PopID();
    ImGui::PopStyleColor();
    return changed;
}

static bool DragFloat3Labeled(const char* label, XMFLOAT3& v, float speed = 0.05f) {
    ImGui::TextUnformatted(label);
    bool changed = false;
    if (ImGui::BeginTable(label, 3, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoPadOuterX)) {
        ImGui::TableNextColumn();
        changed |= DragAxis("X", v.x, speed, ImVec4(0.90f, 0.38f, 0.38f, 1));
        ImGui::TableNextColumn();
        changed |= DragAxis("Y", v.y, speed, ImVec4(0.42f, 0.78f, 0.46f, 1));
        ImGui::TableNextColumn();
        changed |= DragAxis("Z", v.z, speed, ImVec4(0.40f, 0.62f, 0.95f, 1));
        ImGui::EndTable();
    }
    return changed;
}

static bool DragFloatLabeled(const char* label, float& value, float speed, float minV, float maxV) {
    ImGui::TextUnformatted(label);
    ImGui::SetNextItemWidth(-1);
    ImGui::PushID(label);
    bool changed = ImGui::DragFloat("##v", &value, speed, minV, maxV);
    ImGui::PopID();
    return changed;
}

static bool ColorEditLabeled(const char* label, float* color, int count) {
    ImGui::TextUnformatted(label);
    ImGui::SetNextItemWidth(-1);
    ImGui::PushID(label);
    bool changed = count == 4 ? ImGui::ColorEdit4("##c", color) : ImGui::ColorEdit3("##c", color);
    ImGui::PopID();
    return changed;
}

static bool AssetCombo(const char* label, std::string& current, const std::vector<std::string>& ids) {
    ImGui::TextUnformatted(label);
    ImGui::SetNextItemWidth(-1);
    bool changed = false;
    const char* preview = FileNameOf(current);
    ImGui::PushID(label);
    if (ImGui::BeginCombo("##combo", preview)) {
        for (const auto& id : ids) {
            bool selected = id == current;
            if (ImGui::Selectable(FileNameOf(id), selected)) {
                current = id;
                changed = true;
            }
            TooltipPath(id);
        }
        ImGui::EndCombo();
    }
    TooltipPath(current);
    ImGui::PopID();
    return changed;
}

void Editor::DrawMaterialInspector(ResourceManager& resources, const std::string& materialId) {
    MaterialAsset* asset = resources.GetMaterialAsset(materialId);
    if (!asset) {
        ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "Missing material");
        return;
    }

    ImGui::Separator();
    if (!m_materialEditOpen)
        BeginMaterialEdit(resources, materialId);
    if (m_fontHeading) ImGui::PushFont(m_fontHeading);
    ImGui::Text("Material: %s", FileNameOf(asset->id));
    if (m_fontHeading) ImGui::PopFont();
    TooltipPath(asset->id);
    ImGui::TextWrapped("Shared material. Edits affect every entity using this asset.");
    if (m_materialDirty)
        ImGui::TextColored(Hex(0x82AAFF), "Unsaved material changes");

    float tint[4] = { asset->tint.x, asset->tint.y, asset->tint.z, asset->tint.w };
    if (ColorEditLabeled("Tint", tint, 4)) {
        asset->tint = { tint[0], tint[1], tint[2], tint[3] };
        m_materialDirty = true;
    }
    if (DragFloatLabeled("Specular", asset->specular, 0.01f, 0.f, 4.f)) m_materialDirty = true;
    if (DragFloatLabeled("Shininess", asset->shininess, 0.5f, 1.f, 256.f)) m_materialDirty = true;
    if (DragFloatLabeled("UV Scale", asset->uvScale, 0.05f, 0.01f, 64.f)) m_materialDirty = true;
    if (DragFloatLabeled("Emissive", asset->emissive, 0.02f, 0.f, 8.f)) m_materialDirty = true;
    if (DragFloatLabeled("Normal Strength", asset->normalStrength, 0.02f, 0.f, 4.f)) m_materialDirty = true;
    if (AssetCombo("Albedo", asset->albedoId, resources.TextureIds())) m_materialDirty = true;
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("TEXTURE_ASSET")) {
            asset->albedoId = (const char*)payload->Data;
            resources.LoadTexture(asset->albedoId);
            m_materialDirty = true;
        }
        ImGui::EndDragDropTarget();
    }
    if (AssetCombo("Normal", asset->normalId, resources.TextureIds())) m_materialDirty = true;
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("TEXTURE_ASSET")) {
            asset->normalId = (const char*)payload->Data;
            resources.LoadTexture(asset->normalId);
            m_materialDirty = true;
        }
        ImGui::EndDragDropTarget();
    }

    if (ImGui::Button("Save Material", ImVec2(-1, 0))) {
        std::string error;
        if (resources.SaveMaterial(asset->id, error)) {
            m_materialDirty = false;
            Log(EditorLogLevel::Info, "Saved material " + asset->id);
        }
        else {
            Log(EditorLogLevel::Error, error);
        }
    }
    if (m_materialEditOpen && !ImGui::IsAnyItemActive())
        CommitMaterialEdit(resources);
}

void Editor::DrawInspector(Scene& scene, ResourceManager& resources) {
    if (!ShowInspector) return;
    ImGui::Begin("Inspector", &ShowInspector);
    auto entity = scene.Find(m_selected);
    if (!scene.IsValid(entity)) {
        ImGui::TextUnformatted("No entity selected");
        ImGui::End();
        return;
    }
    if (Playing())
        ImGui::BeginDisabled();
    if (!Playing() && !m_entityEditOpen)
        BeginEntityEdit(scene);

    auto& id = scene.Registry().get<IDComponent>(entity);
    auto& tag = scene.Registry().get<TagComponent>(entity);
    auto& transform = scene.Registry().get<TransformComponent>(entity);

    ImGui::TextDisabled("Entity ID: %llu", (unsigned long long)id.id);
    ImGui::TextUnformatted("Name");
    ImGui::SetNextItemWidth(-1);
    char nameBuf[128];
    strncpy_s(nameBuf, tag.name.c_str(), _TRUNCATE);
    if (ImGui::InputText("##name", nameBuf, sizeof(nameBuf))) {
        tag.name = nameBuf;
        m_dirty = true;
    }

    if (m_fontHeading) ImGui::PushFont(m_fontHeading);
    bool transformOpen = ImGui::CollapsingHeader("Transform", ImGuiTreeNodeFlags_DefaultOpen);
    if (m_fontHeading) ImGui::PopFont();
    if (transformOpen) {
        if (DragFloat3Labeled("Position", transform.position)) m_dirty = true;
        XMFLOAT3 rotDeg = { RadToDeg(transform.rotation.x), RadToDeg(transform.rotation.y), RadToDeg(transform.rotation.z) };
        if (DragFloat3Labeled("Rotation", rotDeg, 0.25f)) {
            transform.rotation = { DegToRad(rotDeg.x), DegToRad(rotDeg.y), DegToRad(rotDeg.z) };
            m_dirty = true;
        }
        if (DragFloat3Labeled("Scale", transform.scale)) m_dirty = true;
        if (ImGui::Button("Reset Transform", ImVec2(-1, 0))) {
            transform = TransformComponent{};
            m_dirty = true;
        }
        if (ImGui::Button("Frame Selected", ImVec2(-1, 0)))
            FocusSelected(scene, resources);
    }

    if (auto* mesh = scene.Registry().try_get<MeshRendererComponent>(entity)) {
        if (m_fontHeading) ImGui::PushFont(m_fontHeading);
        bool open = ImGui::CollapsingHeader("Mesh Renderer", ImGuiTreeNodeFlags_DefaultOpen);
        if (m_fontHeading) ImGui::PopFont();
        if (open) {
            std::string meshId = mesh->meshId;
            if (AssetCombo("Mesh", meshId, resources.MeshIds())) {
                mesh->meshId = meshId;
                m_dirty = true;
            }
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("MESH_ASSET")) {
                    mesh->meshId = (const char*)payload->Data;
                    resources.LoadMesh(mesh->meshId);
                    m_dirty = true;
                }
                ImGui::EndDragDropTarget();
            }
            std::string matId = mesh->materialId;
            if (AssetCombo("Material", matId, resources.MaterialIds())) {
                mesh->materialId = matId;
                m_dirty = true;
            }
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("MATERIAL_ASSET")) {
                    mesh->materialId = (const char*)payload->Data;
                    resources.LoadMaterial(mesh->materialId);
                    m_dirty = true;
                }
                ImGui::EndDragDropTarget();
            }
            if (ImGui::Checkbox("Visible", &mesh->visible)) m_dirty = true;
            if (ImGui::Checkbox("Cast Shadow", &mesh->castShadow)) m_dirty = true;
            if (DragFloat3Labeled("Local Pivot", mesh->localPivot)) m_dirty = true;
            if (ImGui::Button("Remove Mesh Renderer", ImVec2(-1, 0))) {
                scene.Registry().remove<MeshRendererComponent>(entity);
                m_dirty = true;
            }
            else {
                DrawMaterialInspector(resources, mesh->materialId);
            }
        }
    }

    if (auto* cam = scene.Registry().try_get<CameraComponent>(entity)) {
        if (m_fontHeading) ImGui::PushFont(m_fontHeading);
        bool open = ImGui::CollapsingHeader("Camera", ImGuiTreeNodeFlags_DefaultOpen);
        if (m_fontHeading) ImGui::PopFont();
        if (open) {
            float fovDeg = RadToDeg(cam->fovY);
            if (DragFloatLabeled("FOV", fovDeg, 0.2f, 10.f, 120.f)) {
                cam->fovY = DegToRad(fovDeg);
                m_dirty = true;
            }
            if (DragFloatLabeled("Near", cam->nearZ, 0.01f, 0.01f, 10.f)) m_dirty = true;
            if (DragFloatLabeled("Far", cam->farZ, 1.f, 1.f, 2000.f)) m_dirty = true;
            if (cam->nearZ <= 0.f) cam->nearZ = 0.01f;
            if (cam->farZ <= cam->nearZ) cam->farZ = cam->nearZ + 1.f;
            if (ImGui::Checkbox("Primary", &cam->primary)) m_dirty = true;
            if (ImGui::Checkbox("Fly Mode", &cam->flyMode)) m_dirty = true;
            if (DragFloatLabeled("Move Speed", cam->moveSpeed, 0.1f, 0.1f, 40.f)) m_dirty = true;
            if (ImGui::Button("Remove Camera", ImVec2(-1, 0))) {
                scene.Registry().remove<CameraComponent>(entity);
                m_dirty = true;
            }
        }
    }

    if (auto* light = scene.Registry().try_get<DirectionalLightComponent>(entity)) {
        if (m_fontHeading) ImGui::PushFont(m_fontHeading);
        bool open = ImGui::CollapsingHeader("Directional Light", ImGuiTreeNodeFlags_DefaultOpen);
        if (m_fontHeading) ImGui::PopFont();
        if (open) {
            float color[3] = { light->color.x, light->color.y, light->color.z };
            if (ColorEditLabeled("Color", color, 3)) {
                light->color = { color[0], color[1], color[2] };
                m_dirty = true;
            }
            if (DragFloatLabeled("Intensity", light->intensity, 0.02f, 0.f, 8.f)) m_dirty = true;
            if (DragFloat3Labeled("Direction", light->direction, 0.01f)) m_dirty = true;
            float sky[3] = { light->skyAmbient.x, light->skyAmbient.y, light->skyAmbient.z };
            float ground[3] = { light->groundAmbient.x, light->groundAmbient.y, light->groundAmbient.z };
            if (ColorEditLabeled("Sky Ambient", sky, 3)) {
                light->skyAmbient = { sky[0], sky[1], sky[2] };
                m_dirty = true;
            }
            if (ColorEditLabeled("Ground Ambient", ground, 3)) {
                light->groundAmbient = { ground[0], ground[1], ground[2] };
                m_dirty = true;
            }
            if (ImGui::Checkbox("Cast Shadows", &light->castShadows)) m_dirty = true;
            if (ImGui::Button("Remove Directional Light", ImVec2(-1, 0))) {
                scene.Registry().remove<DirectionalLightComponent>(entity);
                m_dirty = true;
            }
        }
    }

    if (auto* light = scene.Registry().try_get<PointLightComponent>(entity)) {
        if (m_fontHeading) ImGui::PushFont(m_fontHeading);
        bool open = ImGui::CollapsingHeader("Point Light", ImGuiTreeNodeFlags_DefaultOpen);
        if (m_fontHeading) ImGui::PopFont();
        if (open) {
            float color[3] = { light->color.x, light->color.y, light->color.z };
            if (ColorEditLabeled("Color", color, 3)) {
                light->color = { color[0], color[1], color[2] };
                m_dirty = true;
            }
            if (DragFloatLabeled("Intensity", light->intensity, 0.02f, 0.f, 16.f)) m_dirty = true;
            if (DragFloatLabeled("Range", light->range, 0.05f, 0.1f, 64.f)) m_dirty = true;
            if (ImGui::Checkbox("Flicker", &light->flicker)) m_dirty = true;
            if (ImGui::Button("Remove Point Light", ImVec2(-1, 0))) {
                scene.Registry().remove<PointLightComponent>(entity);
                m_dirty = true;
            }
        }
    }

    if (auto* col = scene.Registry().try_get<ColliderComponent>(entity)) {
        if (m_fontHeading) ImGui::PushFont(m_fontHeading);
        bool open = ImGui::CollapsingHeader("Collider", ImGuiTreeNodeFlags_DefaultOpen);
        if (m_fontHeading) ImGui::PopFont();
        if (open) {
            if (DragFloat3Labeled("Half Extents", col->halfExtent)) m_dirty = true;
            if (DragFloat3Labeled("Offset", col->offset)) m_dirty = true;
            if (ImGui::Checkbox("Enabled", &col->enabled)) m_dirty = true;
            if (ImGui::Checkbox("Static", &col->isStatic)) m_dirty = true;
            if (ImGui::Button("Remove Collider", ImVec2(-1, 0))) {
                scene.Registry().remove<ColliderComponent>(entity);
                m_dirty = true;
            }
        }
    }

    ImGui::Separator();
    if (ImGui::Button("Add Component", ImVec2(-1, 0)))
        ImGui::OpenPopup("AddComponentPopup");
    if (ImGui::BeginPopup("AddComponentPopup")) {
        if (!scene.Registry().all_of<MeshRendererComponent>(entity) && ImGui::MenuItem("Mesh Renderer")) {
            auto& mesh = scene.Registry().emplace<MeshRendererComponent>(entity);
            mesh.meshId = AssetIds::Cube;
            mesh.materialId = AssetIds::MatDefault;
            m_dirty = true;
        }
        if (!scene.Registry().all_of<CameraComponent>(entity) && ImGui::MenuItem("Camera")) {
            scene.Registry().emplace<CameraComponent>(entity);
            m_dirty = true;
        }
        if (!scene.Registry().all_of<DirectionalLightComponent>(entity) && ImGui::MenuItem("Directional Light")) {
            scene.Registry().emplace<DirectionalLightComponent>(entity);
            m_dirty = true;
        }
        if (!scene.Registry().all_of<PointLightComponent>(entity) && ImGui::MenuItem("Point Light")) {
            scene.Registry().emplace<PointLightComponent>(entity);
            m_dirty = true;
        }
        if (!scene.Registry().all_of<ColliderComponent>(entity) && ImGui::MenuItem("Collider")) {
            scene.Registry().emplace<ColliderComponent>(entity);
            m_dirty = true;
        }
        ImGui::EndPopup();
    }
    ImGui::TextDisabled("ID, Tag, and Transform are required.");
    if (Playing())
        ImGui::EndDisabled();
    if (m_entityEditOpen && !ImGui::IsAnyItemActive() && !ImGuizmo::IsUsing())
        CommitEntityEdit(scene, "Inspector Edit");
    ImGui::End();
}

void Editor::DrawViewport(Scene& scene, ResourceManager& resources, Renderer& renderer) {
    m_viewportVisible = false;
    m_viewportHovered = false;
    m_viewportFocused = false;
    m_viewportW = 0;
    m_viewportH = 0;
    if (!ShowViewport) return;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("Viewport", &ShowViewport);
    ImGui::PopStyleVar();

    m_viewportHovered = ImGui::IsWindowHovered();
    m_viewportFocused = ImGui::IsWindowFocused();
    ImVec2 size = ImGui::GetContentRegionAvail();
    m_viewportW = (int)size.x;
    m_viewportH = (int)size.y;
    m_viewportVisible = ShowViewport && m_viewportW > 0 && m_viewportH > 0;

    if (m_viewportVisible && renderer.ViewportSRV()) {
        m_viewportMin = ImGui::GetCursorScreenPos();
        ImGui::Image((ImTextureID)renderer.ViewportSRV(), size);
        m_viewportMax = ImVec2(m_viewportMin.x + size.x, m_viewportMin.y + size.y);
        HandleViewportInteraction(scene, resources);
        if (Playing() && m_viewportHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            m_gameplayCaptured = true;
    }
    else {
        ImGui::TextUnformatted("Viewport unavailable");
    }
    ImGui::End();
}

void Editor::DrawConsole() {
    if (!ShowConsole) return;
    ImGui::Begin("Console", &ShowConsole);
    ImGui::Checkbox("Info", &m_filterInfo); ImGui::SameLine();
    ImGui::Checkbox("Warning", &m_filterWarning); ImGui::SameLine();
    ImGui::Checkbox("Error", &m_filterError); ImGui::SameLine();
    if (ImGui::Button("Clear")) m_logs.clear();
    ImGui::Separator();
    if (m_fontMono) ImGui::PushFont(m_fontMono);
    ImGui::BeginChild("ConsoleScroll");
    for (const auto& entry : m_logs) {
        if (entry.level == EditorLogLevel::Info && !m_filterInfo) continue;
        if (entry.level == EditorLogLevel::Warning && !m_filterWarning) continue;
        if (entry.level == EditorLogLevel::Error && !m_filterError) continue;
        ImVec4 color = Hex(0xE4E4E7);
        if (entry.level == EditorLogLevel::Warning) color = ImVec4(0.95f, 0.78f, 0.28f, 1);
        if (entry.level == EditorLogLevel::Error) color = ImVec4(0.95f, 0.38f, 0.32f, 1);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(color, "%s", entry.text.c_str());
        ImGui::PopTextWrapPos();
    }
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY())
        ImGui::SetScrollHereY(1.0f);
    ImGui::EndChild();
    if (m_fontMono) ImGui::PopFont();
    ImGui::End();
}

void Editor::DrawStats(Scene& scene, Renderer& renderer, float fps, float frameMs) {
    if (!ShowStats) return;
    ImGui::Begin("Statistics", &ShowStats);
    if (m_fontMono) ImGui::PushFont(m_fontMono);
    SceneInventory inv = scene.BuildInventory();
    ImGui::Text("FPS: %.1f", fps);
    ImGui::Text("Frame: %.2f ms", frameMs);
    ImGui::Text("Draw calls: %d", renderer.DrawCalls());
    ImGui::Text("Triangles: %d", renderer.Triangles());
    ImGui::Text("Entities: %d", inv.entityCount);
    ImGui::Text("Renderables: %d", inv.renderableCount);
    ImGui::Text("Lights: %d", inv.directionalLightCount + inv.pointLightCount);
    ImGui::Text("Colliders: %d", inv.colliderCount);
    ImGui::Text("Viewport: %d x %d", renderer.ViewportWidth(), renderer.ViewportHeight());
    ImGui::Text("Target recreates: %d", renderer.SceneTargetCreateCount());
    if (m_fontMono) ImGui::PopFont();
    ImGui::End();
}

void Editor::DrawRenderSettings(Scene& scene, Renderer& renderer) {
    if (!ShowRenderSettings) return;
    ImGui::Begin("Rendering", &ShowRenderSettings);
    bool shadows = renderer.ShadowsEnabled();
    bool fog = renderer.FogEnabled();
    bool bloom = renderer.BloomEnabled();
    bool wire = renderer.Wireframe();
    bool nrm = renderer.NormalMapsEnabled();
    if (ImGui::Checkbox("Shadows", &shadows)) renderer.SetShadowsEnabled(shadows);
    if (ImGui::Checkbox("Fog", &fog)) renderer.SetFogEnabled(fog);
    if (ImGui::Checkbox("Bloom", &bloom)) renderer.SetBloomEnabled(bloom);
    if (ImGui::Checkbox("Wireframe", &wire)) renderer.SetWireframe(wire);
    if (ImGui::Checkbox("Normal Maps", &nrm)) renderer.SetNormalMapsEnabled(nrm);

    ImGui::Separator();
    if (m_fontHeading) ImGui::PushFont(m_fontHeading);
    ImGui::TextUnformatted("Scene Environment");
    if (m_fontHeading) ImGui::PopFont();
    auto& env = scene.Environment();
    float zenith[3] = { env.skyZenith.x, env.skyZenith.y, env.skyZenith.z };
    float horizon[3] = { env.skyHorizon.x, env.skyHorizon.y, env.skyHorizon.z };
    float fogColor[3] = { env.fogColor.x, env.fogColor.y, env.fogColor.z };
    if (Playing()) ImGui::BeginDisabled();
    if (!Playing() && !m_environmentEditOpen)
        BeginEnvironmentEdit(scene);
    if (ColorEditLabeled("Sky Zenith", zenith, 3)) {
        env.skyZenith = { zenith[0], zenith[1], zenith[2] };
        m_dirty = true;
    }
    if (ColorEditLabeled("Sky Horizon", horizon, 3)) {
        env.skyHorizon = { horizon[0], horizon[1], horizon[2] };
        m_dirty = true;
    }
    if (ColorEditLabeled("Fog Color", fogColor, 3)) {
        env.fogColor = { fogColor[0], fogColor[1], fogColor[2] };
        m_dirty = true;
    }
    if (DragFloatLabeled("Fog Start", env.fogStart, 0.2f, 0.f, 200.f)) m_dirty = true;
    if (DragFloatLabeled("Fog End", env.fogEnd, 0.2f, 1.f, 400.f)) m_dirty = true;
    if (m_environmentEditOpen && !ImGui::IsAnyItemActive())
        CommitEnvironmentEdit(scene);
    if (Playing()) ImGui::EndDisabled();
    ImGui::End();
}

void Editor::Draw(Scene& scene, ResourceManager& resources, Renderer& renderer, float fps, float frameMs) {
    DrawDockspace();
    DrawMenuBar(scene, resources);
    DrawToolbar(scene, resources);
    ImGuiID dockId = ImGui::GetID("KrakenDockSpace");
    ImGui::DockSpace(dockId, ImVec2(0, 0), ImGuiDockNodeFlags_None);
    ImGui::End();
    DrawHierarchy(scene, resources);
    if (!m_hierarchyFocused) {
        ImGui::SetWindowFocus("Hierarchy");
        m_hierarchyFocused = true;
    }
    DrawInspector(scene, resources);
    DrawViewport(scene, resources, renderer);
    DrawConsole();
    DrawStats(scene, renderer, fps, frameMs);
    DrawRenderSettings(scene, renderer);
    DrawContentBrowser(scene, resources);
    HandleShortcuts(scene, resources);

    DrawAboutDialog();

    if (m_showClosePrompt) {
        ImGui::OpenPopup("Unsaved Changes");
        m_showClosePrompt = false;
    }
    if (ImGui::BeginPopupModal("Unsaved Changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("The scene has unsaved changes.");
        if (ImGui::Button("Save and Close")) {
            SaveScene(scene, resources);
            m_wantsClose = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Close Without Saving")) {
            m_dirty = false;
            m_wantsClose = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel"))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

}
