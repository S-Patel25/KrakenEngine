#include "../include/Engine.h"
#include <algorithm>

// ============================================================
//  Camera
// ============================================================
Camera::Camera(int windowWidth, int windowHeight)
    : m_winW(windowWidth), m_winH(windowHeight)
{
    UpdateView();
}

void Camera::Update(float dt, HWND hwnd, Physics* physics, int bodyIndex) {

    // ---- Mouse look ------------------------------------------------
    if (GetAsyncKeyState(VK_RBUTTON) & 0x8000) {
        ShowCursor(FALSE);

        POINT center = { m_winW / 2, m_winH / 2 };
        ClientToScreen(hwnd, &center);

        POINT cursor;
        GetCursorPos(&cursor);

        if (!m_firstMouse) {
            float dx = (float)(cursor.x - center.x);
            float dy = (float)(cursor.y - center.y);
            m_yaw += dx * LookSpeed;
            m_pitch += dy * LookSpeed;

            const float maxPitch = XMConvertToRadians(89.f);
            m_pitch = std::clamp(m_pitch, -maxPitch, maxPitch);
        }

        SetCursorPos(center.x, center.y);
        m_firstMouse = false;
    }
    else {
        ShowCursor(TRUE);
        m_firstMouse = true;
    }

    // ---- Movement --------------------------------------------------
    XMVECTOR forwardFlat = XMVectorSet(sinf(m_yaw), 0, cosf(m_yaw), 0);
    XMVECTOR right = XMVectorSet(cosf(m_yaw), 0, -sinf(m_yaw), 0);
    XMMATRIX rot = XMMatrixRotationRollPitchYaw(m_pitch, m_yaw, 0.f);
    XMVECTOR forwardFly = XMVector3TransformCoord(XMVectorSet(0, 0, 1, 0), rot);

    float speed = MoveSpeed;
    if (GetAsyncKeyState(VK_SHIFT) & 0x8000) speed *= SprintMult;

    if (m_flyMode || !(physics && bodyIndex >= 0)) {
        float move = speed * dt;
        XMVECTOR up = XMVectorSet(0, 1, 0, 0);
        XMVECTOR forward = m_flyMode ? forwardFly : forwardFlat;
        if (GetAsyncKeyState('W') & 0x8000) m_position = XMVectorAdd(m_position, XMVectorScale(forward, move));
        if (GetAsyncKeyState('S') & 0x8000) m_position = XMVectorAdd(m_position, XMVectorScale(forward, -move));
        if (GetAsyncKeyState('D') & 0x8000) m_position = XMVectorAdd(m_position, XMVectorScale(right, move));
        if (GetAsyncKeyState('A') & 0x8000) m_position = XMVectorAdd(m_position, XMVectorScale(right, -move));
        if (GetAsyncKeyState('E') & 0x8000) m_position = XMVectorAdd(m_position, XMVectorScale(up, move));
        if (GetAsyncKeyState('Q') & 0x8000) m_position = XMVectorAdd(m_position, XMVectorScale(up, -move));
    }
    else if (physics && bodyIndex >= 0) {
        XMVECTOR forward = forwardFlat;
        // ---- Physics-driven mode -----------------------------------
        PhysicsBody& body = physics->GetBody(bodyIndex);

        XMFLOAT3 vel = body.velocity;
        vel.x = 0.f;
        vel.z = 0.f;

        XMFLOAT3 fwd = { XMVectorGetX(forward), 0, XMVectorGetZ(forward) };
        XMFLOAT3 rgt = { XMVectorGetX(right),   0, XMVectorGetZ(right) };

        if (GetAsyncKeyState('W') & 0x8000) { vel.x += fwd.x * speed; vel.z += fwd.z * speed; }
        if (GetAsyncKeyState('S') & 0x8000) { vel.x -= fwd.x * speed; vel.z -= fwd.z * speed; }
        if (GetAsyncKeyState('D') & 0x8000) { vel.x += rgt.x * speed; vel.z += rgt.z * speed; }
        if (GetAsyncKeyState('A') & 0x8000) { vel.x -= rgt.x * speed; vel.z -= rgt.z * speed; }

        // Jump — only when on ground
        static bool spaceWasUp = true;
        bool spaceDown = (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0;
        if (spaceDown && spaceWasUp && body.onGround) {
            vel.y = JumpForce;
            body.onGround = false;
        }
        spaceWasUp = !spaceDown;

        body.velocity = vel;

        // Snap camera to body position + eye height
        m_position = XMVectorSet(
            body.position.x,
            body.position.y + body.halfExtent.y + EyeHeight,
            body.position.z,
            0
        );
    }

    UpdateView();
}

void Camera::Resize(int width, int height) {
    if (width > 0) m_winW = width;
    if (height > 0) m_winH = height;
}

void Camera::SetLook(float yaw, float pitch) {
    m_yaw = yaw;
    m_pitch = pitch;
    UpdateView();
}

void Camera::UpdateView() {
    XMMATRIX rot = XMMatrixRotationRollPitchYaw(m_pitch, m_yaw, 0.f);
    XMVECTOR forward = XMVector3TransformCoord(XMVectorSet(0, 0, 1, 0), rot);
    XMVECTOR up = XMVector3TransformCoord(XMVectorSet(0, 1, 0, 0), rot);
    XMVECTOR target = XMVectorAdd(m_position, forward);
    m_view = XMMatrixLookAtLH(m_position, target, up);
}