#include "../include/Editor.h"
#include "../include/EditorCommands.h"
#include "../include/EditorLog.h"
#include "../include/SceneSerializer.h"
#include "../include/AssetIds.h"
#include "../vendor/imgui/imgui.h"
#include "../vendor/imgui/imgui_internal.h"
#include "../vendor/imguizmo/ImGuizmo.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <commdlg.h>
#include <cstring>
#include <filesystem>
#include <memory>

namespace fs = std::filesystem;

static float RadToDeg(float r) { return r * 57.2957795f; }
static float DegToRad(float d) { return d * 0.0174532925f; }

static const char* FileNameOf(const std::string& path) {
    size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path.c_str() : path.c_str() + slash + 1;
}

static std::string ToLower(std::string text) {
    for (char& c : text) c = (char)tolower((unsigned char)c);
    return text;
}

static std::string ExtensionOf(const std::string& path) {
    std::string name = FileNameOf(path);
    size_t dot = name.find_last_of('.');
    return dot == std::string::npos ? std::string() : ToLower(name.substr(dot));
}

static void XMToImGuizmo(const XMMATRIX& matrix, float out[16]) {
    XMFLOAT4X4 stored;
    XMStoreFloat4x4(&stored, matrix);
    memcpy(out, &stored, sizeof(float) * 16);
}

static XMMATRIX ImGuizmoToXM(const float in[16]) {
    XMFLOAT4X4 stored;
    memcpy(&stored, in, sizeof(float) * 16);
    return XMLoadFloat4x4(&stored);
}

static bool IntersectRayAABB(const XMFLOAT3& origin, const XMFLOAT3& dir,
    const XMFLOAT3& bmin, const XMFLOAT3& bmax, float& tHit)
{
    float tmin = 0.f;
    float tmax = 1e30f;
    const float* o = &origin.x;
    const float* d = &dir.x;
    const float* mn = &bmin.x;
    const float* mx = &bmax.x;
    for (int i = 0; i < 3; i++) {
        if (fabsf(d[i]) < 1e-8f) {
            if (o[i] < mn[i] || o[i] > mx[i]) return false;
            continue;
        }
        float inv = 1.f / d[i];
        float t0 = (mn[i] - o[i]) * inv;
        float t1 = (mx[i] - o[i]) * inv;
        if (t0 > t1) std::swap(t0, t1);
        tmin = std::max(tmin, t0);
        tmax = std::min(tmax, t1);
        if (tmax < tmin) return false;
    }
    tHit = tmin;
    return true;
}

static bool IntersectRayTriangle(const XMFLOAT3& origin, const XMFLOAT3& dir,
    const XMFLOAT3& a, const XMFLOAT3& b, const XMFLOAT3& c, float& tHit)
{
    const float eps = 1e-7f;
    XMFLOAT3 e1 = { b.x - a.x, b.y - a.y, b.z - a.z };
    XMFLOAT3 e2 = { c.x - a.x, c.y - a.y, c.z - a.z };
    XMFLOAT3 p = {
        dir.y * e2.z - dir.z * e2.y,
        dir.z * e2.x - dir.x * e2.z,
        dir.x * e2.y - dir.y * e2.x
    };
    float det = e1.x * p.x + e1.y * p.y + e1.z * p.z;
    // Clockwise front faces, matching D3D11 FrontCounterClockwise = FALSE.
    // Back faces are culled for opaque geometry, so picking ignores them.
    if (det < eps)
        return false;
    float inv = 1.f / det;
    XMFLOAT3 tvec = { origin.x - a.x, origin.y - a.y, origin.z - a.z };
    float u = (tvec.x * p.x + tvec.y * p.y + tvec.z * p.z) * inv;
    if (u < 0.f || u > 1.f)
        return false;
    XMFLOAT3 q = {
        tvec.y * e1.z - tvec.z * e1.y,
        tvec.z * e1.x - tvec.x * e1.z,
        tvec.x * e1.y - tvec.y * e1.x
    };
    float v = (dir.x * q.x + dir.y * q.y + dir.z * q.z) * inv;
    if (v < 0.f || u + v > 1.f)
        return false;
    float t = (e2.x * q.x + e2.y * q.y + e2.z * q.z) * inv;
    if (t <= eps)
        return false;
    tHit = t;
    return true;
}

static void MeshLocalBounds(const Mesh* mesh, XMFLOAT3& bmin, XMFLOAT3& bmax) {
    if (!mesh || mesh->vertices.empty()) {
        bmin = { -0.5f, -0.5f, -0.5f };
        bmax = { 0.5f, 0.5f, 0.5f };
        return;
    }
    bmin = bmax = mesh->vertices[0].position;
    for (const auto& v : mesh->vertices) {
        bmin.x = std::min(bmin.x, v.position.x);
        bmin.y = std::min(bmin.y, v.position.y);
        bmin.z = std::min(bmin.z, v.position.z);
        bmax.x = std::max(bmax.x, v.position.x);
        bmax.y = std::max(bmax.y, v.position.y);
        bmax.z = std::max(bmax.z, v.position.z);
    }
}

static XMMATRIX EntityPickMatrix(Scene& scene, entt::entity entity) {
    const auto& transform = scene.Registry().get<TransformComponent>(entity);
    if (auto* mesh = scene.Registry().try_get<MeshRendererComponent>(entity))
        return mesh->WorldMatrix(transform);
    return transform.WorldMatrix();
}

static bool OpenNativeDialog(HWND hwnd, bool save, const wchar_t* filter, const wchar_t* defExt,
    const std::wstring& initialDir, std::string& outPath)
{
    wchar_t file[MAX_PATH] = {};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrInitialDir = initialDir.empty() ? nullptr : initialDir.c_str();
    ofn.lpstrDefExt = defExt;
    ofn.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    BOOL ok = save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
    if (!ok) return false;
    char narrow[MAX_PATH * 2] = {};
    WideCharToMultiByte(CP_UTF8, 0, file, -1, narrow, sizeof(narrow), nullptr, nullptr);
    outPath = narrow;
    return true;
}

bool Editor::ConsumePlayRequest() {
    bool value = m_playRequested;
    m_playRequested = false;
    return value;
}

bool Editor::ConsumeStopRequest() {
    bool value = m_stopRequested;
    m_stopRequested = false;
    return value;
}

void Editor::EnterPlayMode() {
    m_selectionBeforePlay = m_selected;
    m_playMode = EditorPlayMode::Play;
    m_gizmoUsing = false;
    m_gameplayCaptured = false;
    ReleaseMouseCapture(m_hwnd);
}

