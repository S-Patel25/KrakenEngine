#include "../include/SceneSerializer.h"
#include "../vendor/nlohmann/json.hpp"
#include <fstream>
#include <sstream>
#include <cmath>
#include <algorithm>
#include <unordered_set>
#include <vector>

using json = nlohmann::json;

static bool Finite(float v) { return std::isfinite(v); }

static json Vec3(const XMFLOAT3& v) { return json::array({ v.x, v.y, v.z }); }
static json Vec4(const XMFLOAT4& v) { return json::array({ v.x, v.y, v.z, v.w }); }

static bool ReadFloat(const json& value, float& out, std::string& error, const char* field) {
    if (!value.is_number()) {
        error = std::string("Field '") + field + "' must be a number";
        return false;
    }
    out = value.get<float>();
    if (!Finite(out)) {
        error = std::string("Field '") + field + "' is not finite";
        return false;
    }
    return true;
}

static bool ReadVec3(const json& value, XMFLOAT3& out, std::string& error, const char* field) {
    if (!value.is_array() || value.size() < 3) {
        error = std::string("Field '") + field + "' must be a 3-element array";
        return false;
    }
    return ReadFloat(value[0], out.x, error, field)
        && ReadFloat(value[1], out.y, error, field)
        && ReadFloat(value[2], out.z, error, field);
}

static bool ReadEntityID(const json& value, EntityID& out, std::string& error) {
    try {
        if (value.is_string()) {
            out = std::stoull(value.get<std::string>());
        }
        else if (value.is_number_unsigned() || value.is_number_integer()) {
            // JSON numbers are IEEE doubles. Reject values that cannot round-trip safely
            // unless they were stored as strings.
            double n = value.get<double>();
            if (n < 1.0 || n > 9007199254740991.0) {
                error = "Entity ID number is outside the safe JSON integer range; use a string";
                return false;
            }
            out = (EntityID)value.get<std::uint64_t>();
        }
        else {
            error = "Entity ID must be a string or integer";
            return false;
        }
    }
    catch (...) {
        error = "Entity ID could not be parsed";
        return false;
    }
    if (out == 0) {
        error = "Entity ID 0 is reserved";
        return false;
    }
    return true;
}

static json SerializeEntity(Scene& scene, entt::entity entity) {
    json e;
    const auto& id = scene.Registry().get<IDComponent>(entity);
    const auto& tag = scene.Registry().get<TagComponent>(entity);
    const auto& transform = scene.Registry().get<TransformComponent>(entity);
    e["id"] = std::to_string(id.id);
    e["name"] = tag.name;
    e["transform"] = {
        { "position", Vec3(transform.position) },
        { "rotation", Vec3(transform.rotation) },
        { "scale", Vec3(transform.scale) }
    };

    if (auto* mesh = scene.Registry().try_get<MeshRendererComponent>(entity)) {
        e["meshRenderer"] = {
            { "mesh", mesh->meshId },
            { "material", mesh->materialId },
            { "visible", mesh->visible },
            { "castShadow", mesh->castShadow },
            { "localPivot", Vec3(mesh->localPivot) }
        };
    }
    if (auto* cam = scene.Registry().try_get<CameraComponent>(entity)) {
        e["camera"] = {
            { "fovY", cam->fovY },
            { "nearZ", cam->nearZ },
            { "farZ", cam->farZ },
            { "primary", cam->primary },
            { "flyMode", cam->flyMode },
            { "yaw", cam->yaw },
            { "pitch", cam->pitch },
            { "moveSpeed", cam->moveSpeed },
            { "lookSpeed", cam->lookSpeed }
        };
    }
    if (auto* light = scene.Registry().try_get<DirectionalLightComponent>(entity)) {
        e["directionalLight"] = {
            { "direction", Vec3(light->direction) },
            { "color", Vec3(light->color) },
            { "intensity", light->intensity },
            { "skyAmbient", Vec3(light->skyAmbient) },
            { "groundAmbient", Vec3(light->groundAmbient) },
            { "castShadows", light->castShadows }
        };
    }
    if (auto* light = scene.Registry().try_get<PointLightComponent>(entity)) {
        e["pointLight"] = {
            { "color", Vec3(light->color) },
            { "intensity", light->intensity },
            { "range", light->range },
            { "flicker", light->flicker }
        };
    }
    if (auto* col = scene.Registry().try_get<ColliderComponent>(entity)) {
        e["collider"] = {
            { "halfExtent", Vec3(col->halfExtent) },
            { "offset", Vec3(col->offset) },
            { "isStatic", col->isStatic },
            { "enabled", col->enabled }
        };
    }
    return e;
}

