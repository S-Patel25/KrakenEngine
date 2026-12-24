#include "../include/TempleScene.h"
#include "../include/AssetIds.h"
#include "../include/SceneSerializer.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

Mesh MakeBoxMesh() {
    Mesh m;
    const XMFLOAT3 p[8] = {
        {-1,-1,-1},{ 1,-1,-1},{ 1, 1,-1},{-1, 1,-1},
        {-1,-1, 1},{ 1,-1, 1},{ 1, 1, 1},{-1, 1, 1}
    };
    struct Face { int i[4]; XMFLOAT3 n; };
    Face faces[6] = {
        {{0,1,2,3},{ 0, 0,-1}}, {{5,4,7,6},{ 0, 0, 1}},
        {{4,0,3,7},{-1, 0, 0}}, {{1,5,6,2},{ 1, 0, 0}},
        {{3,2,6,7},{ 0, 1, 0}}, {{4,5,1,0},{ 0,-1, 0}},
    };
    const XMFLOAT2 uv[4] = { {0,1},{1,1},{1,0},{0,0} };
    for (auto& f : faces) {
        UINT base = (UINT)m.vertices.size();
        for (int k = 0; k < 4; k++)
            m.vertices.push_back({ p[f.i[k]], f.n, uv[k], {1,1,1,1} });
        // DirectX 11 default: clockwise triangles are front faces.
        m.indices.insert(m.indices.end(), { base, base + 2, base + 1, base, base + 3, base + 2 });
    }
    m.ComputeTangents();
    return m;
}

Mesh MakePlaneMesh(float half) {
    Mesh m;
    XMFLOAT4 color = { 1, 1, 1, 1 };
    m.vertices = {
        { {-half, 0, -half}, {0,1,0}, {0, 1}, color },
        { { half, 0, -half}, {0,1,0}, {1, 1}, color },
        { { half, 0,  half}, {0,1,0}, {1, 0}, color },
        { {-half, 0,  half}, {0,1,0}, {0, 0}, color },
    };
    // Front face is +Y. Clockwise when viewed from above.
    m.indices = { 0, 2, 1, 0, 3, 2 };
    m.ComputeTangents();
    return m;
}

Mesh MakeCylinderMesh(int segments) {
    Mesh m;
    XMFLOAT4 color = { 1, 1, 1, 1 };
    for (int i = 0; i <= segments; i++) {
        float a = (float)i / segments * XM_2PI;
        float x = std::cos(a), z = std::sin(a);
        float u = (float)i / segments;
        m.vertices.push_back({ {x, -1, z}, {x, 0, z}, {u, 1}, color });
        m.vertices.push_back({ {x,  1, z}, {x, 0, z}, {u, 0}, color });
    }
    for (int i = 0; i < segments; i++) {
        UINT b = i * 2;
        m.indices.insert(m.indices.end(), { b, b + 1, b + 3, b, b + 3, b + 2 });
    }
    UINT top = (UINT)m.vertices.size();
    m.vertices.push_back({ {0, 1, 0}, {0, 1, 0}, {0.5f, 0.5f}, color });
    UINT bot = (UINT)m.vertices.size();
    m.vertices.push_back({ {0,-1, 0}, {0,-1, 0}, {0.5f, 0.5f}, color });
    for (int i = 0; i < segments; i++) {
        float a0 = (float)i / segments * XM_2PI;
        float a1 = (float)(i + 1) / segments * XM_2PI;
        UINT i0 = (UINT)m.vertices.size();
        m.vertices.push_back({ {std::cos(a0), 1, std::sin(a0)}, {0, 1, 0}, {0, 0}, color });
        m.vertices.push_back({ {std::cos(a1), 1, std::sin(a1)}, {0, 1, 0}, {1, 0}, color });
        m.indices.insert(m.indices.end(), { top, i0 + 1, i0 });
        UINT j0 = (UINT)m.vertices.size();
        m.vertices.push_back({ {std::cos(a0), -1, std::sin(a0)}, {0,-1, 0}, {0, 0}, color });
        m.vertices.push_back({ {std::cos(a1), -1, std::sin(a1)}, {0,-1, 0}, {1, 0}, color });
        m.indices.insert(m.indices.end(), { bot, j0, j0 + 1 });
    }
    m.ComputeTangents();
    return m;
}