void Editor::LeavePlayMode() {
    m_playMode = EditorPlayMode::Edit;
    m_selected = m_selectionBeforePlay;
    m_gameplayCaptured = false;
    ReleaseMouseCapture(m_hwnd);
}

void Editor::SetSceneIdentity(const std::string& path, const std::string& name) {
    m_scenePath = path;
    m_sceneName = name.empty() ? "Untitled" : name;
}

std::wstring Editor::WindowTitle() const {
    std::wstring title = L"Kraken Engine Project: ";
    title += std::wstring(m_sceneName.begin(), m_sceneName.end());
    if (m_dirty) title += L" *";
    return title;
}

XMFLOAT3 Editor::SpawnPosition() const {
    XMVECTOR eye = m_camera.GetPosition();
    XMMATRIX rot = XMMatrixRotationRollPitchYaw(m_camera.GetPitch(), m_camera.GetYaw(), 0.f);
    XMVECTOR forward = XMVector3TransformCoord(XMVectorSet(0, 0, 1, 0), rot);
    XMVECTOR pos = XMVectorAdd(eye, XMVectorScale(forward, 4.0f));
    XMFLOAT3 out;
    XMStoreFloat3(&out, pos);
    return out;
}

std::string Editor::UniqueEntityName(Scene& scene, const std::string& base) const {
    auto view = scene.Registry().view<TagComponent>();
    auto exists = [&](const std::string& name) {
        for (auto entity : view) {
            if (view.get<TagComponent>(entity).name == name)
                return true;
        }
        return false;
    };
    if (!exists(base)) return base;
    for (int i = 2; i < 1000; i++) {
        std::string candidate = base + " " + std::to_string(i);
        if (!exists(candidate)) return candidate;
    }
    return base + " Copy";
}

EntityID Editor::CreateAuthoredEntity(Scene& scene, ResourceManager& resources, const char* type, const char* meshId,
    const XMFLOAT3* spawnOverride) {
    if (Playing()) return 0;
    std::string name = UniqueEntityName(scene, type);
    auto entity = scene.CreateEntity(name);
    auto& transform = scene.Registry().get<TransformComponent>(entity);
    transform.position = spawnOverride ? *spawnOverride : SpawnPosition();
    EntityID id = scene.Registry().get<IDComponent>(entity).id;

    auto addMesh = [&](const char* mesh, const char* material) {
        auto& renderer = scene.Registry().emplace<MeshRendererComponent>(entity);
        renderer.meshId = mesh;
        renderer.materialId = material;
        resources.LoadMesh(mesh);
        resources.LoadMaterial(material);
    };

    if (strcmp(type, "Cube") == 0) addMesh(AssetIds::Cube, AssetIds::MatDefault);
    else if (strcmp(type, "Plane") == 0) addMesh(AssetIds::Plane, AssetIds::MatDefault);
    else if (strcmp(type, "Cylinder") == 0) addMesh(AssetIds::Cylinder, AssetIds::MatDefault);
    else if (strcmp(type, "Sphere") == 0) addMesh(AssetIds::Sphere, AssetIds::MatDefault);
    else if (strcmp(type, "Mesh") == 0 && meshId) addMesh(meshId, AssetIds::MatDefault);
    else if (strcmp(type, "Point Light") == 0)
        scene.Registry().emplace<PointLightComponent>(entity);
    else if (strcmp(type, "Directional Light") == 0)
        scene.Registry().emplace<DirectionalLightComponent>(entity);
    else if (strcmp(type, "Camera") == 0) {
        auto& cam = scene.Registry().emplace<CameraComponent>(entity);
        cam.primary = false;
        cam.yaw = m_camera.GetYaw();
        cam.pitch = m_camera.GetPitch();
    }

    m_selected = id;
    m_dirty = true;
    PushCreatedEntity(scene, id);
    Log(EditorLogLevel::Info, std::string("Created ") + name);
    return id;
}

void Editor::PushCreatedEntity(Scene& scene, EntityID id) {
    m_history.Push(std::make_unique<CreateEntityCommand>(CaptureEntity(scene, id)));
}

void Editor::DuplicateSelected(Scene& scene) {
    if (Playing() || m_selected == 0) return;
    auto src = scene.Find(m_selected);
    if (!scene.IsValid(src)) return;

    const auto& tag = scene.Registry().get<TagComponent>(src);
    auto dst = scene.CreateEntity(UniqueEntityName(scene, tag.name + " Copy"));
    scene.Registry().get<TransformComponent>(dst) = scene.Registry().get<TransformComponent>(src);
    if (auto* mesh = scene.Registry().try_get<MeshRendererComponent>(src))
        scene.Registry().emplace<MeshRendererComponent>(dst, *mesh);
    if (auto* cam = scene.Registry().try_get<CameraComponent>(src)) {
        auto copy = *cam;
        copy.primary = false;
        scene.Registry().emplace<CameraComponent>(dst, copy);
    }
    if (auto* light = scene.Registry().try_get<DirectionalLightComponent>(src))
        scene.Registry().emplace<DirectionalLightComponent>(dst, *light);
    if (auto* light = scene.Registry().try_get<PointLightComponent>(src))
        scene.Registry().emplace<PointLightComponent>(dst, *light);
    if (auto* col = scene.Registry().try_get<ColliderComponent>(src)) {
        auto copy = *col;
        copy.bodyIndex = -1;
        scene.Registry().emplace<ColliderComponent>(dst, copy);
    }
    m_selected = scene.Registry().get<IDComponent>(dst).id;
    m_dirty = true;
    PushCreatedEntity(scene, m_selected);
    Log(EditorLogLevel::Info, "Duplicated entity");
}

void Editor::DeleteSelected(Scene& scene) {
    if (Playing() || m_selected == 0) return;
    auto entity = scene.Find(m_selected);
    if (!scene.IsValid(entity)) {
        m_selected = 0;
        return;
    }
    EntitySnapshot snapshot = CaptureEntity(scene, m_selected);
    scene.DestroyEntity(entity);
    m_selected = 0;
    m_dirty = true;
    m_history.Push(std::make_unique<DeleteEntityCommand>(std::move(snapshot)));
    Log(EditorLogLevel::Info, "Deleted entity");
}