bool SceneSerializer::Save(const Scene& scene, const std::string& path, std::string& error) {
    json doc;
    doc["format"] = "engine-scene";
    doc["version"] = kFormatVersion;
    doc["name"] = scene.Name();
    doc["nextEntityId"] = std::to_string(scene.NextIDValue());
    const auto& env = scene.Environment();
    doc["environment"] = {
        { "skyZenith", Vec3(env.skyZenith) },
        { "skyHorizon", Vec3(env.skyHorizon) },
        { "fogColor", Vec3(env.fogColor) },
        { "fogStart", env.fogStart },
        { "fogEnd", env.fogEnd }
    };

    json entities = json::array();
    auto view = scene.Registry().view<IDComponent>();
    std::vector<entt::entity> ordered;
    for (auto entity : view) ordered.push_back(entity);
    std::sort(ordered.begin(), ordered.end(), [&](entt::entity a, entt::entity b) {
        return scene.Registry().get<IDComponent>(a).id < scene.Registry().get<IDComponent>(b).id;
    });
    Scene& mutableScene = const_cast<Scene&>(scene);
    for (auto entity : ordered)
        entities.push_back(SerializeEntity(mutableScene, entity));
    doc["entities"] = entities;

    std::ofstream out(path);
    if (!out) {
        error = "Could not write scene file: " + path;
        return false;
    }
    out << doc.dump(2);
    return true;
}

