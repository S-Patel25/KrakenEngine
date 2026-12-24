#pragma once
#include "Engine.h"
#include "Scene.h"
#include "ResourceManager.h"
#include "EditorCommands.h"
#include "../vendor/imgui/imgui.h"
#include <string>
#include <vector>

enum class EditorLogLevel { Info, Warning, Error };

struct EditorLogEntry {
    EditorLogLevel level = EditorLogLevel::Info;
    std::string text;
};

enum class GizmoOperation { Select, Translate, Rotate, Scale };
enum class GizmoMode { Local, World };
enum class EditorPlayMode { Edit, Play };

class Editor {
public:
    bool Init(HWND hwnd, Renderer& renderer, ResourceManager& resources);
    void Shutdown();
    std::wstring WindowTitle() const;

    void BeginFrame();
    void Draw(Scene& scene, ResourceManager& resources, Renderer& renderer,
        float fps, float frameMs);
    void EndFrame(Renderer& renderer);

    void UpdateCamera(float dt, HWND hwnd);
    void ApplyCamera(Renderer& renderer) const;
    void HandleShortcuts(Scene& scene, ResourceManager& resources);
    void Undo(Scene& scene, ResourceManager& resources);
    void Redo(Scene& scene, ResourceManager& resources);
    void FocusSelected(Scene& scene, ResourceManager& resources);

    void Log(EditorLogLevel level, const std::string& text);
    void MarkDirty() { m_dirty = true; }
    bool Dirty() const { return m_dirty; }
    void ClearDirty() { m_dirty = false; }

    bool WantsClose() const { return m_wantsClose; }
    bool ConfirmClose();
    bool SaveScene(Scene& scene, ResourceManager& resources);
    bool SaveSceneAs(Scene& scene, ResourceManager& resources);
    bool NewScene(Scene& scene, ResourceManager& resources);
    bool OpenScene(Scene& scene, ResourceManager& resources);
    bool LoadSceneFromPath(Scene& scene, ResourceManager& resources, const std::string& path);

    int ViewportWidth() const { return m_viewportW; }
    int ViewportHeight() const { return m_viewportH; }
    bool ViewportVisible() const { return m_viewportVisible; }
    bool ViewportHovered() const { return m_viewportHovered; }
    bool ViewportFocused() const { return m_viewportFocused; }
    bool GameplayCaptured() const { return m_gameplayCaptured; }
    void SetGameplayCaptured(bool captured) { m_gameplayCaptured = captured; }

    EntityID SelectedID() const { return m_selected; }
    void SetSelectedID(EntityID id) { m_selected = id; }
    const Camera& EditorCamera() const { return m_camera; }

    bool Playing() const { return m_playMode == EditorPlayMode::Play; }
    bool ConsumePlayRequest();
    bool ConsumeStopRequest();
    void EnterPlayMode();
    void LeavePlayMode();

    void SetSceneIdentity(const std::string& path, const std::string& name);

    bool ShowHierarchy = true;
    bool ShowInspector = true;
    bool ShowViewport = true;
    bool ShowConsole = true;
    bool ShowStats = true;
    bool ShowRenderSettings = true;
    bool ShowContentBrowser = true;

private:
    void ApplyTheme();
    void LoadFonts(HWND hwnd);
    void LoadBranding(Renderer& renderer, ResourceManager& resources);
    void BuildDefaultLayout(unsigned int dockId, const ImVec2& size);
    void DrawDockspace();
    void DrawMenuBar(Scene& scene, ResourceManager& resources);
    void DrawToolbar(Scene& scene, ResourceManager& resources);
    void DrawAboutDialog();
    void DrawHierarchy(Scene& scene, ResourceManager& resources);
    void DrawInspector(Scene& scene, ResourceManager& resources);
    void DrawViewport(Scene& scene, ResourceManager& resources, Renderer& renderer);
    void DrawConsole();
    void DrawStats(Scene& scene, Renderer& renderer, float fps, float frameMs);
    void DrawRenderSettings(Scene& scene, Renderer& renderer);
    void DrawMaterialInspector(ResourceManager& resources, const std::string& materialId);
    void DrawContentBrowser(Scene& scene, ResourceManager& resources);
    void DrawUnsavedPrompt(Scene& scene, ResourceManager& resources);
    void ReleaseMouseCapture(HWND hwnd);

