#pragma once
#include "Scene.h"
#include "ResourceManager.h"

void BuildPhysicsFromScene(Scene& scene, Physics& physics);
void SyncPhysicsToScene(Scene& scene, Physics& physics);
void SyncCameraToScene(Scene& scene, Camera& camera);
void ApplySceneEnvironment(const Scene& scene, Renderer& renderer);
void ApplySceneLights(Scene& scene, Renderer& renderer, float time);
bool ApplyPrimaryCamera(Scene& scene, Renderer& renderer, int width, int height);
void RenderScene(Scene& scene, Renderer& renderer, ResourceManager& resources);
void LogSceneInventory(const Scene& scene);

entt::entity FindPrimaryCamera(Scene& scene);
entt::entity FindPlayer(Scene& scene);