static bool ParseEntity(Scene& scene, const json& e, ResourceManager& resources, std::unordered_set<EntityID>& seen, std::string& error) {
    if (!e.is_object()) {
        error = "Entity entry must be an object";
        return false;
    }
    if (!e.contains("id") || !e.contains("name") || !e.contains("transform")) {
        error = "Entity is missing required fields id, name, or transform";
        return false;
    }

    EntityID id = 0;
    if (!ReadEntityID(e["id"], id, error))
        return false;
    if (!seen.insert(id).second) {
        error = "Duplicate entity ID " + std::to_string(id);
        return false;
    }
    if (!e["name"].is_string()) {
        error = "Entity name must be a string";
        return false;
    }

    static const char* kKnown[] = {
        "id", "name", "transform", "meshRenderer", "camera",
        "directionalLight", "pointLight", "collider"
    };
    for (auto it = e.begin(); it != e.end(); ++it) {
        bool known = false;
        for (const char* key : kKnown) {
            if (it.key() == key) { known = true; break; }
        }
        if (!known) {
            error = "Unknown component or field '" + it.key() + "' on entity " + e["name"].get<std::string>();
            return false;
        }
    }

    auto entity = scene.CreateEntityWithID(id, e["name"].get<std::string>());
    auto& transform = scene.Registry().get<TransformComponent>(entity);
    const json& t = e["transform"];
    if (!t.is_object() || !t.contains("position") || !t.contains("rotation") || !t.contains("scale")) {
        error = "Transform is missing position, rotation, or scale";
        return false;
    }
    if (!ReadVec3(t["position"], transform.position, error, "position")
        || !ReadVec3(t["rotation"], transform.rotation, error, "rotation")
        || !ReadVec3(t["scale"], transform.scale, error, "scale"))
        return false;

    if (e.contains("meshRenderer")) {
        const json& m = e["meshRenderer"];
        if (!m.is_object() || !m.contains("mesh") || !m.contains("material")) {
            error = "meshRenderer requires mesh and material identifiers";
            return false;
        }
        auto& mesh = scene.Registry().emplace<MeshRendererComponent>(entity);
        mesh.meshId = m.value("mesh", std::string());
        mesh.materialId = m.value("material", std::string());
        mesh.visible = m.value("visible", true);
        mesh.castShadow = m.value("castShadow", true);
        if (m.contains("localPivot") && !ReadVec3(m["localPivot"], mesh.localPivot, error, "localPivot"))
            return false;
        if (!mesh.meshId.empty() && !resources.LoadMesh(mesh.meshId)) {
            OutputDebugStringA(("Missing mesh '" + mesh.meshId + "', using fallback cube\n").c_str());
        }
        if (!mesh.materialId.empty() && !resources.LoadMaterial(mesh.materialId)) {
            OutputDebugStringA(("Missing material '" + mesh.materialId + "', using fallback\n").c_str());
        }
    }
    if (e.contains("camera")) {
        const json& c = e["camera"];
        auto& cam = scene.Registry().emplace<CameraComponent>(entity);
        if (c.contains("fovY") && !ReadFloat(c["fovY"], cam.fovY, error, "fovY")) return false;
        if (c.contains("nearZ") && !ReadFloat(c["nearZ"], cam.nearZ, error, "nearZ")) return false;
        if (c.contains("farZ") && !ReadFloat(c["farZ"], cam.farZ, error, "farZ")) return false;
        cam.primary = c.value("primary", true);
        cam.flyMode = c.value("flyMode", true);
        if (c.contains("yaw") && !ReadFloat(c["yaw"], cam.yaw, error, "yaw")) return false;
        if (c.contains("pitch") && !ReadFloat(c["pitch"], cam.pitch, error, "pitch")) return false;
        if (c.contains("moveSpeed") && !ReadFloat(c["moveSpeed"], cam.moveSpeed, error, "moveSpeed")) return false;
        if (c.contains("lookSpeed") && !ReadFloat(c["lookSpeed"], cam.lookSpeed, error, "lookSpeed")) return false;
    }
    if (e.contains("directionalLight")) {
        const json& l = e["directionalLight"];
        auto& light = scene.Registry().emplace<DirectionalLightComponent>(entity);
        if (l.contains("direction") && !ReadVec3(l["direction"], light.direction, error, "direction")) return false;
        if (l.contains("color") && !ReadVec3(l["color"], light.color, error, "color")) return false;
        if (l.contains("intensity") && !ReadFloat(l["intensity"], light.intensity, error, "intensity")) return false;
        if (l.contains("skyAmbient") && !ReadVec3(l["skyAmbient"], light.skyAmbient, error, "skyAmbient")) return false;
        if (l.contains("groundAmbient") && !ReadVec3(l["groundAmbient"], light.groundAmbient, error, "groundAmbient")) return false;
        light.castShadows = l.value("castShadows", true);
    }
    if (e.contains("pointLight")) {
        const json& l = e["pointLight"];
        auto& light = scene.Registry().emplace<PointLightComponent>(entity);
        if (l.contains("color") && !ReadVec3(l["color"], light.color, error, "color")) return false;
        if (l.contains("intensity") && !ReadFloat(l["intensity"], light.intensity, error, "intensity")) return false;
        if (l.contains("range") && !ReadFloat(l["range"], light.range, error, "range")) return false;
        light.flicker = l.value("flicker", false);
    }
    if (e.contains("collider")) {
        const json& c = e["collider"];
        auto& col = scene.Registry().emplace<ColliderComponent>(entity);
        if (c.contains("halfExtent") && !ReadVec3(c["halfExtent"], col.halfExtent, error, "halfExtent")) return false;
        if (c.contains("offset") && !ReadVec3(c["offset"], col.offset, error, "offset")) return false;
        col.isStatic = c.value("isStatic", true);
        col.enabled = c.value("enabled", true);
        col.bodyIndex = -1;
    }
    return true;
}

