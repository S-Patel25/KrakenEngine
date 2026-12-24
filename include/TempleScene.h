#pragma once
#include "SceneSystems.h"
#include "ResourceManager.h"

struct TempleBuildResult {
    EntityID playerID = 0;
    EntityID cameraID = 0;
    bool hasSword = false;
};

TempleBuildResult BuildTempleScene(Scene& scene, ResourceManager& resources);
bool RunSceneSelfTest();
bool RunColliderDestroyTest();
bool RunP1CValidation(Renderer& renderer, ResourceManager& resources, std::string& report);

Mesh MakeBoxMesh();
Mesh MakePlaneMesh(float half);
Mesh MakeCylinderMesh(int segments = 18);
Mesh MakeSphereMesh(int slices = 16, int stacks = 12);