Mesh MakeSphereMesh(int slices, int stacks) {
    Mesh m;
    XMFLOAT4 color = { 1, 1, 1, 1 };
    slices = std::max(3, slices);
    stacks = std::max(2, stacks);
    for (int y = 0; y <= stacks; y++) {
        float v = (float)y / (float)stacks;
        float pitch = v * XM_PI;
        float py = std::cos(pitch);
        float pr = std::sin(pitch);
        for (int x = 0; x <= slices; x++) {
            float u = (float)x / (float)slices;
            float yaw = u * XM_2PI;
            XMFLOAT3 n = { pr * std::cos(yaw), py, pr * std::sin(yaw) };
            m.vertices.push_back({ n, n, { u, v }, color });
        }
    }
    for (int y = 0; y < stacks; y++) {
        for (int x = 0; x < slices; x++) {
            UINT i0 = (UINT)(y * (slices + 1) + x);
            UINT i1 = i0 + 1;
            UINT i2 = i0 + (UINT)(slices + 1);
            UINT i3 = i2 + 1;
            m.indices.insert(m.indices.end(), { i0, i1, i2, i1, i3, i2 });
        }
    }
    m.ComputeTangents();
    return m;
}

static entt::entity AddMeshEntity(Scene& scene, const std::string& name, const char* meshId, const char* materialId,
    XMFLOAT3 position, XMFLOAT3 scale, XMFLOAT3 rotation = { 0, 0, 0 },
    bool castShadow = true, XMFLOAT3 pivot = { 0, 0, 0 })
{
    auto entity = scene.CreateEntity(name);
    auto& transform = scene.Registry().get<TransformComponent>(entity);
    transform.position = position;
    transform.scale = scale;
    transform.rotation = rotation;
    auto& renderer = scene.Registry().emplace<MeshRendererComponent>(entity);
    renderer.meshId = meshId;
    renderer.materialId = materialId;
    renderer.castShadow = castShadow;
    renderer.localPivot = pivot;
    return entity;
}

static void AddBoxCollider(Scene& scene, entt::entity entity, XMFLOAT3 halfExtent, bool isStatic) {
    auto& collider = scene.Registry().emplace<ColliderComponent>(entity);
    collider.halfExtent = halfExtent;
    collider.isStatic = isStatic;
}

