#include "../include/EditorCommands.h"
#include <cmath>

static bool NearlyEqual(float a, float b) {
    return std::fabs(a - b) <= 1e-5f;
}

static bool Equal3(const XMFLOAT3& a, const XMFLOAT3& b) {
    return NearlyEqual(a.x, b.x) && NearlyEqual(a.y, b.y) && NearlyEqual(a.z, b.z);
}

static bool Equal4(const XMFLOAT4& a, const XMFLOAT4& b) {
    return NearlyEqual(a.x, b.x) && NearlyEqual(a.y, b.y) && NearlyEqual(a.z, b.z) && NearlyEqual(a.w, b.w);
}

EntitySnapshot CaptureEntity(const Scene& scene, EntityID id) {
    EntitySnapshot snapshot;
    auto entity = scene.Find(id);
    if (!scene.IsValid(entity))
        return snapshot;

    snapshot.id = id;
    snapshot.name = scene.Registry().get<TagComponent>(entity).name;
    snapshot.transform = scene.Registry().get<TransformComponent>(entity);
    if (auto* mesh = scene.Registry().try_get<MeshRendererComponent>(entity))
        snapshot.mesh = *mesh;
    if (auto* cam = scene.Registry().try_get<CameraComponent>(entity))
        snapshot.camera = *cam;
    if (auto* light = scene.Registry().try_get<DirectionalLightComponent>(entity))
        snapshot.directionalLight = *light;
    if (auto* light = scene.Registry().try_get<PointLightComponent>(entity))
        snapshot.pointLight = *light;
    if (auto* col = scene.Registry().try_get<ColliderComponent>(entity)) {
        snapshot.collider = *col;
        snapshot.collider->bodyIndex = -1;
    }
    return snapshot;
}

void DestroyEntityByID(Scene& scene, EntityID id) {
    scene.DestroyEntity(id);
}

void RestoreEntity(Scene& scene, const EntitySnapshot& snapshot) {
    if (snapshot.id == 0)
        return;
    if (scene.IsValid(scene.Find(snapshot.id)))
        scene.DestroyEntity(snapshot.id);

    auto entity = scene.CreateEntityWithID(snapshot.id, snapshot.name);
    scene.Registry().get<TransformComponent>(entity) = snapshot.transform;
    if (snapshot.mesh)
        scene.Registry().emplace<MeshRendererComponent>(entity, *snapshot.mesh);
    if (snapshot.camera)
        scene.Registry().emplace<CameraComponent>(entity, *snapshot.camera);
    if (snapshot.directionalLight)
        scene.Registry().emplace<DirectionalLightComponent>(entity, *snapshot.directionalLight);
    if (snapshot.pointLight)
        scene.Registry().emplace<PointLightComponent>(entity, *snapshot.pointLight);
    if (snapshot.collider) {
        auto copy = *snapshot.collider;
        copy.bodyIndex = -1;
        scene.Registry().emplace<ColliderComponent>(entity, copy);
    }
}

bool EntitySnapshotsEqual(const EntitySnapshot& a, const EntitySnapshot& b) {
    if (a.id != b.id || a.name != b.name)
        return false;
    if (!Equal3(a.transform.position, b.transform.position) ||
        !Equal3(a.transform.rotation, b.transform.rotation) ||
        !Equal3(a.transform.scale, b.transform.scale))
        return false;
    if (a.mesh.has_value() != b.mesh.has_value() ||
        a.camera.has_value() != b.camera.has_value() ||
        a.directionalLight.has_value() != b.directionalLight.has_value() ||
        a.pointLight.has_value() != b.pointLight.has_value() ||
        a.collider.has_value() != b.collider.has_value())
        return false;
    if (a.mesh && (a.mesh->meshId != b.mesh->meshId || a.mesh->materialId != b.mesh->materialId ||
        a.mesh->visible != b.mesh->visible || a.mesh->castShadow != b.mesh->castShadow ||
        !Equal3(a.mesh->localPivot, b.mesh->localPivot)))
        return false;
    if (a.camera && (a.camera->primary != b.camera->primary || a.camera->flyMode != b.camera->flyMode ||
        !NearlyEqual(a.camera->fovY, b.camera->fovY) || !NearlyEqual(a.camera->nearZ, b.camera->nearZ) ||
        !NearlyEqual(a.camera->farZ, b.camera->farZ) || !NearlyEqual(a.camera->yaw, b.camera->yaw) ||
        !NearlyEqual(a.camera->pitch, b.camera->pitch) || !NearlyEqual(a.camera->moveSpeed, b.camera->moveSpeed) ||
        !NearlyEqual(a.camera->lookSpeed, b.camera->lookSpeed)))
        return false;
    if (a.directionalLight && (!Equal3(a.directionalLight->direction, b.directionalLight->direction) ||
        !Equal3(a.directionalLight->color, b.directionalLight->color) ||
        !NearlyEqual(a.directionalLight->intensity, b.directionalLight->intensity) ||
        !Equal3(a.directionalLight->skyAmbient, b.directionalLight->skyAmbient) ||
        !Equal3(a.directionalLight->groundAmbient, b.directionalLight->groundAmbient) ||
        a.directionalLight->castShadows != b.directionalLight->castShadows))
        return false;
    if (a.pointLight && (!Equal3(a.pointLight->color, b.pointLight->color) ||
        !NearlyEqual(a.pointLight->intensity, b.pointLight->intensity) ||
        !NearlyEqual(a.pointLight->range, b.pointLight->range) ||
        a.pointLight->flicker != b.pointLight->flicker))
        return false;
    if (a.collider && (!Equal3(a.collider->halfExtent, b.collider->halfExtent) ||
        !Equal3(a.collider->offset, b.collider->offset) ||
        a.collider->enabled != b.collider->enabled || a.collider->isStatic != b.collider->isStatic))
        return false;
    return true;
}

