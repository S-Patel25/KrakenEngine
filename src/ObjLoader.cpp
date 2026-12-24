#include "../include/Engine.h"

static bool ParseFaceVert(const std::string& vert, int& p, int& vt, int& n) {
    p = vt = n = 0;
    size_t a = vert.find('/');
    if (a == std::string::npos) {
        p = std::stoi(vert);
        return true;
    }
    p = std::stoi(vert.substr(0, a));
    size_t b = vert.find('/', a + 1);
    if (b == std::string::npos) {
        if (a + 1 < vert.size()) vt = std::stoi(vert.substr(a + 1));
        return true;
    }
    if (b > a + 1) vt = std::stoi(vert.substr(a + 1, b - a - 1));
    if (b + 1 < vert.size()) n = std::stoi(vert.substr(b + 1));
    return true;
}

Mesh ObjLoader::Load(const std::string& filename, XMFLOAT4 color)
{
    std::ifstream file(filename);
    if (!file.is_open())
        throw std::runtime_error("ObjLoader: cannot open file: " + filename);

    std::vector<XMFLOAT3> positions;
    std::vector<XMFLOAT2> uvs;
    std::vector<XMFLOAT3> normals;

    struct FaceVert { int p, t, n; };
    std::vector<std::vector<FaceVert>> faces;

    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') continue;

        std::istringstream ss(line);
        std::string token;
        ss >> token;

        if (token == "v") {
            float x, y, z;
            ss >> x >> y >> z;
            positions.push_back({ x, y, z });
        }
        else if (token == "vt") {
            float u, v;
            ss >> u >> v;
            uvs.push_back({ u, 1.f - v });
        }
        else if (token == "vn") {
            float x, y, z;
            ss >> x >> y >> z;
            normals.push_back({ x, y, z });
        }
        else if (token == "f") {
            std::vector<FaceVert> face;
            std::string vert;
            while (ss >> vert) {
                int p = 0, t = 0, n = 0;
                ParseFaceVert(vert, p, t, n);
                face.push_back({ p - 1, t - 1, n - 1 });
            }
            faces.push_back(face);
        }
    }

    bool hasNormals = !normals.empty();
    bool hasUVs = !uvs.empty();
    Mesh mesh;
    std::unordered_map<std::string, UINT> vertexMap;

    auto addVert = [&](int pi, int ti, int ni, XMFLOAT3 flatNormal) -> UINT {
        std::string key = std::to_string(pi) + "/" + std::to_string(ti) + "/" + std::to_string(ni);
        auto it = vertexMap.find(key);
        if (it != vertexMap.end()) return it->second;

        if (pi < 0 || pi >= (int)positions.size())
            throw std::runtime_error("ObjLoader: position index out of range");

        Vertex v;
        v.position = positions[pi];
        v.normal = (hasNormals && ni >= 0 && ni < (int)normals.size()) ? normals[ni] : flatNormal;
        if (hasUVs && ti >= 0 && ti < (int)uvs.size())
            v.uv = uvs[ti];
        else
            v.uv = { v.position.x * 0.15f, v.position.z * 0.15f };
        v.color = color;

        UINT idx = (UINT)mesh.vertices.size();
        mesh.vertices.push_back(v);
        vertexMap[key] = idx;
        return idx;
    };

    for (auto& face : faces) {
        XMFLOAT3 flatNormal = { 0, 1, 0 };
        if (!hasNormals && face.size() >= 3) {
            XMVECTOR a = XMLoadFloat3(&positions[face[0].p]);
            XMVECTOR b = XMLoadFloat3(&positions[face[1].p]);
            XMVECTOR c = XMLoadFloat3(&positions[face[2].p]);
            XMVECTOR n = XMVector3Normalize(XMVector3Cross(b - a, c - a));
            XMStoreFloat3(&flatNormal, n);
        }

        for (size_t i = 1; i + 1 < face.size(); i++) {
            mesh.indices.push_back(addVert(face[0].p, face[0].t, face[0].n, flatNormal));
            mesh.indices.push_back(addVert(face[i].p, face[i].t, face[i].n, flatNormal));
            mesh.indices.push_back(addVert(face[i + 1].p, face[i + 1].t, face[i + 1].n, flatNormal));
        }
    }

    if (mesh.vertices.empty())
        throw std::runtime_error("ObjLoader: no geometry found in " + filename);

    // Keep DirectX clockwise-front meshes unchanged. If authored normals show
    // the opposite winding, reverse indices only.
    if (hasNormals) {
        int agree = 0, disagree = 0;
        for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
            const Vertex& v0 = mesh.vertices[mesh.indices[i]];
            const Vertex& v1 = mesh.vertices[mesh.indices[i + 1]];
            const Vertex& v2 = mesh.vertices[mesh.indices[i + 2]];
            XMVECTOR p0 = XMLoadFloat3(&v0.position);
            XMVECTOR p1 = XMLoadFloat3(&v1.position);
            XMVECTOR p2 = XMLoadFloat3(&v2.position);
            XMVECTOR geometric = XMVector3Cross(p1 - p0, p2 - p0);
            XMVECTOR shading = XMLoadFloat3(&v0.normal) + XMLoadFloat3(&v1.normal) + XMLoadFloat3(&v2.normal);
            float d = XMVectorGetX(XMVector3Dot(geometric, shading));
            if (d > 0.f) agree++;
            else if (d < 0.f) disagree++;
        }
        if (disagree > agree)
            mesh.ReverseWinding();
    }

    mesh.ComputeTangents();
    return mesh;
}
