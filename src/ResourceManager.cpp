#include "../include/ResourceManager.h"
#include "../include/AssetIds.h"
#include "../include/TempleScene.h"
#include "../vendor/nlohmann/json.hpp"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <cmath>
#include <cctype>

namespace fs = std::filesystem;
using json = nlohmann::json;

static std::string Narrow(const fs::path& path) {
    return path.generic_string();
}

static std::wstring Widen(const std::string& text) {
    return std::wstring(text.begin(), text.end());
}

static std::string FindProjectRoot() {
    auto looksLikeRoot = [](const fs::path& dir) {
        return fs::exists(dir / "engine.vcxproj")
            || fs::exists(dir / "scenes" / "temple.json")
            || fs::exists(dir / "assets" / "models");
    };

    char exe[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    fs::path cursor = fs::path(exe).parent_path();
    for (int i = 0; i < 6; i++) {
        if (looksLikeRoot(cursor))
            return Narrow(cursor);
        if (!cursor.has_parent_path()) break;
        cursor = cursor.parent_path();
    }

    fs::path cwd = fs::current_path();
    if (looksLikeRoot(cwd))
        return Narrow(cwd);
    return Narrow(fs::path(exe).parent_path());
}

static bool Finite(float v) {
    return std::isfinite(v);
}

void ResourceManager::Init(Renderer& renderer) {
    m_renderer = &renderer;
    m_projectRoot = FindProjectRoot();
    RegisterBuiltins();
    LoadDefaultMaterials();
    LoadMesh(AssetIds::Sword);
    m_initialized = true;
}

void ResourceManager::Shutdown() {
    if (m_renderer) {
        for (auto& pair : m_meshes)
            m_renderer->ReleaseMesh(pair.second);
    }
    m_meshes.clear();
    m_cpuMeshes.clear();
    m_textures.clear();
    m_materials.clear();
    m_meshLoads.clear();
    m_textureLoads.clear();
    m_renderer = nullptr;
    m_initialized = false;
}

std::string ResourceManager::ResolvePath(const std::string& relative) const {
    if (relative.rfind("builtin://", 0) == 0)
        return relative;
    fs::path rel(relative);
    if (rel.is_absolute())
        return relative;

    fs::path rooted = fs::path(m_projectRoot) / rel;
    if (fs::exists(rooted))
        return Narrow(rooted);

    char exe[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    fs::path besideExe = fs::path(exe).parent_path() / rel;
    if (fs::exists(besideExe))
        return Narrow(besideExe);

    fs::path cwd = fs::current_path() / rel;
    if (fs::exists(cwd))
        return Narrow(cwd);

    return Narrow(rooted);
}

GpuMesh ResourceManager::UploadMesh(const Mesh& mesh) {
    return m_renderer->CreateMesh(mesh);
}

void ResourceManager::RegisterBuiltins() {
    auto addMesh = [&](const char* id, const Mesh& cpu) {
        m_cpuMeshes[id] = cpu;
        m_meshes[id] = UploadMesh(cpu);
        m_meshLoads[id] = 1;
    };
    addMesh(AssetIds::Cube, MakeBoxMesh());
    addMesh(AssetIds::Cylinder, MakeCylinderMesh());
    addMesh(AssetIds::PlaneGrass, MakePlaneMesh(70.f));
    addMesh(AssetIds::PlaneCourtyard, MakePlaneMesh(14.f));
    addMesh(AssetIds::Plane, MakePlaneMesh(1.f));
    addMesh(AssetIds::Sphere, MakeSphereMesh());

    auto addTex = [&](const char* id, Texture&& tex) {
        m_textures.emplace(id, std::move(tex));
        m_textureLoads[id] = 1;
    };
    ID3D11Device* device = m_renderer->GetDevice();
    addTex(AssetIds::TexWhite, Texture::White(device));
    addTex(AssetIds::TexFlatNormal, Texture::FlatNormal(device));
    addTex(AssetIds::TexGrass, Texture::Grass(device));
    addTex(AssetIds::TexStone, Texture::Stone(device));
    addTex(AssetIds::TexBrick, Texture::Brick(device));
    addTex(AssetIds::TexWood, Texture::Wood(device));
    addTex(AssetIds::TexMetal, Texture::Metal(device));
    addTex(AssetIds::TexGrassNormal, Texture::GrassNormal(device));
    addTex(AssetIds::TexStoneNormal, Texture::StoneNormal(device));
    addTex(AssetIds::TexBrickNormal, Texture::BrickNormal(device));
    addTex(AssetIds::TexWoodNormal, Texture::WoodNormal(device));
    addTex(AssetIds::TexMetalNormal, Texture::MetalNormal(device));

    uint8_t magenta[16] = {
        255, 0, 255, 255,  20, 20, 20, 255,
        20, 20, 20, 255,   255, 0, 255, 255
    };
    addTex(AssetIds::TexFallback, Texture::FromPixels(device, 2, 2, magenta, false));

    MaterialAsset fallback;
    fallback.id = AssetIds::MatFallback;
    fallback.tint = { 1.f, 0.f, 1.f, 1.f };
    fallback.albedoId = AssetIds::TexFallback;
    fallback.normalId = AssetIds::TexFlatNormal;
    fallback.normalStrength = 0.f;
    m_materials[fallback.id] = fallback;

    MaterialAsset defaults;
    defaults.id = AssetIds::MatDefault;
    defaults.tint = { 0.62f, 0.62f, 0.64f, 1.f };
    defaults.albedoId = AssetIds::TexWhite;
    defaults.normalId = AssetIds::TexFlatNormal;
    defaults.normalStrength = 0.f;
    defaults.specular = 0.12f;
    defaults.shininess = 24.f;
    m_materials[defaults.id] = defaults;
}

bool ResourceManager::LoadMaterialFile(const std::string& id, const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        m_lastError = "Could not open material file: " + path;
        return false;
    }
    json doc;
    try {
        in >> doc;
    }
    catch (const std::exception& e) {
        m_lastError = std::string("Malformed material JSON: ") + e.what();
        return false;
    }

    MaterialAsset asset;
    asset.id = id;
    try {
        if (doc.contains("tint") && doc["tint"].is_array() && doc["tint"].size() >= 3) {
            asset.tint.x = doc["tint"][0].get<float>();
            asset.tint.y = doc["tint"][1].get<float>();
            asset.tint.z = doc["tint"][2].get<float>();
            asset.tint.w = doc["tint"].size() > 3 ? doc["tint"][3].get<float>() : 1.f;
        }
        asset.specular = doc.value("specular", asset.specular);
        asset.shininess = doc.value("shininess", asset.shininess);
        asset.uvScale = doc.value("uvScale", asset.uvScale);
        asset.emissive = doc.value("emissive", asset.emissive);
        asset.normalStrength = doc.value("normalStrength", asset.normalStrength);
        asset.albedoId = doc.value("albedo", std::string(AssetIds::TexWhite));
        asset.normalId = doc.value("normal", std::string(AssetIds::TexFlatNormal));
        asset.metallic = doc.value("metallic", 0.f);
        asset.roughness = doc.value("roughness", 1.f);
        asset.ao = doc.value("ao", 1.f);
    }
    catch (const std::exception& e) {
        m_lastError = std::string("Invalid material fields in ") + id + ": " + e.what();
        return false;
    }

    if (!Finite(asset.specular) || !Finite(asset.shininess) || !Finite(asset.uvScale)
        || !Finite(asset.emissive) || !Finite(asset.normalStrength)) {
        m_lastError = "Material contains non-finite values: " + id;
        return false;
    }

    LoadTexture(asset.albedoId);
    LoadTexture(asset.normalId);
    m_materials[id] = asset;
    return true;
}

void ResourceManager::LoadDefaultMaterials() {
    const char* files[] = {
        AssetIds::MatGrass, AssetIds::MatStone, AssetIds::MatCourtyard, AssetIds::MatBrick,
        AssetIds::MatWood, AssetIds::MatMetal, AssetIds::MatGold, AssetIds::MatFlame
    };
    for (const char* id : files)
        LoadMaterial(id);
}

bool ResourceManager::LoadMesh(const std::string& id) {
    m_meshLoads[id]++;
    if (m_meshes.find(id) != m_meshes.end())
        return true;
    if (!m_renderer) {
        m_lastError = "ResourceManager is not initialized";
        return false;
    }

    try {
        Mesh cpu;
        if (id == AssetIds::Cube) cpu = MakeBoxMesh();
        else if (id == AssetIds::Cylinder) cpu = MakeCylinderMesh();
        else if (id == AssetIds::PlaneGrass) cpu = MakePlaneMesh(70.f);
        else if (id == AssetIds::PlaneCourtyard) cpu = MakePlaneMesh(14.f);
        else if (id == AssetIds::Plane) cpu = MakePlaneMesh(1.f);
        else if (id == AssetIds::Sphere) cpu = MakeSphereMesh();
        else {
            std::string path = ResolvePath(id);
            cpu = ObjLoader::Load(path, { 1, 1, 1, 1 });
        }
        m_cpuMeshes[id] = cpu;
        m_meshes[id] = UploadMesh(cpu);
        return true;
    }
    catch (const std::exception& e) {
        m_lastError = std::string("Failed to load mesh '") + id + "': " + e.what();
        OutputDebugStringA((m_lastError + "\n").c_str());
        return false;
    }
}

bool ResourceManager::LoadTexture(const std::string& id) {
    m_textureLoads[id]++;
    if (m_textures.find(id) != m_textures.end())
        return true;
    if (!m_renderer) {
        m_lastError = "ResourceManager is not initialized";
        return false;
    }
    if (id.rfind("builtin://", 0) == 0) {
        m_lastError = "Unknown builtin texture: " + id;
        return false;
    }

    try {
        std::string path = ResolvePath(id);
        Texture tex = Texture::Load(m_renderer->GetDevice(), Widen(path));
        m_textures.emplace(id, std::move(tex));
        return true;
    }
    catch (const std::exception& e) {
        m_lastError = std::string("Failed to load texture '") + id + "': " + e.what();
        OutputDebugStringA((m_lastError + "\n").c_str());
        return false;
    }
}

bool ResourceManager::LoadMaterial(const std::string& id) {
    if (m_materials.find(id) != m_materials.end())
        return true;
    if (id == AssetIds::MatFallback)
        return true;
    return LoadMaterialFile(id, ResolvePath(id));
}

bool ResourceManager::SaveMaterial(const std::string& id, std::string& error) {
    auto it = m_materials.find(id);
    if (it == m_materials.end()) {
        error = "Material is not loaded: " + id;
        return false;
    }
    if (id.rfind("builtin://", 0) == 0) {
        error = "Builtin materials cannot be saved to disk: " + id;
        return false;
    }

    const MaterialAsset& asset = it->second;
    json doc;
    doc["tint"] = json::array({ asset.tint.x, asset.tint.y, asset.tint.z, asset.tint.w });
    doc["specular"] = asset.specular;
    doc["shininess"] = asset.shininess;
    doc["uvScale"] = asset.uvScale;
    doc["emissive"] = asset.emissive;
    doc["normalStrength"] = asset.normalStrength;
    doc["albedo"] = asset.albedoId;
    doc["normal"] = asset.normalId;
    doc["metallic"] = asset.metallic;
    doc["roughness"] = asset.roughness;
    doc["ao"] = asset.ao;

    std::string path = ResolvePath(id);
    std::ofstream out(path);
    if (!out) {
        error = "Could not write material file: " + path;
        return false;
    }
    out << doc.dump(2);
    return true;
}

bool ResourceManager::ImportAsset(const std::string& relativePath) {
    std::string lower = relativePath;
    for (char& c : lower) c = (char)tolower((unsigned char)c);
    if (lower.size() >= 4 && lower.substr(lower.size() - 4) == ".obj")
        return LoadMesh(relativePath);
    if (lower.size() >= 5 && lower.substr(lower.size() - 5) == ".json")
        return LoadMaterial(relativePath);
    return LoadTexture(relativePath);
}

GpuMesh* ResourceManager::GetMesh(const std::string& id) {
    auto it = m_meshes.find(id);
    if (it != m_meshes.end())
        return &it->second;
    if (!id.empty())
        LoadMesh(id);
    it = m_meshes.find(id);
    if (it != m_meshes.end())
        return &it->second;
    auto fallback = m_meshes.find(AssetIds::Cube);
    return fallback == m_meshes.end() ? nullptr : &fallback->second;
}

Texture* ResourceManager::GetTexture(const std::string& id) {
    auto it = m_textures.find(id);
    if (it != m_textures.end())
        return &it->second;
    if (!id.empty())
        LoadTexture(id);
    it = m_textures.find(id);
    if (it != m_textures.end())
        return &it->second;
    auto fallback = m_textures.find(AssetIds::TexFallback);
    return fallback == m_textures.end() ? nullptr : &fallback->second;
}

const Mesh* ResourceManager::GetCpuMesh(const std::string& id) const {
    auto it = m_cpuMeshes.find(id);
    return it == m_cpuMeshes.end() ? nullptr : &it->second;
}

MaterialAsset* ResourceManager::GetMaterialAsset(const std::string& id) {
    auto it = m_materials.find(id);
    if (it != m_materials.end())
        return &it->second;
    if (!id.empty())
        LoadMaterial(id);
    it = m_materials.find(id);
    if (it != m_materials.end())
        return &it->second;
    auto fallback = m_materials.find(AssetIds::MatFallback);
    return fallback == m_materials.end() ? nullptr : &fallback->second;
}

Material ResourceManager::ResolveMaterial(const std::string& id) {
    MaterialAsset* asset = GetMaterialAsset(id);
    Material material;
    if (!asset)
        return material;
    material.tint = asset->tint;
    material.specular = asset->specular;
    material.shininess = asset->shininess;
    material.uvScale = asset->uvScale;
    material.emissive = asset->emissive;
    material.normalStrength = asset->normalStrength;
    Texture* albedo = asset->albedoId.empty() ? GetTexture(AssetIds::TexWhite) : GetTexture(asset->albedoId);
    Texture* normal = asset->normalId.empty() ? GetTexture(AssetIds::TexFlatNormal) : GetTexture(asset->normalId);
    material.albedo = albedo ? albedo->SRV() : nullptr;
    material.normalMap = normal ? normal->SRV() : nullptr;
    return material;
}

std::string ResourceManager::CloneMaterial(const std::string& sourceId, const std::string& newId) {
    MaterialAsset* source = GetMaterialAsset(sourceId);
    if (!source) return {};
    MaterialAsset clone = *source;
    clone.id = newId;
    m_materials[newId] = clone;
    return newId;
}

std::vector<std::string> ResourceManager::MeshIds() const {
    std::vector<std::string> ids;
    for (const auto& pair : m_meshes) ids.push_back(pair.first);
    return ids;
}

std::vector<std::string> ResourceManager::TextureIds() const {
    std::vector<std::string> ids;
    for (const auto& pair : m_textures) ids.push_back(pair.first);
    return ids;
}

std::vector<std::string> ResourceManager::MaterialIds() const {
    std::vector<std::string> ids;
    for (const auto& pair : m_materials) ids.push_back(pair.first);
    return ids;
}

int ResourceManager::MeshLoadCount(const std::string& id) const {
    auto it = m_meshLoads.find(id);
    return it == m_meshLoads.end() ? 0 : it->second;
}

int ResourceManager::TextureLoadCount(const std::string& id) const {
    auto it = m_textureLoads.find(id);
    return it == m_textureLoads.end() ? 0 : it->second;
}