void Editor::BuildPickRay(float localX, float localY, XMFLOAT3& origin, XMFLOAT3& dir) const {
    float ndcX = (2.f * localX / (float)m_viewportW) - 1.f;
    float ndcY = 1.f - (2.f * localY / (float)m_viewportH);
    XMMATRIX view = XMMatrixLookAtLH(
        m_camera.GetPosition(),
        XMVectorAdd(m_camera.GetPosition(), XMVector3TransformCoord(XMVectorSet(0, 0, 1, 0),
            XMMatrixRotationRollPitchYaw(m_camera.GetPitch(), m_camera.GetYaw(), 0.f))),
        XMVectorSet(0, 1, 0, 0));
    float aspect = (float)m_viewportW / (float)std::max(1, m_viewportH);
    XMMATRIX proj = XMMatrixPerspectiveFovLH(XMConvertToRadians(62.f), aspect, 0.1f, 200.f);
    XMMATRIX inv = XMMatrixInverse(nullptr, view * proj);

    XMVECTOR nearP = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 0.f, 1.f), inv);
    XMVECTOR farP = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 1.f, 1.f), inv);
    XMFLOAT3 farPos;
    XMStoreFloat3(&origin, nearP);
    XMStoreFloat3(&farPos, farP);
    dir = { farPos.x - origin.x, farPos.y - origin.y, farPos.z - origin.z };
}

bool Editor::PickSceneHit(Scene& scene, ResourceManager& resources, float localX, float localY,
    EntityID& hitId, XMFLOAT3& hitPoint) const
{
    hitId = 0;
    hitPoint = {};
    if (m_viewportW <= 0 || m_viewportH <= 0) return false;

    XMFLOAT3 origin, dir;
    BuildPickRay(localX, localY, origin, dir);
    XMFLOAT3 farPos = { origin.x + dir.x, origin.y + dir.y, origin.z + dir.z };

    float bestT = 1e30f;
    auto viewEntities = scene.Registry().view<IDComponent, TransformComponent>();
    for (auto entity : viewEntities) {
        const auto& id = viewEntities.get<IDComponent>(entity);
        auto* mesh = scene.Registry().try_get<MeshRendererComponent>(entity);
        if (mesh && !mesh->visible) continue;

        const Mesh* cpu = mesh ? resources.GetCpuMesh(mesh->meshId) : nullptr;
        XMFLOAT3 bmin, bmax;
        if (mesh) MeshLocalBounds(cpu, bmin, bmax);
        else {
            bmin = { -0.35f, -0.35f, -0.35f };
            bmax = { 0.35f, 0.35f, 0.35f };
        }

        XMMATRIX world = EntityPickMatrix(const_cast<Scene&>(scene), entity);
        XMVECTOR det;
        XMMATRIX invWorld = XMMatrixInverse(&det, world);
        if (XMVectorGetX(XMVectorAbs(det)) < 1e-8f) continue;

        XMFLOAT3 localOrigin, localDirEnd;
        XMStoreFloat3(&localOrigin, XMVector3TransformCoord(XMLoadFloat3(&origin), invWorld));
        XMStoreFloat3(&localDirEnd, XMVector3TransformCoord(XMLoadFloat3(&farPos), invWorld));
        XMFLOAT3 localDir = {
            localDirEnd.x - localOrigin.x,
            localDirEnd.y - localOrigin.y,
            localDirEnd.z - localOrigin.z
        };
        float t = 0.f;
        if (!IntersectRayAABB(localOrigin, localDir, bmin, bmax, t))
            continue;
        if (!mesh && t <= 1e-4f)
            continue;

        float hitT = t;
        bool triangleHit = false;
        if (cpu && !cpu->indices.empty()) {
            float nearest = 1e30f;
            for (size_t i = 0; i + 2 < cpu->indices.size(); i += 3) {
                UINT i0 = cpu->indices[i], i1 = cpu->indices[i + 1], i2 = cpu->indices[i + 2];
                if (i0 >= cpu->vertices.size() || i1 >= cpu->vertices.size() || i2 >= cpu->vertices.size())
                    continue;
                float triT = 0.f;
                if (IntersectRayTriangle(localOrigin, localDir,
                    cpu->vertices[i0].position, cpu->vertices[i1].position, cpu->vertices[i2].position, triT)) {
                    if (triT < nearest) {
                        nearest = triT;
                        triangleHit = true;
                    }
                }
            }
            if (!triangleHit)
                continue;
            hitT = nearest;
        }

        if (hitT < bestT) {
            bestT = hitT;
            hitId = id.id;
            XMVECTOR localHit = XMVectorAdd(XMLoadFloat3(&localOrigin), XMVectorScale(XMLoadFloat3(&localDir), hitT));
            XMStoreFloat3(&hitPoint, XMVector3TransformCoord(localHit, world));
        }
    }

    XMMATRIX view = XMMatrixLookAtLH(
        m_camera.GetPosition(),
        XMVectorAdd(m_camera.GetPosition(), XMVector3TransformCoord(XMVectorSet(0, 0, 1, 0),
            XMMatrixRotationRollPitchYaw(m_camera.GetPitch(), m_camera.GetYaw(), 0.f))),
        XMVectorSet(0, 1, 0, 0));
    float aspect = (float)m_viewportW / (float)std::max(1, m_viewportH);
    XMMATRIX viewProj = view * XMMatrixPerspectiveFovLH(XMConvertToRadians(62.f), aspect, 0.1f, 200.f);
    XMFLOAT3 camPos;
    XMStoreFloat3(&camPos, m_camera.GetPosition());
    for (auto entity : viewEntities) {
        if (scene.Registry().try_get<MeshRendererComponent>(entity))
            continue;
        const auto& transform = viewEntities.get<TransformComponent>(entity);
        XMVECTOR clip = XMVector3TransformCoord(XMLoadFloat3(&transform.position), viewProj);
        XMFLOAT3 ndc;
        XMStoreFloat3(&ndc, clip);
        if (ndc.z < 0.f || ndc.z > 1.f)
            continue;
        float sx = (ndc.x * 0.5f + 0.5f) * (float)m_viewportW;
        float sy = (1.f - (ndc.y * 0.5f + 0.5f)) * (float)m_viewportH;
        float dx = sx - localX;
        float dy = sy - localY;
        if (dx * dx + dy * dy > 14.f * 14.f)
            continue;
        float dist = sqrtf(
            (transform.position.x - camPos.x) * (transform.position.x - camPos.x) +
            (transform.position.y - camPos.y) * (transform.position.y - camPos.y) +
            (transform.position.z - camPos.z) * (transform.position.z - camPos.z));
        float t = dist / 200.f;
        if (t < bestT) {
            bestT = t;
            hitId = viewEntities.get<IDComponent>(entity).id;
            hitPoint = transform.position;
        }
    }
    return hitId != 0;
}