static bool MaterialsEqual(const MaterialAsset& a, const MaterialAsset& b) {
    return a.id == b.id && Equal4(a.tint, b.tint) && NearlyEqual(a.specular, b.specular) &&
        NearlyEqual(a.shininess, b.shininess) && NearlyEqual(a.uvScale, b.uvScale) &&
        NearlyEqual(a.emissive, b.emissive) && NearlyEqual(a.normalStrength, b.normalStrength) &&
        a.albedoId == b.albedoId && a.normalId == b.normalId;
}

static bool EnvironmentsEqual(const SceneEnvironment& a, const SceneEnvironment& b) {
    return Equal3(a.skyZenith, b.skyZenith) && Equal3(a.skyHorizon, b.skyHorizon) &&
        Equal3(a.fogColor, b.fogColor) && NearlyEqual(a.fogStart, b.fogStart) && NearlyEqual(a.fogEnd, b.fogEnd);
}

CreateEntityCommand::CreateEntityCommand(EntitySnapshot snapshot)
    : m_snapshot(std::move(snapshot)) {
    m_selectionUndo = 0;
    m_selectionRedo = m_snapshot.id;
}

void CreateEntityCommand::Undo(Scene& scene, ResourceManager&) {
    DestroyEntityByID(scene, m_snapshot.id);
}

void CreateEntityCommand::Redo(Scene& scene, ResourceManager&) {
    RestoreEntity(scene, m_snapshot);
}

DeleteEntityCommand::DeleteEntityCommand(EntitySnapshot snapshot)
    : m_snapshot(std::move(snapshot)) {
    m_selectionUndo = m_snapshot.id;
    m_selectionRedo = 0;
}

void DeleteEntityCommand::Undo(Scene& scene, ResourceManager&) {
    RestoreEntity(scene, m_snapshot);
}

void DeleteEntityCommand::Redo(Scene& scene, ResourceManager&) {
    DestroyEntityByID(scene, m_snapshot.id);
}

EntityEditCommand::EntityEditCommand(EntitySnapshot before, EntitySnapshot after, const char* name)
    : m_before(std::move(before)), m_after(std::move(after)), m_name(name) {
    m_selectionUndo = m_before.id;
    m_selectionRedo = m_after.id;
}

void EntityEditCommand::Undo(Scene& scene, ResourceManager&) {
    RestoreEntity(scene, m_before);
}

void EntityEditCommand::Redo(Scene& scene, ResourceManager&) {
    RestoreEntity(scene, m_after);
}

MaterialEditCommand::MaterialEditCommand(MaterialAsset before, MaterialAsset after)
    : m_before(std::move(before)), m_after(std::move(after)) {}

void MaterialEditCommand::Undo(Scene&, ResourceManager& resources) {
    if (auto* asset = resources.GetMaterialAsset(m_before.id))
        *asset = m_before;
}

void MaterialEditCommand::Redo(Scene&, ResourceManager& resources) {
    if (auto* asset = resources.GetMaterialAsset(m_after.id))
        *asset = m_after;
}

EnvironmentEditCommand::EnvironmentEditCommand(SceneEnvironment before, SceneEnvironment after)
    : m_before(before), m_after(after) {}

void EnvironmentEditCommand::Undo(Scene& scene, ResourceManager&) {
    scene.Environment() = m_before;
}

void EnvironmentEditCommand::Redo(Scene& scene, ResourceManager&) {
    scene.Environment() = m_after;
}

void EditorCommandHistory::Clear() {
    m_undo.clear();
    m_redo.clear();
}

void EditorCommandHistory::Push(std::unique_ptr<EditorCommand> command) {
    if (!command)
        return;
    m_redo.clear();
    m_undo.push_back(std::move(command));
    if ((int)m_undo.size() > kMaxOperations)
        m_undo.erase(m_undo.begin());
}

EntityID EditorCommandHistory::Undo(Scene& scene, ResourceManager& resources) {
    if (m_undo.empty())
        return 0;
    auto command = std::move(m_undo.back());
    m_undo.pop_back();
    command->Undo(scene, resources);
    EntityID selection = command->SelectionAfterUndo();
    m_redo.push_back(std::move(command));
    return selection;
}

EntityID EditorCommandHistory::Redo(Scene& scene, ResourceManager& resources) {
    if (m_redo.empty())
        return 0;
    auto command = std::move(m_redo.back());
    m_redo.pop_back();
    command->Redo(scene, resources);
    EntityID selection = command->SelectionAfterRedo();
    m_undo.push_back(std::move(command));
    return selection;
}

const char* EditorCommandHistory::UndoName() const {
    return m_undo.empty() ? "Undo" : m_undo.back()->Name();
}

const char* EditorCommandHistory::RedoName() const {
    return m_redo.empty() ? "Redo" : m_redo.back()->Name();
}

bool MaterialAssetsEqual(const MaterialAsset& a, const MaterialAsset& b) {
    return MaterialsEqual(a, b);
}

bool SceneEnvironmentsEqual(const SceneEnvironment& a, const SceneEnvironment& b) {
    return EnvironmentsEqual(a, b);
}
