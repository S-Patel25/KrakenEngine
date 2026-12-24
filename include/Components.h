#pragma once
#include "Engine.h"
#include <string>
#include <cstdint>

using EntityID = std::uint64_t;

struct IDComponent {
    EntityID id = 0;
};

struct TagComponent {
    std::string name;
};

// Rotation is stored in radians as pitch (X), yaw (Y), roll (Z).
// World matrix convention: Scale * RotationRollPitchYaw * Translation.
struct TransformComponent {
    XMFLOAT3 position{ 0, 0, 0 };
    XMFLOAT3 rotation{ 0, 0, 0 };
    XMFLOAT3 scale{ 1, 1, 1 };

    XMMATRIX WorldMatrix() const {
        return XMMatrixScaling(scale.x, scale.y, scale.z)
            * XMMatrixRotationRollPitchYaw(rotation.x, rotation.y, rotation.z)
            * XMMatrixTranslation(position.x, position.y, position.z);
    }
};

// Mesh and material references are stable asset identifiers, not memory addresses.
// ResourceManager owns the GPU resources. Scene destruction does not release them.
struct MeshRendererComponent {
    std::string meshId;
    std::string materialId;
    XMFLOAT3 localPivot{ 0, 0, 0 };
    bool visible = true;
    bool castShadow = true;

    XMMATRIX WorldMatrix(const TransformComponent& transform) const {
        return XMMatrixTranslation(localPivot.x, localPivot.y, localPivot.z) * transform.WorldMatrix();
    }
};

struct CameraComponent {
    float fovY = XMConvertToRadians(62.f);
    float nearZ = 0.1f;
    float farZ = 200.f;
    bool primary = true;
    bool flyMode = true;
    float yaw = 0.f;
    float pitch = 0.f;
    float moveSpeed = 6.0f;
    float lookSpeed = 0.002f;
};

// Direction is the authoritative light vector. Transform is optional metadata.
struct DirectionalLightComponent {
    XMFLOAT3 direction{ 0.48f, -0.78f, 0.38f };
    XMFLOAT3 color{ 1.0f, 0.90f, 0.72f };
    float intensity = 1.20f;
    XMFLOAT3 skyAmbient{ 0.34f, 0.44f, 0.60f };
    XMFLOAT3 groundAmbient{ 0.18f, 0.15f, 0.11f };
    bool castShadows = true;
};

struct PointLightComponent {
    XMFLOAT3 color{ 1.0f, 0.55f, 0.22f };
    float intensity = 1.6f;
    float range = 9.5f;
    bool flicker = false;
};

struct ColliderComponent {
    XMFLOAT3 halfExtent{ 0.5f, 0.5f, 0.5f };
    XMFLOAT3 offset{ 0, 0, 0 };
    bool isStatic = true;
    bool enabled = true;
    int bodyIndex = -1; // runtime physics handle, not a persistent ID
};
