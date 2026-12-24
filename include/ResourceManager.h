#pragma once
#include "Engine.h"
#include <string>
#include <unordered_map>
#include <vector>

struct MaterialAsset {
    std::string id;
    XMFLOAT4 tint{ 1, 1, 1, 1 };
    float specular = 0.18f;
    float shininess = 32.f;
    float uvScale = 1.f;
    float emissive = 0.f;
    float normalStrength = 1.f;
    std::string albedoId;
    std::string normalId;
    // Reserved for P3-A. Unused by the current Blinn-Phong renderer.
    float metallic = 0.f;
    float roughness = 1.f;
    float ao = 1.f;
};

class ResourceManager {
public:
    void Init(Renderer& renderer);
    void Shutdown();

    const std::string& ProjectRoot() const { return m_projectRoot; }
    std::string ResolvePath(const std::string& relative) const;

    bool LoadMesh(const std::string& id);
    bool LoadTexture(const std::string& id);
    bool LoadMaterial(const std::string& id);
    bool SaveMaterial(const std::string& id, std::string& error);
    bool ImportAsset(const std::string& relativePath);

    GpuMesh* GetMesh(const std::string& id);
    Texture* GetTexture(const std::string& id);
    const Mesh* GetCpuMesh(const std::string& id) const;
    MaterialAsset* GetMaterialAsset(const std::string& id);
    Material ResolveMaterial(const std::string& id);

    // Shared materials are editor-owned. Clone before runtime mutation.
    std::string CloneMaterial(const std::string& sourceId, const std::string& newId);

    std::vector<std::string> MeshIds() const;
    std::vector<std::string> TextureIds() const;
    std::vector<std::string> MaterialIds() const;

    int MeshLoadCount(const std::string& id) const;
    int TextureLoadCount(const std::string& id) const;
    const std::string& LastError() const { return m_lastError; }

private:
    void RegisterBuiltins();
    void LoadDefaultMaterials();
    bool LoadMaterialFile(const std::string& id, const std::string& path);
    GpuMesh UploadMesh(const Mesh& mesh);

    Renderer* m_renderer = nullptr;
    std::string m_projectRoot;
    std::string m_lastError;
    bool m_initialized = false;

    std::unordered_map<std::string, GpuMesh> m_meshes;
    std::unordered_map<std::string, Mesh> m_cpuMeshes;
    std::unordered_map<std::string, Texture> m_textures;
    std::unordered_map<std::string, MaterialAsset> m_materials;
    std::unordered_map<std::string, int> m_meshLoads;
    std::unordered_map<std::string, int> m_textureLoads;
};
