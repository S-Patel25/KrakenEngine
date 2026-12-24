#include "../include/Engine.h"

// ============================================================
//  Physics
// ============================================================

int Physics::AddBody(const PhysicsBody& body) {
    m_bodies.push_back(body);
    return (int)m_bodies.size() - 1;
}

PhysicsBody& Physics::GetBody(int index) {
    if (index < 0 || index >= (int)m_bodies.size())
        throw std::runtime_error("Physics::GetBody: invalid body index");
    return m_bodies[index];
}

void Physics::Clear() {
    m_bodies.clear();
}

void Physics::ApplyImpulse(int index, const XMFLOAT3& impulse) {
    auto& b = m_bodies[index];
    b.velocity.x += impulse.x;
    b.velocity.y += impulse.y;
    b.velocity.z += impulse.z;
}

void Physics::Step(float dt) {
    for (auto& body : m_bodies) {
        if (body.isStatic) continue;

        // Apply gravity
        body.velocity.y += Gravity * dt;

        // Integrate position
        body.position.x += body.velocity.x * dt;
        body.position.y += body.velocity.y * dt;
        body.position.z += body.velocity.z * dt;

        // Ground plane collision
        float bottom = body.position.y - body.halfExtent.y;
        if (bottom <= GroundY) {
            body.position.y = GroundY + body.halfExtent.y;
            body.velocity.y = 0.f;
            body.onGround = true;
        }
        else {
            body.onGround = false;
        }
    }

    // AABB vs AABB for all dynamic/static pairs
    for (int i = 0; i < (int)m_bodies.size(); i++) {
        for (int j = i + 1; j < (int)m_bodies.size(); j++) {
            if (m_bodies[i].isStatic && m_bodies[j].isStatic) continue;
            ResolveAABBCollision(m_bodies[i], m_bodies[j]);
        }
    }
}

void Physics::ResolveAABBCollision(PhysicsBody& a, PhysicsBody& b) {
    AABB aBox = a.GetAABB();
    AABB bBox = b.GetAABB();

    float overlapX = std::min(aBox.maxs.x, bBox.maxs.x) - std::max(aBox.mins.x, bBox.mins.x);
    float overlapY = std::min(aBox.maxs.y, bBox.maxs.y) - std::max(aBox.mins.y, bBox.mins.y);
    float overlapZ = std::min(aBox.maxs.z, bBox.maxs.z) - std::max(aBox.mins.z, bBox.mins.z);

    if (overlapX <= 0.f || overlapY <= 0.f || overlapZ <= 0.f) return;

    float minOverlap = std::min({ overlapX, overlapY, overlapZ });

    if (minOverlap == overlapY) {
        float sign = (a.position.y >= b.position.y) ? 1.f : -1.f;
        if (a.isStatic) {
            b.position.y -= sign * overlapY;
            b.velocity.y = 0.f;
            b.onGround = (b.position.y < a.position.y);
        }
        else if (b.isStatic) {
            a.position.y += sign * overlapY;
            a.velocity.y = 0.f;
            a.onGround = (a.position.y < b.position.y);
        }
        else {
            a.position.y += sign * overlapY * 0.5f;
            b.position.y -= sign * overlapY * 0.5f;
        }
    }
    else if (minOverlap == overlapX) {
        float sign = (a.position.x >= b.position.x) ? 1.f : -1.f;
        if (!a.isStatic) { a.position.x += sign * overlapX * 0.5f; a.velocity.x = 0.f; }
        if (!b.isStatic) { b.position.x -= sign * overlapX * 0.5f; b.velocity.x = 0.f; }
    }
    else {
        float sign = (a.position.z >= b.position.z) ? 1.f : -1.f;
        if (!a.isStatic) { a.position.z += sign * overlapZ * 0.5f; a.velocity.z = 0.f; }
        if (!b.isStatic) { b.position.z -= sign * overlapZ * 0.5f; b.velocity.z = 0.f; }
    }
}