#include "../include/SceneSystems.h"
#include <cmath>
#include <fstream>
#include <sstream>

entt::entity FindPrimaryCamera(Scene& scene) {
    auto view = scene.Registry().view<CameraComponent>();
    for (auto entity : view) {
        if (view.get<CameraComponent>(entity).primary)
            return entity;
    }
    return entt::null;
}

entt::entity FindPlayer(Scene& scene) {
    auto view = scene.Registry().view<TagComponent, ColliderComponent>();
    for (auto entity : view) {
        if (view.get<TagComponent>(entity).name == "Player")
            return entity;
    }
    return entt::null;
}

void BuildPhysicsFromScene(Scene& scene, Physics& physics) {
    physics.Clear();
    auto view = scene.Registry().view<TransformComponent, ColliderComponent>();
    for (auto entity : view) {
        auto& transform = view.get<TransformComponent>(entity);
        auto& collider = view.get<ColliderComponent>(entity);
        collider.bodyIndex = -1;
        if (!collider.enabled) continue;

        PhysicsBody body;
        body.position = {
            transform.position.x + collider.offset.x,
            transform.position.y + collider.offset.y,
            transform.position.z + collider.offset.z
        };
        body.halfExtent = collider.halfExtent;
        body.isStatic = collider.isStatic;
        collider.bodyIndex = physics.AddBody(body);
    }
}

void SyncPhysicsToScene(Scene& scene, Physics& physics) {
    auto view = scene.Registry().view<TransformComponent, ColliderComponent>();
    for (auto entity : view) {
        auto& transform = view.get<TransformComponent>(entity);
        auto& collider = view.get<ColliderComponent>(entity);
        if (!collider.enabled || collider.bodyIndex < 0) continue;
        if (collider.bodyIndex >= physics.BodyCount()) continue;

        PhysicsBody& body = physics.GetBody(collider.bodyIndex);
        if (!collider.isStatic) {
            transform.position = {
                body.position.x - collider.offset.x,
                body.position.y - collider.offset.y,
                body.position.z - collider.offset.z
            };
        }
        else {
            body.position = {
                transform.position.x + collider.offset.x,
                transform.position.y + collider.offset.y,
                transform.position.z + collider.offset.z
            };
            body.halfExtent = collider.halfExtent;
        }
    }
}

void SyncCameraToScene(Scene& scene, Camera& camera) {
    auto entity = FindPrimaryCamera(scene);
    if (!scene.IsValid(entity)) return;

    auto& transform = scene.Registry().get<TransformComponent>(entity);
    auto& cam = scene.Registry().get<CameraComponent>(entity);
    XMFLOAT3 pos;
    XMStoreFloat3(&pos, camera.GetPosition());
    transform.position = pos;
    transform.rotation = { camera.GetPitch(), camera.GetYaw(), 0.f };
    cam.yaw = camera.GetYaw();
    cam.pitch = camera.GetPitch();
    cam.flyMode = camera.FlyMode();
}

void ApplySceneEnvironment(const Scene& scene, Renderer& renderer) {
    const auto& env = scene.Environment();
    renderer.SetSky(env.skyZenith, env.skyHorizon);
    renderer.SetFog(env.fogColor, env.fogStart, env.fogEnd);
}

void ApplySceneLights(Scene& scene, Renderer& renderer, float time) {
    auto dirView = scene.Registry().view<DirectionalLightComponent>();
    bool appliedDir = false;
    for (auto entity : dirView) {
        const auto& light = dirView.get<DirectionalLightComponent>(entity);
        renderer.SetLight(light.direction, light.color, light.intensity, light.skyAmbient, light.groundAmbient);
        appliedDir = true;
        break;
    }
    (void)appliedDir;

    renderer.ClearPointLights();
    auto pointView = scene.Registry().view<TransformComponent, PointLightComponent>();
    int submitted = 0;
    for (auto entity : pointView) {
        if (submitted >= kMaxPointLights) break;
        const auto& transform = pointView.get<TransformComponent>(entity);
        auto& light = pointView.get<PointLightComponent>(entity);
        float intensity = light.intensity;
        if (light.flicker)
            intensity += 0.35f * std::sin(time * 9.f + (float)submitted * 1.7f);
        renderer.AddPointLight(transform.position, light.color, intensity, light.range);
        submitted++;
    }
}

bool ApplyPrimaryCamera(Scene& scene, Renderer& renderer, int width, int height) {
    auto entity = FindPrimaryCamera(scene);
    if (!scene.IsValid(entity)) return false;
    if (!scene.Registry().all_of<TransformComponent>(entity)) return false;

    const auto& transform = scene.Registry().get<TransformComponent>(entity);
    const auto& cam = scene.Registry().get<CameraComponent>(entity);
    XMVECTOR eye = XMLoadFloat3(&transform.position);
    XMMATRIX rot = XMMatrixRotationRollPitchYaw(cam.pitch, cam.yaw, 0.f);
    XMVECTOR forward = XMVector3TransformCoord(XMVectorSet(0, 0, 1, 0), rot);
    XMVECTOR at = XMVectorAdd(eye, forward);
    renderer.SetCamera(eye, at, XMVectorSet(0, 1, 0, 0));
    renderer.SetProjection(cam.fovY, cam.nearZ, cam.farZ);
    (void)width;
    (void)height;
    return true;
}

void RenderScene(Scene& scene, Renderer& renderer, ResourceManager& resources) {
    auto view = scene.Registry().view<TransformComponent, MeshRendererComponent>();

    renderer.BeginShadowPass();
    for (auto entity : view) {
        const auto& transform = view.get<TransformComponent>(entity);
        const auto& mesh = view.get<MeshRendererComponent>(entity);
        if (!mesh.visible || !mesh.castShadow) continue;
        GpuMesh* gpu = resources.GetMesh(mesh.meshId);
        if (!gpu) continue;
        renderer.DrawShadow(*gpu, mesh.WorldMatrix(transform));
    }
    renderer.EndShadowPass();

    renderer.BeginFrame();
    renderer.DrawSky();
    for (auto entity : view) {
        const auto& transform = view.get<TransformComponent>(entity);
        const auto& mesh = view.get<MeshRendererComponent>(entity);
        if (!mesh.visible) continue;
        GpuMesh* gpu = resources.GetMesh(mesh.meshId);
        if (!gpu) continue;
        Material material = resources.ResolveMaterial(mesh.materialId);
        renderer.DrawMesh(*gpu, mesh.WorldMatrix(transform), material);
    }
    renderer.EndScene();
}

void LogSceneInventory(const Scene& scene) {
    SceneInventory inv = scene.BuildInventory();
    std::ostringstream ss;
    ss << "Scene inventory: entities=" << inv.entityCount
       << " renderables=" << inv.renderableCount
       << " cameras=" << inv.cameraCount
       << " dirLights=" << inv.directionalLightCount
       << " pointLights=" << inv.pointLightCount
       << " colliders=" << inv.colliderCount << "\n";
    for (const auto& line : inv.lines)
        ss << "  " << line << "\n";
    OutputDebugStringA(ss.str().c_str());

    char exe[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    std::string path(exe);
    size_t slash = path.find_last_of("\\/");
    if (slash != std::string::npos) path = path.substr(0, slash);
    path += "\\scene_inventory.txt";
    std::ofstream out(path);
    if (out) out << ss.str();
}
