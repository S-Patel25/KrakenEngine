#pragma once
#include "Components.h"
#include "../vendor/entt/entt.hpp"
#include <unordered_map>
#include <string>
#include <vector>

struct SceneInventory {
    int entityCount = 0;
    int renderableCount = 0;
    int cameraCount = 0;
    int directionalLightCount = 0;
    int pointLightCount = 0;
    int colliderCount = 0;
    std::vector<std::string> lines;
};

struct SceneEnvironment {
    XMFLOAT3 skyZenith{ 0.16f, 0.34f, 0.70f };
    XMFLOAT3 skyHorizon{ 0.90f, 0.70f, 0.48f };
    XMFLOAT3 fogColor{ 0.84f, 0.72f, 0.56f };
    float fogStart = 20.f;
    float fogEnd = 88.f;
};

class Scene {
public:
    entt::entity CreateEntity(const std::string& name);
    entt::entity CreateEntityWithID(EntityID id, const std::string& name);
    void DestroyEntity(entt::entity entity);
    void DestroyEntity(EntityID id);
    entt::entity Find(EntityID id) const;
    bool IsValid(entt::entity entity) const;
    void Clear();
    void CopyFrom(const Scene& source);

    const std::string& Name() const { return m_name; }
    void SetName(const std::string& name) { m_name = name; }
    SceneEnvironment& Environment() { return m_environment; }
    const SceneEnvironment& Environment() const { return m_environment; }
    EntityID NextIDValue() const { return m_nextID; }
    void SetNextID(EntityID nextID) { m_nextID = nextID; }

    entt::registry& Registry() { return m_registry; }
    const entt::registry& Registry() const { return m_registry; }

    SceneInventory BuildInventory() const;

private:
    EntityID NextID();

    std::string m_name = "Untitled";
    SceneEnvironment m_environment;
    entt::registry m_registry;
    std::unordered_map<EntityID, entt::entity> m_lookup;
    EntityID m_nextID = 1;
};