TempleBuildResult BuildTempleScene(Scene& scene, ResourceManager& resources) {
    TempleBuildResult result;
    scene.Clear();
    scene.SetName("Temple of the Blade");

    AddMeshEntity(scene, "Grass", AssetIds::PlaneGrass, AssetIds::MatGrass, { 0, 0, 0 }, { 1, 1, 1 });
    AddMeshEntity(scene, "Courtyard", AssetIds::PlaneCourtyard, AssetIds::MatCourtyard, { 0, 0.02f, 6.f }, { 1, 1, 1 });

    auto addBox = [&](const std::string& name, XMFLOAT3 pos, XMFLOAT3 half, const char* mat, bool collide) {
        auto e = AddMeshEntity(scene, name, AssetIds::Cube, mat, pos, half);
        if (collide) AddBoxCollider(scene, e, half, true);
        return e;
    };
    auto addCyl = [&](const std::string& name, XMFLOAT3 pos, float radius, float halfH, const char* mat) {
        auto e = AddMeshEntity(scene, name, AssetIds::Cylinder, mat, pos, { radius, halfH, radius });
        AddBoxCollider(scene, e, { radius, halfH, radius }, true);
        return e;
    };

    addBox("AltarBase", { 0.f, 0.18f, 6.f }, { 3.4f, 0.18f, 3.4f }, AssetIds::MatStone, true);
    addBox("AltarMid", { 0.f, 0.48f, 6.f }, { 2.3f, 0.12f, 2.3f }, AssetIds::MatStone, true);
    addBox("AltarTop", { 0.f, 0.72f, 6.f }, { 1.35f, 0.12f, 1.35f }, AssetIds::MatGold, true);

    const float colR = 0.42f, colH = 2.6f;
    float cols[][2] = {
        {-6.2f, 0.4f}, {6.2f, 0.4f}, {-6.2f, 6.f}, {6.2f, 6.f},
        {-6.2f, 11.6f}, {6.2f, 11.6f}, {-2.4f, 13.4f}, {2.4f, 13.4f}
    };
    int colIndex = 1;
    for (auto& c : cols) {
        addCyl("Column" + std::to_string(colIndex), { c[0], colH, c[1] }, colR, colH, AssetIds::MatStone);
        addBox("ColumnCap" + std::to_string(colIndex), { c[0], colH * 2.f + 0.12f, c[1] }, { 0.62f, 0.12f, 0.62f }, AssetIds::MatStone, false);
        addBox("ColumnBase" + std::to_string(colIndex), { c[0], 0.16f, c[1] }, { 0.62f, 0.16f, 0.62f }, AssetIds::MatStone, false);
        colIndex++;
    }

    addBox("WallBack", { 0.f, 1.35f, 15.4f }, { 8.0f, 1.35f, 0.38f }, AssetIds::MatBrick, true);
    addBox("WallLeft", { -8.2f, 1.35f, 7.2f }, { 0.38f, 1.35f, 8.4f }, AssetIds::MatBrick, true);
    addBox("WallRight", { 8.2f, 1.35f, 7.2f }, { 0.38f, 1.35f, 8.4f }, AssetIds::MatBrick, true);
    addBox("WallCap", { 0.f, 2.85f, 15.4f }, { 8.2f, 0.16f, 0.55f }, AssetIds::MatStone, false);

    addBox("CrateA", { -3.6f, 0.50f, 1.4f }, { 0.55f, 0.50f, 0.55f }, AssetIds::MatWood, true);
    addBox("CrateB", { -3.6f, 1.28f, 1.4f }, { 0.40f, 0.28f, 0.40f }, AssetIds::MatWood, true);
    addBox("CrateC", { 3.8f, 0.46f, 1.8f }, { 0.58f, 0.46f, 0.58f }, AssetIds::MatWood, true);

    addBox("PlatformA", { -2.4f, 0.28f, -2.2f }, { 1.3f, 0.28f, 0.85f }, AssetIds::MatStone, true);
    addBox("PlatformB", { 2.6f, 0.56f, -1.2f }, { 1.1f, 0.56f, 0.80f }, AssetIds::MatStone, true);
    addBox("PlatformC", { 0.1f, 0.95f, 0.2f }, { 1.0f, 0.22f, 0.75f }, AssetIds::MatStone, true);

    XMFLOAT3 torches[] = { {-4.6f, 0, 3.2f}, {4.6f, 0, 3.2f}, {-4.6f, 0, 9.4f}, {4.6f, 0, 9.4f} };
    for (int i = 0; i < 4; i++) {
        addCyl("TorchPole" + std::to_string(i + 1), { torches[i].x, 1.15f, torches[i].z }, 0.08f, 1.15f, AssetIds::MatWood);
        addBox("TorchFlame" + std::to_string(i + 1), { torches[i].x, 2.42f, torches[i].z }, { 0.16f, 0.22f, 0.16f }, AssetIds::MatFlame, false);

        auto light = scene.CreateEntity("TorchLight" + std::to_string(i + 1));
        scene.Registry().get<TransformComponent>(light).position = { torches[i].x, 2.45f, torches[i].z };
        auto& point = scene.Registry().emplace<PointLightComponent>(light);
        point.flicker = true;
    }

    const Mesh* swordCpu = resources.GetCpuMesh(AssetIds::Sword);
    if (swordCpu && !swordCpu->vertices.empty()) {
        float minY = swordCpu->vertices[0].position.y, maxY = minY;
        float minX = swordCpu->vertices[0].position.x, maxX = minX;
        float minZ = swordCpu->vertices[0].position.z, maxZ = minZ;
        for (const auto& v : swordCpu->vertices) {
            minY = std::min(minY, v.position.y); maxY = std::max(maxY, v.position.y);
            minX = std::min(minX, v.position.x); maxX = std::max(maxX, v.position.x);
            minZ = std::min(minZ, v.position.z); maxZ = std::max(maxZ, v.position.z);
        }
        const float scale = 0.23f;
        const float pedestalTop = 0.84f;
        XMFLOAT3 pivot = { -0.5f * (minX + maxX), -minY, -0.5f * (minZ + maxZ) };
        auto sword = AddMeshEntity(scene, "Sword", AssetIds::Sword, AssetIds::MatMetal,
            { 0.f, pedestalTop, 6.f }, { scale, scale, scale },
            { 0.f, XMConvertToRadians(22.f), 0.f }, true, pivot);
        float height = (maxY - minY) * scale;
        AddBoxCollider(scene, sword, { 0.48f, height * 0.5f, 0.38f }, true);
        scene.Registry().get<ColliderComponent>(sword).offset = { 0.f, height * 0.5f, 0.f };
        result.hasSword = true;
    }

    auto sun = scene.CreateEntity("Sun");
    scene.Registry().emplace<DirectionalLightComponent>(sun);

    auto player = scene.CreateEntity("Player");
    scene.Registry().get<TransformComponent>(player).position = { 0.f, 2.2f, -10.f };
    AddBoxCollider(scene, player, { 0.4f, 0.9f, 0.4f }, false);
    result.playerID = scene.Registry().get<IDComponent>(player).id;

    auto camera = scene.CreateEntity("MainCamera");
    auto& camTransform = scene.Registry().get<TransformComponent>(camera);
    camTransform.position = { -6.2f, 3.4f, -4.8f };
    camTransform.rotation = { -0.10f, 0.42f, 0.f };
    auto& cam = scene.Registry().emplace<CameraComponent>(camera);
    cam.primary = true;
    cam.flyMode = true;
    cam.yaw = 0.42f;
    cam.pitch = -0.10f;
    result.cameraID = scene.Registry().get<IDComponent>(camera).id;
    return result;
}

