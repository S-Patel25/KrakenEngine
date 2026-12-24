#include "../include/Engine.h"
#include <algorithm>
#include <cmath>

void Mesh::ReverseWinding() {
    for (size_t i = 0; i + 2 < indices.size(); i += 3)
        std::swap(indices[i + 1], indices[i + 2]);
}

void Mesh::ComputeTangents() {
    if (vertices.empty() || indices.size() < 3) return;

    std::vector<XMFLOAT3> tan1(vertices.size(), { 0, 0, 0 });
    std::vector<XMFLOAT3> tan2(vertices.size(), { 0, 0, 0 });

    for (size_t i = 0; i + 2 < indices.size(); i += 3) {
        UINT i0 = indices[i], i1 = indices[i + 1], i2 = indices[i + 2];
        if (i0 >= vertices.size() || i1 >= vertices.size() || i2 >= vertices.size())
            continue;

        const Vertex& v0 = vertices[i0];
        const Vertex& v1 = vertices[i1];
        const Vertex& v2 = vertices[i2];

        XMFLOAT3 e1 = { v1.position.x - v0.position.x, v1.position.y - v0.position.y, v1.position.z - v0.position.z };
        XMFLOAT3 e2 = { v2.position.x - v0.position.x, v2.position.y - v0.position.y, v2.position.z - v0.position.z };
        float du1 = v1.uv.x - v0.uv.x, dv1 = v1.uv.y - v0.uv.y;
        float du2 = v2.uv.x - v0.uv.x, dv2 = v2.uv.y - v0.uv.y;
        float det = du1 * dv2 - du2 * dv1;
        if (std::fabs(det) < 1e-8f) continue;

        float r = 1.f / det;
        XMFLOAT3 sdir = {
            (e1.x * dv2 - e2.x * dv1) * r,
            (e1.y * dv2 - e2.y * dv1) * r,
            (e1.z * dv2 - e2.z * dv1) * r
        };
        XMFLOAT3 tdir = {
            (e2.x * du1 - e1.x * du2) * r,
            (e2.y * du1 - e1.y * du2) * r,
            (e2.z * du1 - e1.z * du2) * r
        };

        tan1[i0] = { tan1[i0].x + sdir.x, tan1[i0].y + sdir.y, tan1[i0].z + sdir.z };
        tan1[i1] = { tan1[i1].x + sdir.x, tan1[i1].y + sdir.y, tan1[i1].z + sdir.z };
        tan1[i2] = { tan1[i2].x + sdir.x, tan1[i2].y + sdir.y, tan1[i2].z + sdir.z };
        tan2[i0] = { tan2[i0].x + tdir.x, tan2[i0].y + tdir.y, tan2[i0].z + tdir.z };
        tan2[i1] = { tan2[i1].x + tdir.x, tan2[i1].y + tdir.y, tan2[i1].z + tdir.z };
        tan2[i2] = { tan2[i2].x + tdir.x, tan2[i2].y + tdir.y, tan2[i2].z + tdir.z };
    }

    for (size_t i = 0; i < vertices.size(); i++) {
        XMVECTOR n = XMVector3Normalize(XMLoadFloat3(&vertices[i].normal));
        XMVECTOR t = XMLoadFloat3(&tan1[i]);
        if (XMVectorGetX(XMVector3LengthSq(t)) < 1e-10f) {
            XMVECTOR axis = (std::fabs(XMVectorGetY(n)) < 0.999f) ? XMVectorSet(0, 1, 0, 0) : XMVectorSet(1, 0, 0, 0);
            t = XMVector3Normalize(XMVector3Cross(axis, n));
            XMStoreFloat4(&vertices[i].tangent, XMVectorSetW(t, 1.f));
            continue;
        }

        t = XMVector3Normalize(XMVectorSubtract(t, XMVectorScale(n, XMVectorGetX(XMVector3Dot(n, t)))));
        XMVECTOR b = XMVector3Cross(n, t);
        float handed = (XMVectorGetX(XMVector3Dot(b, XMLoadFloat3(&tan2[i]))) < 0.f) ? -1.f : 1.f;
        XMStoreFloat4(&vertices[i].tangent, XMVectorSetW(t, handed));
    }
}