    void HandleViewportInteraction(Scene& scene, ResourceManager& resources);
    void DrawGizmo(Scene& scene, ResourceManager& resources);
    void DrawSelectionBounds(Scene& scene, ResourceManager& resources);
    EntityID PickEntity(Scene& scene, ResourceManager& resources, float localX, float localY) const;
    bool PickSceneHit(Scene& scene, ResourceManager& resources, float localX, float localY,
        EntityID& hitId, XMFLOAT3& hitPoint) const;
    void BuildPickRay(float localX, float localY, XMFLOAT3& origin, XMFLOAT3& dir) const;

    EntityID CreateAuthoredEntity(Scene& scene, ResourceManager& resources, const char* type, const char* meshId = nullptr,
        const XMFLOAT3* spawnOverride = nullptr);
    void DuplicateSelected(Scene& scene);
    void DeleteSelected(Scene& scene);
    void PushCreatedEntity(Scene& scene, EntityID id);
    void RecordEntityEdit(Scene& scene, const EntitySnapshot& before, const char* name);
    void BeginEntityEdit(Scene& scene);
    void CommitEntityEdit(Scene& scene, const char* name);
    void BeginMaterialEdit(ResourceManager& resources, const std::string& materialId);
    void CommitMaterialEdit(ResourceManager& resources);
    void BeginEnvironmentEdit(Scene& scene);
    void CommitEnvironmentEdit(Scene& scene);
    XMFLOAT3 SpawnPosition() const;
    XMFLOAT3 PlacementForMesh(Scene& scene, ResourceManager& resources, const char* meshId, float localX, float localY) const;
    bool AuthoringContextActive() const;
    std::string UniqueEntityName(Scene& scene, const std::string& base) const;

    void RefreshContent();
    bool ImportAssetDialog(ResourceManager& resources);
    bool PromptSaveIfDirty(Scene& scene, ResourceManager& resources);
    void ResetSceneDependentState();
    std::string MakeProjectRelative(const std::string& absolute) const;
    std::string UniqueAssetPath(const std::string& directory, const std::string& filename) const;

    Camera m_camera{ 1280, 720 };
    EntityID m_selected = 0;
    EntityID m_selectionBeforePlay = 0;
    char m_filter[128] = {};
    char m_renameBuf[128] = {};
    char m_contentSearch[128] = {};
    int m_viewportW = 0;
    int m_viewportH = 0;
    ImVec2 m_viewportMin{};
    ImVec2 m_viewportMax{};
    bool m_viewportVisible = false;
    bool m_viewportHovered = false;
    bool m_viewportFocused = false;
    bool m_navigating = false;
    bool m_dirty = false;
    bool m_materialDirty = false;
    bool m_wantsClose = false;
    bool m_showClosePrompt = false;
    bool m_initialized = false;
    bool m_layoutBuilt = false;
    bool m_resetLayout = false;
    bool m_hierarchyFocused = false;
    bool m_showAbout = false;
    bool m_openRename = false;
    bool m_entityEditOpen = false;
    bool m_materialEditOpen = false;
    bool m_environmentEditOpen = false;
    EntitySnapshot m_entityEditBefore;
    MaterialAsset m_materialEditBefore;
    SceneEnvironment m_environmentEditBefore;
    EditorCommandHistory m_history;
    bool m_playRequested = false;
    bool m_stopRequested = false;
    bool m_gameplayCaptured = false;
    bool m_gizmoUsing = false;
    bool m_snapEnabled = false;
    bool m_contentGrid = true;
    bool m_pendingNew = false;
    bool m_pendingOpen = false;
    bool m_showUnsavedPrompt = false;
    float m_cameraSpeed = 6.0f;
    float m_dpiScale = 1.0f;
    float m_snapTranslate = 0.5f;
    float m_snapRotate = 15.0f;
    float m_snapScale = 0.1f;
    GizmoOperation m_gizmoOp = GizmoOperation::Translate;
    GizmoMode m_gizmoMode = GizmoMode::World;
    EditorPlayMode m_playMode = EditorPlayMode::Edit;
    std::string m_scenePath;
    std::string m_sceneName = "Temple of the Blade";
    std::string m_status;
    std::string m_projectRoot;
    std::string m_iniPath;
    std::string m_contentFolder;
    std::vector<EditorLogEntry> m_logs;
    std::vector<std::string> m_contentEntries;
    bool m_filterInfo = true;
    bool m_filterWarning = true;
    bool m_filterError = true;
    HWND m_hwnd = nullptr;
    ImFont* m_fontUi = nullptr;
    ImFont* m_fontHeading = nullptr;
    ImFont* m_fontMono = nullptr;
    Texture m_logo;
    Texture m_icon;
    bool m_brandingLoaded = false;
};