EntityID Editor::PickEntity(Scene& scene, ResourceManager& resources, float localX, float localY) const {
    EntityID hitId = 0;
    XMFLOAT3 hitPoint{};
    PickSceneHit(scene, resources, localX, localY, hitId, hitPoint);
    return hitId;
}

void Editor::DrawSelectionBounds(Scene& scene, ResourceManager& resources) {
    if (m_selected == 0 || Playing()) return;
    auto entity = scene.Find(m_selected);
    if (!scene.IsValid(entity)) return;

    XMFLOAT3 bmin, bmax;
    if (auto* mesh = scene.Registry().try_get<MeshRendererComponent>(entity)) {
        if (!mesh->visible) return;
        MeshLocalBounds(resources.GetCpuMesh(mesh->meshId), bmin, bmax);
    }
    else {
        bmin = { -0.35f, -0.35f, -0.35f };
        bmax = { 0.35f, 0.35f, 0.35f };
    }

    XMMATRIX world = EntityPickMatrix(scene, entity);
    XMMATRIX view = XMMatrixLookAtLH(
        m_camera.GetPosition(),
        XMVectorAdd(m_camera.GetPosition(), XMVector3TransformCoord(XMVectorSet(0, 0, 1, 0),
            XMMatrixRotationRollPitchYaw(m_camera.GetPitch(), m_camera.GetYaw(), 0.f))),
        XMVectorSet(0, 1, 0, 0));
    float aspect = (float)m_viewportW / (float)std::max(1, m_viewportH);
    XMMATRIX viewProj = view * XMMatrixPerspectiveFovLH(XMConvertToRadians(62.f), aspect, 0.1f, 200.f);

    XMFLOAT3 corners[8] = {
        { bmin.x, bmin.y, bmin.z }, { bmax.x, bmin.y, bmin.z },
        { bmax.x, bmax.y, bmin.z }, { bmin.x, bmax.y, bmin.z },
        { bmin.x, bmin.y, bmax.z }, { bmax.x, bmin.y, bmax.z },
        { bmax.x, bmax.y, bmax.z }, { bmin.x, bmax.y, bmax.z }
    };
    ImVec2 pts[8];
    bool visible[8] = {};
    for (int i = 0; i < 8; i++) {
        XMVECTOR clip = XMVector3TransformCoord(XMLoadFloat3(&corners[i]), world * viewProj);
        XMFLOAT3 ndc;
        XMStoreFloat3(&ndc, clip);
        if (ndc.z < 0.f || ndc.z > 1.f) continue;
        pts[i] = ImVec2(
            m_viewportMin.x + (ndc.x * 0.5f + 0.5f) * (float)m_viewportW,
            m_viewportMin.y + (1.f - (ndc.y * 0.5f + 0.5f)) * (float)m_viewportH);
        visible[i] = true;
    }
    const int edges[12][2] = {
        {0,1},{1,2},{2,3},{3,0},{4,5},{5,6},{6,7},{7,4},{0,4},{1,5},{2,6},{3,7}
    };
    ImDrawList* draw = ImGui::GetWindowDrawList();
    for (auto& edge : edges) {
        if (visible[edge[0]] && visible[edge[1]])
            draw->AddLine(pts[edge[0]], pts[edge[1]], IM_COL32(130, 170, 255, 220), 1.5f);
    }
}

void Editor::DrawGizmo(Scene& scene, ResourceManager& resources) {
    (void)resources;
    m_gizmoUsing = false;
    if (Playing() || m_gizmoOp == GizmoOperation::Select || m_selected == 0)
        return;
    auto entity = scene.Find(m_selected);
    if (!scene.IsValid(entity)) return;

    auto& transform = scene.Registry().get<TransformComponent>(entity);
    auto* mesh = scene.Registry().try_get<MeshRendererComponent>(entity);
    XMMATRIX world = mesh ? mesh->WorldMatrix(transform) : transform.WorldMatrix();

    float view[16], proj[16], matrix[16];
    XMMATRIX viewM = XMMatrixLookAtLH(
        m_camera.GetPosition(),
        XMVectorAdd(m_camera.GetPosition(), XMVector3TransformCoord(XMVectorSet(0, 0, 1, 0),
            XMMatrixRotationRollPitchYaw(m_camera.GetPitch(), m_camera.GetYaw(), 0.f))),
        XMVectorSet(0, 1, 0, 0));
    float aspect = (float)m_viewportW / (float)std::max(1, m_viewportH);
    XMMATRIX projM = XMMatrixPerspectiveFovLH(XMConvertToRadians(62.f), aspect, 0.1f, 200.f);
    XMToImGuizmo(viewM, view);
    XMToImGuizmo(projM, proj);
    XMToImGuizmo(world, matrix);

    ImGuizmo::SetDrawlist(ImGui::GetWindowDrawList());
    ImGuizmo::SetRect(m_viewportMin.x, m_viewportMin.y, (float)m_viewportW, (float)m_viewportH);
    ImGuizmo::SetOrthographic(false);

    ImGuizmo::OPERATION op = ImGuizmo::TRANSLATE;
    if (m_gizmoOp == GizmoOperation::Rotate) op = ImGuizmo::ROTATE;
    if (m_gizmoOp == GizmoOperation::Scale) op = ImGuizmo::SCALE;
    ImGuizmo::MODE mode = m_gizmoMode == GizmoMode::Local ? ImGuizmo::LOCAL : ImGuizmo::WORLD;
    float snap[3] = { m_snapTranslate, m_snapTranslate, m_snapTranslate };
    if (op == ImGuizmo::ROTATE) snap[0] = snap[1] = snap[2] = m_snapRotate;
    if (op == ImGuizmo::SCALE) snap[0] = snap[1] = snap[2] = m_snapScale;

    if (ImGuizmo::IsUsing() && !m_entityEditOpen)
        BeginEntityEdit(scene);

    if (ImGuizmo::Manipulate(view, proj, op, mode, matrix, nullptr, m_snapEnabled ? snap : nullptr)) {
        XMMATRIX newWorld = ImGuizmoToXM(matrix);
        if (mesh) {
            XMMATRIX invPivot = XMMatrixTranslation(-mesh->localPivot.x, -mesh->localPivot.y, -mesh->localPivot.z);
            newWorld = invPivot * newWorld;
        }
        float translation[3], rotation[3], scale[3];
        float decomposed[16];
        XMToImGuizmo(newWorld, decomposed);
        ImGuizmo::DecomposeMatrixToComponents(decomposed, translation, rotation, scale);
        if (m_gizmoOp == GizmoOperation::Translate)
            transform.position = { translation[0], translation[1], translation[2] };
        else if (m_gizmoOp == GizmoOperation::Rotate)
            transform.rotation = { DegToRad(rotation[0]), DegToRad(rotation[1]), DegToRad(rotation[2]) };
        else if (m_gizmoOp == GizmoOperation::Scale)
            transform.scale = { scale[0], scale[1], scale[2] };
        m_dirty = true;
    }
    if (m_entityEditOpen && !ImGuizmo::IsUsing())
        CommitEntityEdit(scene, "Transform");
    m_gizmoUsing = ImGuizmo::IsUsing() || ImGuizmo::IsOver();
}