bool RunSceneSelfTest() {
    Scene scene;
    auto a = scene.CreateEntity("Alpha");
    auto b = scene.CreateEntity("Beta");
    EntityID idA = scene.Registry().get<IDComponent>(a).id;
    EntityID idB = scene.Registry().get<IDComponent>(b).id;
    if (idA == 0 || idB == 0 || idA == idB) return false;
    if (scene.Find(idA) != a || scene.Find(idB) != b) return false;

    scene.Registry().emplace<ColliderComponent>(a);
    if (!scene.Registry().all_of<ColliderComponent>(a)) return false;
    scene.Registry().remove<ColliderComponent>(a);
    if (scene.Registry().all_of<ColliderComponent>(a)) return false;

    scene.Registry().get<TransformComponent>(b).position = { 3, 4, 5 };
    scene.DestroyEntity(idA);
    if (scene.Find(idA) != entt::null) return false;
    if (!scene.IsValid(b)) return false;

    scene.Clear();
    return scene.BuildInventory().entityCount == 0;
}

bool RunColliderDestroyTest() {
    Scene scene;
    auto entity = scene.CreateEntity("TempCollider");
    auto& collider = scene.Registry().emplace<ColliderComponent>(entity);
    collider.halfExtent = { 0.5f, 0.5f, 0.5f };
    collider.isStatic = true;

    Physics physics;
    BuildPhysicsFromScene(scene, physics);
    if (physics.BodyCount() != 1) return false;

    scene.DestroyEntity(entity);
    BuildPhysicsFromScene(scene, physics);
    return physics.BodyCount() == 0 && scene.BuildInventory().entityCount == 0;
}