static void CopyScene(const Scene& source, Scene& dest) {
    dest.Clear();
    dest.SetName(source.Name());
    dest.Environment() = source.Environment();
    dest.SetNextID(source.NextIDValue());

    auto view = source.Registry().view<IDComponent, TagComponent, TransformComponent>();
    for (auto entity : view) {
        const auto& id = view.get<IDComponent>(entity);
        const auto& tag = view.get<TagComponent>(entity);
        auto created = dest.CreateEntityWithID(id.id, tag.name);
        dest.Registry().get<TransformComponent>(created) = view.get<TransformComponent>(entity);
        if (auto* c = source.Registry().try_get<MeshRendererComponent>(entity))
            dest.Registry().emplace<MeshRendererComponent>(created, *c);
        if (auto* c = source.Registry().try_get<CameraComponent>(entity))
            dest.Registry().emplace<CameraComponent>(created, *c);
        if (auto* c = source.Registry().try_get<DirectionalLightComponent>(entity))
            dest.Registry().emplace<DirectionalLightComponent>(created, *c);
        if (auto* c = source.Registry().try_get<PointLightComponent>(entity))
            dest.Registry().emplace<PointLightComponent>(created, *c);
        if (auto* c = source.Registry().try_get<ColliderComponent>(entity))
            dest.Registry().emplace<ColliderComponent>(created, *c);
    }
    dest.SetNextID(source.NextIDValue());
}

SceneLoadResult SceneSerializer::LoadFromJsonText(Scene& destination, const std::string& jsonText, ResourceManager& resources) {
    SceneLoadResult result;
    json doc;
    try {
        doc = json::parse(jsonText);
    }
    catch (const std::exception& e) {
        result.error = std::string("Malformed JSON: ") + e.what();
        return result;
    }

    if (!doc.is_object() || doc.value("format", "") != "engine-scene") {
        result.error = "Scene file is missing format 'engine-scene'";
        return result;
    }
    int version = doc.value("version", 0);
    if (version != kFormatVersion) {
        result.error = "Unsupported scene version " + std::to_string(version);
        return result;
    }
    if (!doc.contains("entities") || !doc["entities"].is_array()) {
        result.error = "Scene file is missing an entities array";
        return result;
    }

    Scene temp;
    temp.SetName(doc.value("name", std::string("Untitled")));
    if (doc.contains("environment") && doc["environment"].is_object()) {
        const json& env = doc["environment"];
        std::string error;
        if (env.contains("skyZenith") && !ReadVec3(env["skyZenith"], temp.Environment().skyZenith, error, "skyZenith")) {
            result.error = error; return result;
        }
        if (env.contains("skyHorizon") && !ReadVec3(env["skyHorizon"], temp.Environment().skyHorizon, error, "skyHorizon")) {
            result.error = error; return result;
        }
        if (env.contains("fogColor") && !ReadVec3(env["fogColor"], temp.Environment().fogColor, error, "fogColor")) {
            result.error = error; return result;
        }
        if (env.contains("fogStart") && !ReadFloat(env["fogStart"], temp.Environment().fogStart, error, "fogStart")) {
            result.error = error; return result;
        }
        if (env.contains("fogEnd") && !ReadFloat(env["fogEnd"], temp.Environment().fogEnd, error, "fogEnd")) {
            result.error = error; return result;
        }
    }

    std::unordered_set<EntityID> seen;
    for (const auto& entity : doc["entities"]) {
        std::string error;
        if (!ParseEntity(temp, entity, resources, seen, error)) {
            result.error = error;
            return result;
        }
    }

    if (doc.contains("nextEntityId")) {
        EntityID nextID = 0;
        std::string error;
        if (!ReadEntityID(doc["nextEntityId"], nextID, error) && doc["nextEntityId"] != "1") {
            // nextEntityId may be 1 for empty scenes; ReadEntityID rejects 0 only.
        }
        try {
            if (doc["nextEntityId"].is_string())
                nextID = std::stoull(doc["nextEntityId"].get<std::string>());
            else if (doc["nextEntityId"].is_number())
                nextID = doc["nextEntityId"].get<std::uint64_t>();
            if (nextID > temp.NextIDValue())
                temp.SetNextID(nextID);
        }
        catch (...) {
            result.error = "nextEntityId could not be parsed";
            return result;
        }
    }

    CopyScene(temp, destination);
    result.ok = true;
    return result;
}

SceneLoadResult SceneSerializer::LoadInto(Scene& destination, const std::string& path, ResourceManager& resources) {
    SceneLoadResult result;
    std::ifstream in(path);
    if (!in) {
        result.error = "Could not open scene file: " + path;
        return result;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return LoadFromJsonText(destination, ss.str(), resources);
}
