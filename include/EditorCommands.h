#pragma once
#include "Scene.h"
#include "ResourceManager.h"
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct EntitySnapshot {
    EntityID id = 0;
    std::string name;
    TransformComponent transform;
    std::optional<MeshRendererComponent> mesh;
    std::optional<CameraComponent> camera;
    std::optional<DirectionalLightComponent> directionalLight;
    std::optional<PointLightComponent> pointLight;
    std::optional<ColliderComponent> collider;
};

EntitySnapshot CaptureEntity(const Scene& scene, EntityID id);
void RestoreEntity(Scene& scene, const EntitySnapshot& snapshot);
void DestroyEntityByID(Scene& scene, EntityID id);
bool EntitySnapshotsEqual(const EntitySnapshot& a, const EntitySnapshot& b);
bool MaterialAssetsEqual(const MaterialAsset& a, const MaterialAsset& b);
bool SceneEnvironmentsEqual(const SceneEnvironment& a, const SceneEnvironment& b);

class EditorCommand {
public:
    virtual ~EditorCommand() = default;
    virtual void Undo(Scene& scene, ResourceManager& resources) = 0;
    virtual void Redo(Scene& scene, ResourceManager& resources) = 0;
    virtual const char* Name() const = 0;
    EntityID SelectionAfterUndo() const { return m_selectionUndo; }
    EntityID SelectionAfterRedo() const { return m_selectionRedo; }

protected:
    EntityID m_selectionUndo = 0;
    EntityID m_selectionRedo = 0;
};

class CreateEntityCommand : public EditorCommand {
public:
    explicit CreateEntityCommand(EntitySnapshot snapshot);
    void Undo(Scene& scene, ResourceManager& resources) override;
    void Redo(Scene& scene, ResourceManager& resources) override;
    const char* Name() const override { return "Create Entity"; }

private:
    EntitySnapshot m_snapshot;
};

class DeleteEntityCommand : public EditorCommand {
public:
    explicit DeleteEntityCommand(EntitySnapshot snapshot);
    void Undo(Scene& scene, ResourceManager& resources) override;
    void Redo(Scene& scene, ResourceManager& resources) override;
    const char* Name() const override { return "Delete Entity"; }

private:
    EntitySnapshot m_snapshot;
};

class EntityEditCommand : public EditorCommand {
public:
    EntityEditCommand(EntitySnapshot before, EntitySnapshot after, const char* name);
    void Undo(Scene& scene, ResourceManager& resources) override;
    void Redo(Scene& scene, ResourceManager& resources) override;
    const char* Name() const override { return m_name; }

private:
    EntitySnapshot m_before;
    EntitySnapshot m_after;
    const char* m_name = "Edit Entity";
};

class MaterialEditCommand : public EditorCommand {
public:
    MaterialEditCommand(MaterialAsset before, MaterialAsset after);
    void Undo(Scene& scene, ResourceManager& resources) override;
    void Redo(Scene& scene, ResourceManager& resources) override;
    const char* Name() const override { return "Edit Material"; }

private:
    MaterialAsset m_before;
    MaterialAsset m_after;
};

class EnvironmentEditCommand : public EditorCommand {
public:
    EnvironmentEditCommand(SceneEnvironment before, SceneEnvironment after);
    void Undo(Scene& scene, ResourceManager& resources) override;
    void Redo(Scene& scene, ResourceManager& resources) override;
    const char* Name() const override { return "Edit Environment"; }

private:
    SceneEnvironment m_before;
    SceneEnvironment m_after;
};

class EditorCommandHistory {
public:
    static constexpr int kMaxOperations = 100;

    void Clear();
    void Push(std::unique_ptr<EditorCommand> command);
    bool CanUndo() const { return !m_undo.empty(); }
    bool CanRedo() const { return !m_redo.empty(); }
    EntityID Undo(Scene& scene, ResourceManager& resources);
    EntityID Redo(Scene& scene, ResourceManager& resources);
    const char* UndoName() const;
    const char* RedoName() const;

private:
    std::vector<std::unique_ptr<EditorCommand>> m_undo;
    std::vector<std::unique_ptr<EditorCommand>> m_redo;
};