static bool NearlyEqual(float a, float b) {
    return std::fabs(a - b) <= 0.0001f;
}

static bool SameVec3(const XMFLOAT3& a, const XMFLOAT3& b) {
    return NearlyEqual(a.x, b.x) && NearlyEqual(a.y, b.y) && NearlyEqual(a.z, b.z);
}

static bool CompareScenes(const Scene& a, const Scene& b, std::string& error) {
    SceneInventory ia = a.BuildInventory();
    SceneInventory ib = b.BuildInventory();
    if (ia.entityCount != ib.entityCount || ia.renderableCount != ib.renderableCount
        || ia.cameraCount != ib.cameraCount || ia.directionalLightCount != ib.directionalLightCount
        || ia.pointLightCount != ib.pointLightCount || ia.colliderCount != ib.colliderCount) {
        error = "Scene inventory counts differ after round-trip";
        return false;
    }
    if (a.Name() != b.Name()) {
        error = "Scene name did not round-trip";
        return false;
    }

    auto view = a.Registry().view<IDComponent, TagComponent, TransformComponent>();
    for (auto entity : view) {
        EntityID id = view.get<IDComponent>(entity).id;
        auto other = b.Find(id);
        if (!b.IsValid(other)) {
            error = "Missing entity ID " + std::to_string(id);
            return false;
        }
        if (view.get<TagComponent>(entity).name != b.Registry().get<TagComponent>(other).name) {
            error = "Entity name mismatch for ID " + std::to_string(id);
            return false;
        }
        const auto& ta = view.get<TransformComponent>(entity);
        const auto& tb = b.Registry().get<TransformComponent>(other);
        if (!SameVec3(ta.position, tb.position) || !SameVec3(ta.rotation, tb.rotation) || !SameVec3(ta.scale, tb.scale)) {
            error = "Transform mismatch for ID " + std::to_string(id);
            return false;
        }
        const bool hasMeshA = a.Registry().all_of<MeshRendererComponent>(entity);
        const bool hasMeshB = b.Registry().all_of<MeshRendererComponent>(other);
        if (hasMeshA != hasMeshB) {
            error = "MeshRenderer presence mismatch";
            return false;
        }
        if (hasMeshA) {
            const auto& ma = a.Registry().get<MeshRendererComponent>(entity);
            const auto& mb = b.Registry().get<MeshRendererComponent>(other);
            if (ma.meshId != mb.meshId || ma.materialId != mb.materialId
                || ma.visible != mb.visible || ma.castShadow != mb.castShadow
                || !SameVec3(ma.localPivot, mb.localPivot)) {
                error = "MeshRenderer mismatch for ID " + std::to_string(id);
                return false;
            }
        }
        if (a.Registry().all_of<ColliderComponent>(entity) != b.Registry().all_of<ColliderComponent>(other)) {
            error = "Collider presence mismatch";
            return false;
        }
        if (a.Registry().all_of<ColliderComponent>(entity)) {
            const auto& ca = a.Registry().get<ColliderComponent>(entity);
            const auto& cb = b.Registry().get<ColliderComponent>(other);
            if (!SameVec3(ca.halfExtent, cb.halfExtent) || !SameVec3(ca.offset, cb.offset)
                || ca.isStatic != cb.isStatic || ca.enabled != cb.enabled) {
                error = "Collider mismatch for ID " + std::to_string(id);
                return false;
            }
        }
        if (a.Registry().all_of<CameraComponent>(entity)) {
            const auto& ca = a.Registry().get<CameraComponent>(entity);
            const auto& cb = b.Registry().get<CameraComponent>(other);
            if (!NearlyEqual(ca.fovY, cb.fovY) || !NearlyEqual(ca.yaw, cb.yaw) || !NearlyEqual(ca.pitch, cb.pitch)
                || ca.primary != cb.primary || ca.flyMode != cb.flyMode) {
                error = "Camera mismatch";
                return false;
            }
        }
        if (a.Registry().all_of<PointLightComponent>(entity)) {
            const auto& la = a.Registry().get<PointLightComponent>(entity);
            const auto& lb = b.Registry().get<PointLightComponent>(other);
            if (!SameVec3(la.color, lb.color) || !NearlyEqual(la.intensity, lb.intensity)
                || !NearlyEqual(la.range, lb.range) || la.flicker != lb.flicker) {
                error = "Point light mismatch";
                return false;
            }
        }
        if (a.Registry().all_of<DirectionalLightComponent>(entity)) {
            const auto& la = a.Registry().get<DirectionalLightComponent>(entity);
            const auto& lb = b.Registry().get<DirectionalLightComponent>(other);
            if (!SameVec3(la.direction, lb.direction) || !SameVec3(la.color, lb.color)
                || !NearlyEqual(la.intensity, lb.intensity) || la.castShadows != lb.castShadows) {
                error = "Directional light mismatch";
                return false;
            }
        }
    }
    return true;
}