void Editor::HandleViewportInteraction(Scene& scene, ResourceManager& resources) {
    if (!m_viewportVisible || Playing()) return;

    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("MESH_ASSET")) {
            const char* id = (const char*)payload->Data;
            ImVec2 mouse = ImGui::GetIO().MousePos;
            float localX = mouse.x - m_viewportMin.x;
            float localY = mouse.y - m_viewportMin.y;
            XMFLOAT3 placed = PlacementForMesh(scene, resources, id, localX, localY);
            CreateAuthoredEntity(scene, resources, "Mesh", id, &placed);
        }
        ImGui::EndDragDropTarget();
    }

    DrawSelectionBounds(scene, resources);
    DrawGizmo(scene, resources);

    if (m_navigating || m_gizmoUsing || ImGuizmo::IsUsing())
        return;
    if (m_viewportHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemActive()) {
        ImVec2 mouse = ImGui::GetIO().MousePos;
        float localX = mouse.x - m_viewportMin.x;
        float localY = mouse.y - m_viewportMin.y;
        if (localX >= 0.f && localY >= 0.f && localX <= (float)m_viewportW && localY <= (float)m_viewportH)
            m_selected = PickEntity(scene, resources, localX, localY);
    }
}

bool Editor::AuthoringContextActive() const {
    return m_viewportFocused || m_viewportHovered || ImGui::IsWindowFocused(ImGuiFocusedFlags_AnyWindow);
}

void Editor::BeginEntityEdit(Scene& scene) {
    if (Playing() || m_selected == 0) return;
    m_entityEditBefore = CaptureEntity(scene, m_selected);
    m_entityEditOpen = m_entityEditBefore.id != 0;
}

void Editor::CommitEntityEdit(Scene& scene, const char* name) {
    if (!m_entityEditOpen) return;
    m_entityEditOpen = false;
    EntitySnapshot after = CaptureEntity(scene, m_entityEditBefore.id);
    if (after.id == 0 || EntitySnapshotsEqual(m_entityEditBefore, after))
        return;
    m_history.Push(std::make_unique<EntityEditCommand>(m_entityEditBefore, after, name));
    m_dirty = true;
}

void Editor::RecordEntityEdit(Scene& scene, const EntitySnapshot& before, const char* name) {
    EntitySnapshot after = CaptureEntity(scene, before.id);
    if (after.id == 0 || EntitySnapshotsEqual(before, after))
        return;
    m_history.Push(std::make_unique<EntityEditCommand>(before, after, name));
    m_dirty = true;
}

void Editor::BeginMaterialEdit(ResourceManager& resources, const std::string& materialId) {
    if (Playing()) return;
    if (auto* asset = resources.GetMaterialAsset(materialId)) {
        m_materialEditBefore = *asset;
        m_materialEditOpen = true;
    }
}

void Editor::CommitMaterialEdit(ResourceManager& resources) {
    if (!m_materialEditOpen) return;
    m_materialEditOpen = false;
    MaterialAsset* asset = resources.GetMaterialAsset(m_materialEditBefore.id);
    if (!asset || MaterialAssetsEqual(m_materialEditBefore, *asset))
        return;
    m_history.Push(std::make_unique<MaterialEditCommand>(m_materialEditBefore, *asset));
    m_materialDirty = true;
}

void Editor::BeginEnvironmentEdit(Scene& scene) {
    if (Playing()) return;
    m_environmentEditBefore = scene.Environment();
    m_environmentEditOpen = true;
}

void Editor::CommitEnvironmentEdit(Scene& scene) {
    if (!m_environmentEditOpen) return;
    m_environmentEditOpen = false;
    if (SceneEnvironmentsEqual(m_environmentEditBefore, scene.Environment()))
        return;
    m_history.Push(std::make_unique<EnvironmentEditCommand>(m_environmentEditBefore, scene.Environment()));
    m_dirty = true;
}

void Editor::Undo(Scene& scene, ResourceManager& resources) {
    if (Playing() || !m_history.CanUndo()) return;
    m_selected = m_history.Undo(scene, resources);
    if (m_selected != 0 && !scene.IsValid(scene.Find(m_selected)))
        m_selected = 0;
    m_dirty = true;
}

void Editor::Redo(Scene& scene, ResourceManager& resources) {
    if (Playing() || !m_history.CanRedo()) return;
    m_selected = m_history.Redo(scene, resources);
    if (m_selected != 0 && !scene.IsValid(scene.Find(m_selected)))
        m_selected = 0;
    m_dirty = true;
}

XMFLOAT3 Editor::PlacementForMesh(Scene& scene, ResourceManager& resources, const char* meshId,
    float localX, float localY) const
{
    XMFLOAT3 placed = SpawnPosition();
    EntityID hitId = 0;
    XMFLOAT3 hitPoint{};
    if (localX >= 0.f && localY >= 0.f && PickSceneHit(scene, resources, localX, localY, hitId, hitPoint))
        placed = hitPoint;

    const Mesh* cpu = resources.GetCpuMesh(meshId);
    XMFLOAT3 bmin, bmax;
    MeshLocalBounds(cpu, bmin, bmax);
    placed.y += -bmin.y;

    XMFLOAT3 cam;
    XMStoreFloat3(&cam, m_camera.GetPosition());
    float dx = placed.x - cam.x, dy = placed.y - cam.y, dz = placed.z - cam.z;
    float distSq = dx * dx + dy * dy + dz * dz;
    float radius = 0.5f * std::max(bmax.x - bmin.x, std::max(bmax.y - bmin.y, bmax.z - bmin.z));
    if (distSq < (radius + 1.5f) * (radius + 1.5f))
        placed = SpawnPosition();
    return placed;
}

