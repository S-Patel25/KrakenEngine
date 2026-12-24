#include "../include/Scene.h"
#include <algorithm>
#include <sstream>
#include <stdexcept>
#include <vector>

EntityID Scene::NextID() {
    return m_nextID++;
}

entt::entity Scene::CreateEntity(const std::string& name) {
    return CreateEntityWithID(NextID(), name);
}

entt::entity Scene::CreateEntityWithID(EntityID id, const std::string& name) {
    if (id == 0)
        throw std::runtime_error("Scene::CreateEntityWithID: entity ID 0 is reserved");
    if (m_lookup.find(id) != m_lookup.end())
        throw std::runtime_error("Scene::CreateEntityWithID: duplicate entity ID");

    auto entity = m_registry.create();
    m_registry.emplace<IDComponent>(entity, IDComponent{ id });
    m_registry.emplace<TagComponent>(entity, TagComponent{ name });
    m_registry.emplace<TransformComponent>(entity);
    m_lookup[id] = entity;
    if (id >= m_nextID)
        m_nextID = id + 1;
    return entity;
}

void Scene::DestroyEntity(entt::entity entity) {
    if (!m_registry.valid(entity)) return;
    if (auto* id = m_registry.try_get<IDComponent>(entity))
        m_lookup.erase(id->id);
    m_registry.destroy(entity);
}

void Scene::DestroyEntity(EntityID id) {
    auto it = m_lookup.find(id);
    if (it == m_lookup.end()) return;
    DestroyEntity(it->second);
}

entt::entity Scene::Find(EntityID id) const {
    auto it = m_lookup.find(id);
    if (it == m_lookup.end()) return entt::null;
    return it->second;
}

bool Scene::IsValid(entt::entity entity) const {
    return entity != entt::null && m_registry.valid(entity);
}

void Scene::Clear() {
    m_registry.clear();
    m_lookup.clear();
    m_nextID = 1;
    m_name = "Untitled";
    m_environment = SceneEnvironment{};
}

void Scene::CopyFrom(const Scene& source) {
    Clear();
    m_name = source.m_name;
    m_environment = source.m_environment;
    m_nextID = source.m_nextID;

    auto view = source.m_registry.view<IDComponent, TagComponent, TransformComponent>();
    std::vector<entt::entity> entities;
    for (auto entity : view)
        entities.push_back(entity);
    std::sort(entities.begin(), entities.end(), [&](entt::entity a, entt::entity b) {
        return view.get<IDComponent>(a).id < view.get<IDComponent>(b).id;
    });

    for (auto src : entities) {
        const auto& id = view.get<IDComponent>(src);
        const auto& tag = view.get<TagComponent>(src);
        auto dst = CreateEntityWithID(id.id, tag.name);
        m_registry.get<TransformComponent>(dst) = view.get<TransformComponent>(src);
        if (auto* mesh = source.m_registry.try_get<MeshRendererComponent>(src))
            m_registry.emplace<MeshRendererComponent>(dst, *mesh);
        if (auto* cam = source.m_registry.try_get<CameraComponent>(src))
            m_registry.emplace<CameraComponent>(dst, *cam);
        if (auto* light = source.m_registry.try_get<DirectionalLightComponent>(src))
            m_registry.emplace<DirectionalLightComponent>(dst, *light);
        if (auto* light = source.m_registry.try_get<PointLightComponent>(src))
            m_registry.emplace<PointLightComponent>(dst, *light);
        if (auto* col = source.m_registry.try_get<ColliderComponent>(src)) {
            auto& copy = m_registry.emplace<ColliderComponent>(dst, *col);
            copy.bodyIndex = -1;
        }
    }
}

SceneInventory Scene::BuildInventory() const {
    SceneInventory inv;
    auto view = m_registry.view<IDComponent, TagComponent>();
    for (auto entity : view) {
        inv.entityCount++;
        const auto& id = view.get<IDComponent>(entity);
        const auto& tag = view.get<TagComponent>(entity);
        if (m_registry.all_of<MeshRendererComponent>(entity)) inv.renderableCount++;
        if (m_registry.all_of<CameraComponent>(entity)) inv.cameraCount++;
        if (m_registry.all_of<DirectionalLightComponent>(entity)) inv.directionalLightCount++;
        if (m_registry.all_of<PointLightComponent>(entity)) inv.pointLightCount++;
        if (m_registry.all_of<ColliderComponent>(entity)) inv.colliderCount++;

        std::ostringstream ss;
        ss << tag.name << " [" << id.id << "]";
        inv.lines.push_back(ss.str());
    }
    return inv;
}
