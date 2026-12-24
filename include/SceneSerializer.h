#pragma once
#include "Scene.h"
#include "ResourceManager.h"
#include <string>

struct SceneLoadResult {
    bool ok = false;
    std::string error;
};

class SceneSerializer {
public:
    static constexpr int kFormatVersion = 1;

    static bool Save(const Scene& scene, const std::string& path, std::string& error);
    static SceneLoadResult LoadInto(Scene& destination, const std::string& path, ResourceManager& resources);
    static SceneLoadResult LoadFromJsonText(Scene& destination, const std::string& jsonText, ResourceManager& resources);
};