void Editor::FocusSelected(Scene& scene, ResourceManager& resources) {
    if (Playing() || m_selected == 0) return;
    auto entity = scene.Find(m_selected);
    if (!scene.IsValid(entity)) return;

    XMFLOAT3 bmin, bmax;
    XMMATRIX world;
    if (auto* mesh = scene.Registry().try_get<MeshRendererComponent>(entity)) {
        MeshLocalBounds(resources.GetCpuMesh(mesh->meshId), bmin, bmax);
        world = mesh->WorldMatrix(scene.Registry().get<TransformComponent>(entity));
    }
    else {
        bmin = { -0.5f, -0.5f, -0.5f };
        bmax = { 0.5f, 0.5f, 0.5f };
        world = scene.Registry().get<TransformComponent>(entity).WorldMatrix();
    }

    XMFLOAT3 corners[8] = {
        { bmin.x, bmin.y, bmin.z }, { bmax.x, bmin.y, bmin.z },
        { bmax.x, bmax.y, bmin.z }, { bmin.x, bmax.y, bmin.z },
        { bmin.x, bmin.y, bmax.z }, { bmax.x, bmin.y, bmax.z },
        { bmax.x, bmax.y, bmax.z }, { bmin.x, bmax.y, bmax.z }
    };
    XMFLOAT3 wmin{ 1e9f, 1e9f, 1e9f }, wmax{ -1e9f, -1e9f, -1e9f };
    for (auto& corner : corners) {
        XMFLOAT3 p;
        XMStoreFloat3(&p, XMVector3TransformCoord(XMLoadFloat3(&corner), world));
        wmin.x = std::min(wmin.x, p.x); wmin.y = std::min(wmin.y, p.y); wmin.z = std::min(wmin.z, p.z);
        wmax.x = std::max(wmax.x, p.x); wmax.y = std::max(wmax.y, p.y); wmax.z = std::max(wmax.z, p.z);
    }
    XMFLOAT3 center = { (wmin.x + wmax.x) * 0.5f, (wmin.y + wmax.y) * 0.5f, (wmin.z + wmax.z) * 0.5f };
    float radius = 0.5f * sqrtf(
        (wmax.x - wmin.x) * (wmax.x - wmin.x) +
        (wmax.y - wmin.y) * (wmax.y - wmin.y) +
        (wmax.z - wmin.z) * (wmax.z - wmin.z));
    float distance = std::max(2.5f, radius * 2.4f);
    XMVECTOR forward = XMVector3TransformCoord(XMVectorSet(0, 0, 1, 0),
        XMMatrixRotationRollPitchYaw(m_camera.GetPitch(), m_camera.GetYaw(), 0.f));
    XMVECTOR eye = XMVectorSubtract(XMLoadFloat3(&center), XMVectorScale(forward, distance));
    m_camera.SetPosition(eye);
}

void Editor::HandleShortcuts(Scene& scene, ResourceManager& resources) {
    ImGuiIO& io = ImGui::GetIO();
    if (Playing()) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            m_gameplayCaptured = false;
            ReleaseMouseCapture(m_hwnd);
        }
        return;
    }

    if (io.WantTextInput)
        return;

    bool rmb = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
    if (!rmb && !m_navigating && AuthoringContextActive()) {
        if (ImGui::IsKeyPressed(ImGuiKey_Q, false)) m_gizmoOp = GizmoOperation::Select;
        if (ImGui::IsKeyPressed(ImGuiKey_W, false)) m_gizmoOp = GizmoOperation::Translate;
        if (ImGui::IsKeyPressed(ImGuiKey_E, false)) m_gizmoOp = GizmoOperation::Rotate;
        if (ImGui::IsKeyPressed(ImGuiKey_R, false)) m_gizmoOp = GizmoOperation::Scale;
        if (ImGui::IsKeyPressed(ImGuiKey_F, false)) FocusSelected(scene, resources);
        if (ImGui::IsKeyPressed(ImGuiKey_Delete, false) && m_selected != 0)
            DeleteSelected(scene);
    }

    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false))
        DuplicateSelected(scene);
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z, false) && !io.KeyShift)
        Undo(scene, resources);
    if ((io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Y, false)) ||
        (io.KeyCtrl && io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z, false)))
        Redo(scene, resources);

    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_N, false))
        NewScene(scene, resources);
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_O, false))
        OpenScene(scene, resources);
    if (io.KeyCtrl && io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_S, false))
        SaveSceneAs(scene, resources);
    else if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false))
        SaveScene(scene, resources);
}

void Editor::ResetSceneDependentState() {
    m_selected = 0;
    m_selectionBeforePlay = 0;
    m_dirty = false;
    m_status.clear();
    m_gizmoUsing = false;
    m_entityEditOpen = false;
    m_materialEditOpen = false;
    m_environmentEditOpen = false;
    m_history.Clear();
}

bool Editor::PromptSaveIfDirty(Scene& scene, ResourceManager& resources) {
    if (!m_dirty) return true;
    int result = MessageBoxA(m_hwnd, "Save changes to the current scene?", "Kraken Engine",
        MB_YESNOCANCEL | MB_ICONQUESTION);
    if (result == IDCANCEL) return false;
    if (result == IDYES) return SaveScene(scene, resources);
    return true;
}

bool Editor::LoadSceneFromPath(Scene& scene, ResourceManager& resources, const std::string& path) {
    SceneLoadResult loaded = SceneSerializer::LoadInto(scene, path, resources);
    if (!loaded.ok) {
        Log(EditorLogLevel::Error, loaded.error);
        m_status = "Load failed";
        return false;
    }
    std::string relative = MakeProjectRelative(path);
    SetSceneIdentity(relative, scene.Name());
    ResetSceneDependentState();
    Log(EditorLogLevel::Info, "Loaded scene " + path);
    return true;
}

bool Editor::NewScene(Scene& scene, ResourceManager& resources) {
    if (Playing()) return false;
    if (!PromptSaveIfDirty(scene, resources)) return false;
    scene.Clear();
    scene.SetName("Untitled");
    auto camera = scene.CreateEntity("MainCamera");
    scene.Registry().emplace<CameraComponent>(camera);
    auto& camTransform = scene.Registry().get<TransformComponent>(camera);
    camTransform.position = { 0.f, 2.f, -6.f };
    auto sun = scene.CreateEntity("Sun");
    scene.Registry().emplace<DirectionalLightComponent>(sun);
    SetSceneIdentity("", "Untitled");
    ResetSceneDependentState();
    m_dirty = true;
    Log(EditorLogLevel::Info, "Created a new scene");
    (void)resources;
    return true;
}