bool RunP1CValidation(Renderer& renderer, ResourceManager& resources, std::string& report) {
    std::ostringstream ss;
    auto fail = [&](const std::string& msg) {
        report = ss.str() + "FAIL: " + msg + "\n";
        return false;
    };

    GpuMesh* meshA = resources.GetMesh(AssetIds::Cube);
    int meshLoads = resources.MeshLoadCount(AssetIds::Cube);
    GpuMesh* meshB = resources.GetMesh(AssetIds::Cube);
    resources.LoadMesh(AssetIds::Cube);
    if (!meshA || meshA != meshB || resources.MeshLoadCount(AssetIds::Cube) < meshLoads)
        return fail("Mesh cache reuse failed");
    if (resources.GetMesh(AssetIds::Cube) != meshA)
        return fail("Cached mesh pointer changed after reload request");
    ss << "PASS: mesh cache reuse\n";

    Texture* texA = resources.GetTexture(AssetIds::TexStone);
    resources.LoadTexture(AssetIds::TexStone);
    Texture* texB = resources.GetTexture(AssetIds::TexStone);
    if (!texA || texA != texB)
        return fail("Texture cache reuse failed");
    ss << "PASS: texture cache reuse\n";

    GpuMesh* missing = resources.GetMesh("assets/models/does_not_exist.obj");
    Material fallback = resources.ResolveMaterial("assets/materials/missing.json");
    if (!missing || fallback.albedo == nullptr)
        return fail("Missing asset fallback failed");
    ss << "PASS: missing asset fallbacks\n";

    Scene original;
    BuildTempleScene(original, resources);
    SceneInventory inv = original.BuildInventory();
    if (inv.entityCount != 55 || inv.renderableCount != 48 || inv.colliderCount != 26
        || inv.cameraCount != 1 || inv.pointLightCount != 4 || inv.directionalLightCount != 1)
        return fail("Temple builder inventory mismatch");

    std::string tempPath = resources.ResolvePath("scenes") + "/p1c_roundtrip.json";
    // ResolvePath may return project scenes dir or a file path; write beside project scenes.
    tempPath = resources.ProjectRoot() + "/scenes/p1c_roundtrip.json";
    std::string error;
    if (!SceneSerializer::Save(original, tempPath, error))
        return fail("Save failed: " + error);

    Scene loaded;
    SceneLoadResult load = SceneSerializer::LoadInto(loaded, tempPath, resources);
    if (!load.ok)
        return fail("Load failed: " + load.error);
    if (!CompareScenes(original, loaded, error))
        return fail(error);
    ss << "PASS: temple save/load round-trip\n";

    std::string secondPath = resources.ProjectRoot() + "/scenes/p1c_roundtrip_b.json";
    if (!SceneSerializer::Save(loaded, secondPath, error))
        return fail("Second save failed: " + error);
    Scene loadedAgain;
    load = SceneSerializer::LoadInto(loadedAgain, secondPath, resources);
    if (!load.ok || !CompareScenes(loaded, loadedAgain, error))
        return fail(load.ok ? error : load.error);
    ss << "PASS: second save/load semantic equivalence\n";

    auto created = loaded.CreateEntity("PostLoad");
    EntityID newID = loaded.Registry().get<IDComponent>(created).id;
    if (loaded.Find(55) == entt::null || newID <= 55)
        return fail("New entity ID collided with loaded IDs");
    ss << "PASS: unique ID after load (" << newID << ")\n";

    auto crate = loaded.Find(34);
    loaded.Registry().get<TransformComponent>(crate).position.x = -2.5f;
    loaded.Registry().get<MeshRendererComponent>(crate).materialId = AssetIds::MatGold;
    std::string persistPath = resources.ProjectRoot() + "/scenes/p1c_persist.json";
    if (!SceneSerializer::Save(loaded, persistPath, error))
        return fail("Persist save failed");
    Scene persisted;
    load = SceneSerializer::LoadInto(persisted, persistPath, resources);
    if (!load.ok)
        return fail(load.error);
    auto persistedCrate = persisted.Find(34);
    if (!persisted.IsValid(persistedCrate)
        || !NearlyEqual(persisted.Registry().get<TransformComponent>(persistedCrate).position.x, -2.5f)
        || persisted.Registry().get<MeshRendererComponent>(persistedCrate).materialId != AssetIds::MatGold)
        return fail("Transform/material persistence failed");
    ss << "PASS: transform and material persistence\n";

    persisted.DestroyEntity((EntityID)36);
    if (!SceneSerializer::Save(persisted, persistPath, error))
        return fail("Delete save failed");
    Scene afterDelete;
    load = SceneSerializer::LoadInto(afterDelete, persistPath, resources);
    if (!load.ok || afterDelete.Find(36) != entt::null)
        return fail("Deleted entity reappeared after reload");
    ss << "PASS: deleted entity stays deleted\n";

    Scene keep;
    BuildTempleScene(keep, resources);
    int keepCount = keep.BuildInventory().entityCount;
    load = SceneSerializer::LoadFromJsonText(keep, "{ this is not json", resources);
    if (load.ok || keep.BuildInventory().entityCount != keepCount)
        return fail("Malformed JSON did not preserve the current scene");
    ss << "PASS: malformed JSON rejected\n";

    load = SceneSerializer::LoadFromJsonText(keep,
        R"({"format":"engine-scene","version":1,"name":"Bad","entities":[
            {"id":"1","name":"A","transform":{"position":[0,0,0],"rotation":[0,0,0],"scale":[1,1,1]}},
            {"id":"1","name":"B","transform":{"position":[0,0,0],"rotation":[0,0,0],"scale":[1,1,1]}}
        ]})", resources);
    if (load.ok || keep.BuildInventory().entityCount != keepCount)
        return fail("Duplicate IDs were not rejected safely");
    ss << "PASS: duplicate IDs rejected\n";

    load = SceneSerializer::LoadInto(keep, resources.ProjectRoot() + "/scenes/missing_scene.json", resources);
    if (load.ok || keep.BuildInventory().entityCount != keepCount)
        return fail("Missing scene file did not preserve the current scene");
    ss << "PASS: missing scene preserves current scene\n";

    Scene other;
    BuildTempleScene(other, resources);
    other.Clear();
    if (!resources.GetMesh(AssetIds::Cube) || !resources.GetTexture(AssetIds::TexStone))
        return fail("Scene destruction invalidated cached resources");
    ss << "PASS: scene destruction does not release shared resources\n";

    (void)renderer;
    report = ss.str() + "ALL P1-C VALIDATION CHECKS PASSED\n";
    return true;
}