bool Editor::OpenScene(Scene& scene, ResourceManager& resources) {
    if (Playing()) return false;
    if (!PromptSaveIfDirty(scene, resources)) return false;
    std::wstring initial = std::wstring((fs::path(m_projectRoot) / "scenes").wstring());
    std::string path;
    if (!OpenNativeDialog(m_hwnd, false, L"Scene JSON\0*.json\0All Files\0*.*\0", L"json", initial, path))
        return false;
    return LoadSceneFromPath(scene, resources, path);
}

bool Editor::SaveSceneAs(Scene& scene, ResourceManager& resources) {
    std::wstring initial = std::wstring((fs::path(m_projectRoot) / "scenes").wstring());
    std::string path;
    if (!OpenNativeDialog(m_hwnd, true, L"Scene JSON\0*.json\0All Files\0*.*\0", L"json", initial, path))
        return false;
    std::string previousName = scene.Name();
    scene.SetName(fs::path(path).stem().string());
    std::string error;
    if (!SceneSerializer::Save(scene, path, error)) {
        scene.SetName(previousName);
        Log(EditorLogLevel::Error, error);
        m_status = "Save failed";
        return false;
    }
    SetSceneIdentity(MakeProjectRelative(path), scene.Name());
    m_dirty = false;
    m_status = "Scene saved";
    Log(EditorLogLevel::Info, "Saved scene to " + path);
    (void)resources;
    return true;
}

std::string Editor::MakeProjectRelative(const std::string& absolute) const {
    fs::path root = fs::weakly_canonical(fs::path(m_projectRoot));
    fs::path path = fs::weakly_canonical(fs::path(absolute));
    std::error_code ec;
    fs::path rel = fs::relative(path, root, ec);
    if (ec) return absolute;
    return rel.generic_string();
}

std::string Editor::UniqueAssetPath(const std::string& directory, const std::string& filename) const {
    fs::path dir = fs::path(m_projectRoot) / directory;
    fs::create_directories(dir);
    fs::path candidate = dir / filename;
    if (!fs::exists(candidate))
        return (fs::path(directory) / filename).generic_string();
    fs::path stem = fs::path(filename).stem();
    fs::path ext = fs::path(filename).extension();
    for (int i = 1; i < 1000; i++) {
        fs::path next = dir / (stem.string() + "_" + std::to_string(i) + ext.string());
        if (!fs::exists(next))
            return (fs::path(directory) / next.filename()).generic_string();
    }
    return (fs::path(directory) / filename).generic_string();
}

void Editor::RefreshContent() {
    m_contentEntries.clear();
    fs::path folder = fs::path(m_projectRoot) / m_contentFolder;
    if (!fs::exists(folder)) return;
    std::vector<std::string> folders, files;
    for (const auto& entry : fs::directory_iterator(folder)) {
        std::string name = entry.path().filename().generic_string();
        if (entry.is_directory()) {
            if (m_contentFolder == "assets" && name == "editor")
                continue;
            folders.push_back(name + "/");
        }
        else files.push_back(name);
    }
    std::sort(folders.begin(), folders.end());
    std::sort(files.begin(), files.end());
    m_contentEntries.insert(m_contentEntries.end(), folders.begin(), folders.end());
    m_contentEntries.insert(m_contentEntries.end(), files.begin(), files.end());
}

bool Editor::ImportAssetDialog(ResourceManager& resources) {
    std::string path;
    if (!OpenNativeDialog(m_hwnd, false,
        L"Supported Assets\0*.obj;*.json;*.png;*.jpg;*.jpeg;*.tga;*.bmp\0All Files\0*.*\0",
        nullptr, L"", path))
        return false;

    std::string ext = ExtensionOf(path);
    std::string directory = "assets/textures";
    if (ext == ".obj") directory = "assets/models";
    else if (ext == ".json") directory = "assets/materials";
    else if (ext != ".png" && ext != ".jpg" && ext != ".jpeg" && ext != ".tga" && ext != ".bmp") {
        Log(EditorLogLevel::Error, "Unsupported import type: " + ext);
        return false;
    }

    std::string relative = UniqueAssetPath(directory, FileNameOf(path));
    fs::path dest = fs::path(m_projectRoot) / relative;
    std::error_code ec;
    fs::copy_file(path, dest, fs::copy_options::none, ec);
    if (ec) {
        Log(EditorLogLevel::Error, "Import failed: " + ec.message());
        return false;
    }
    if (!resources.ImportAsset(relative)) {
        Log(EditorLogLevel::Warning, resources.LastError());
    }
    RefreshContent();
    Log(EditorLogLevel::Info, "Imported " + relative);
    return true;
}

void Editor::DrawContentBrowser(Scene& scene, ResourceManager& resources) {
    if (!ShowContentBrowser) return;
    ImGui::Begin("Content Browser", &ShowContentBrowser);
    if (m_contentFolder.empty() && m_contentEntries.empty()) {
        m_contentFolder = "assets";
        RefreshContent();
    }

    if (ImGui::Button("Refresh")) RefreshContent();
    ImGui::SameLine();
    if (ImGui::Button("Import Asset") && !Playing())
        ImportAssetDialog(resources);
    ImGui::SameLine();
    ImGui::Checkbox("Grid", &m_contentGrid);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(180.0f * m_dpiScale);
    ImGui::InputTextWithHint("##assetsearch", "Search assets", m_contentSearch, sizeof(m_contentSearch));

    ImGui::TextUnformatted("Project");
    ImGui::SameLine();
    if (ImGui::SmallButton("assets")) { m_contentFolder = "assets"; RefreshContent(); }
    ImGui::SameLine();
    if (ImGui::SmallButton("models")) { m_contentFolder = "assets/models"; RefreshContent(); }
    ImGui::SameLine();
    if (ImGui::SmallButton("materials")) { m_contentFolder = "assets/materials"; RefreshContent(); }
    ImGui::SameLine();
    if (ImGui::SmallButton("textures")) { m_contentFolder = "assets/textures"; RefreshContent(); }
    ImGui::SameLine();
    if (ImGui::SmallButton("scenes")) { m_contentFolder = "scenes"; RefreshContent(); }

    ImGui::TextDisabled("%s", m_contentFolder.c_str());
    if (m_contentFolder != "assets" && m_contentFolder != "scenes") {
        ImGui::SameLine();
        if (ImGui::SmallButton("Up")) {
            m_contentFolder = fs::path(m_contentFolder).parent_path().generic_string();
            if (m_contentFolder.empty()) m_contentFolder = "assets";
            RefreshContent();
        }
    }
    ImGui::Separator();

    std::string search = ToLower(m_contentSearch);
    float tile = 92.0f * m_dpiScale;
    float panel = ImGui::GetContentRegionAvail().x;
    int columns = m_contentGrid ? std::max(1, (int)(panel / tile)) : 1;
    if (m_contentGrid) ImGui::Columns(columns, nullptr, false);

    for (const auto& name : m_contentEntries) {
        if (!search.empty() && ToLower(name).find(search) == std::string::npos)
            continue;
        bool isFolder = !name.empty() && name.back() == '/';
        std::string display = isFolder ? name.substr(0, name.size() - 1) : name;
        std::string relative = (fs::path(m_contentFolder) / display).generic_string();
        std::string ext = ExtensionOf(display);
        bool isMesh = ext == ".obj";
        bool isMaterial = ext == ".json" && relative.find("materials") != std::string::npos;
        bool isScene = ext == ".json" && relative.find("scenes") != std::string::npos;
        bool isTexture = ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".bmp";

        ImGui::PushID(name.c_str());
        bool hovered = false;
        auto beginAssetDrag = [&]() {
            if (isFolder || !ImGui::BeginDragDropSource())
                return;
            const char* payloadType = "FILE_ASSET";
            if (isMesh) payloadType = "MESH_ASSET";
            else if (isMaterial) payloadType = "MATERIAL_ASSET";
            else if (isTexture) payloadType = "TEXTURE_ASSET";
            ImGui::SetDragDropPayload(payloadType, relative.c_str(), relative.size() + 1);
            ImGui::TextUnformatted(display.c_str());
            ImGui::EndDragDropSource();
        };
        auto drawIcon = [&](ImVec2 size) {
            ImGui::InvisibleButton("##icon", size);
            ImVec2 min = ImGui::GetItemRectMin();
            ImVec2 max = ImGui::GetItemRectMax();
            ImDrawList* draw = ImGui::GetWindowDrawList();
            ImU32 accent = IM_COL32(130, 170, 255, 255);
            ImU32 fill = IM_COL32(41, 45, 53, 255);
            draw->AddRectFilled(min, max, fill, 4.0f);
            ImVec2 c((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
            float s = size.x * 0.28f;
            if (isFolder) {
                draw->AddRectFilled(ImVec2(c.x - s, c.y - s * 0.35f), ImVec2(c.x + s, c.y + s * 0.75f), accent, 2.0f);
                draw->AddRectFilled(ImVec2(c.x - s, c.y - s * 0.75f), ImVec2(c.x - s * 0.1f, c.y - s * 0.25f), accent, 2.0f);
            }
            else if (isMesh) {
                draw->AddRect(ImVec2(c.x - s, c.y - s), ImVec2(c.x + s, c.y + s), accent, 0.0f, 0, 2.0f);
                draw->AddLine(ImVec2(c.x - s, c.y - s), ImVec2(c.x, c.y - s * 1.35f), accent, 2.0f);
                draw->AddLine(ImVec2(c.x + s, c.y - s), ImVec2(c.x, c.y - s * 1.35f), accent, 2.0f);
            }
            else if (isMaterial) {
                draw->AddCircleFilled(c, s, accent, 16);
            }
            else if (isTexture) {
                draw->AddRect(ImVec2(c.x - s, c.y - s), ImVec2(c.x + s, c.y + s), accent, 2.0f, 0, 2.0f);
                draw->AddTriangleFilled(ImVec2(c.x - s * 0.6f, c.y + s * 0.45f), ImVec2(c.x, c.y - s * 0.2f),
                    ImVec2(c.x + s * 0.7f, c.y + s * 0.45f), accent);
            }
            else if (isScene) {
                draw->AddRect(ImVec2(c.x - s * 0.7f, c.y - s), ImVec2(c.x + s * 0.7f, c.y + s), accent, 2.0f, 0, 2.0f);
                draw->AddLine(ImVec2(c.x - s * 0.4f, c.y - s * 0.3f), ImVec2(c.x + s * 0.4f, c.y - s * 0.3f), accent, 2.0f);
                draw->AddLine(ImVec2(c.x - s * 0.4f, c.y + s * 0.15f), ImVec2(c.x + s * 0.4f, c.y + s * 0.15f), accent, 2.0f);
            }
            else {
                draw->AddText(ImVec2(c.x - 4.0f, c.y - 8.0f), accent, "?");
            }
        };
        if (m_contentGrid) {
            ImVec2 tile(56.0f * m_dpiScale, 56.0f * m_dpiScale);
            ImGui::BeginGroup();
            if (isTexture) {
                if (Texture* tex = resources.GetTexture(relative))
                    ImGui::ImageButton("##thumb", (ImTextureID)tex->SRV(), tile);
                else
                    drawIcon(tile);
            }
            else {
                drawIcon(tile);
            }
            hovered = ImGui::IsItemHovered();
            beginAssetDrag();
            ImGui::TextWrapped("%s", display.c_str());
            hovered = hovered || ImGui::IsItemHovered();
            ImGui::EndGroup();
            hovered = hovered || ImGui::IsItemHovered();
        }
        else {
            ImVec2 tile(22.0f * m_dpiScale, 22.0f * m_dpiScale);
            drawIcon(tile);
            hovered = ImGui::IsItemHovered();
            beginAssetDrag();
            ImGui::SameLine();
            ImGui::Selectable(display.c_str());
            hovered = hovered || ImGui::IsItemHovered();
        }

        if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            if (isFolder) {
                m_contentFolder = relative;
                RefreshContent();
            }
            else if (ext == ".json" && m_contentFolder.find("scenes") != std::string::npos && !Playing()) {
                if (PromptSaveIfDirty(scene, resources))
                    LoadSceneFromPath(scene, resources, resources.ResolvePath(relative));
            }
        }
        if (hovered)
            ImGui::SetTooltip("%s", relative.c_str());
        ImGui::PopID();
        if (m_contentGrid) ImGui::NextColumn();
    }
    if (m_contentGrid) ImGui::Columns(1);
    ImGui::End();
}

void Editor::DrawUnsavedPrompt(Scene& scene, ResourceManager& resources) {
    (void)scene;
    (void)resources;
}
