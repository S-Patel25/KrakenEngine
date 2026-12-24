#pragma once
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <directxmath.h>
#include <wrl/client.h>
#include <string>
#include <stdexcept>
#include <vector>
#include <algorithm>
#include <cstdint>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "dxgi.lib")

using namespace DirectX;

static constexpr int kMaxPointLights = 8;

class Window {
public:
    Window(const std::wstring& title, int width, int height);
    ~Window();

    bool ProcessMessages();
    HWND GetHandle()  const { return m_hwnd; }
    int  GetWidth()   const { return m_width; }
    int  GetHeight()  const { return m_height; }
    bool IsMinimized() const { return m_minimized; }
    bool ConsumeResize();
    bool ConsumeCloseRequest();
    void CancelClose() { m_closeRequested = false; }
    void RequestQuit();
    void SetTitle(const std::wstring& title);

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    void HandleResize(int width, int height, bool minimized);

    HWND         m_hwnd = nullptr;
    HINSTANCE    m_hInst = nullptr;
    int          m_width = 0;
    int          m_height = 0;
    bool         m_minimized = false;
    bool         m_resized = false;
    bool         m_closeRequested = false;
    std::wstring m_className;
};

struct Vertex {
    XMFLOAT3 position;
    XMFLOAT3 normal;
    XMFLOAT2 uv;
    XMFLOAT4 color;
    XMFLOAT4 tangent = { 1, 0, 0, 1 }; // xyz = tangent, w = handedness
};

struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<UINT>   indices;
    void ReverseWinding();
    void ComputeTangents();
};

struct GpuMesh {
    Microsoft::WRL::ComPtr<ID3D11Buffer> vb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> ib;
    UINT vertexCount = 0;
    UINT indexCount  = 0;

    void Reset() {
        vb.Reset();
        ib.Reset();
        vertexCount = 0;
        indexCount = 0;
    }
};

struct Material {
    XMFLOAT4 tint = { 1, 1, 1, 1 };
    float    specular  = 0.18f;
    float    shininess = 32.f;
    float    uvScale   = 1.f;
    float    emissive  = 0.f;
    float    normalStrength = 1.f;
    ID3D11ShaderResourceView* albedo = nullptr;     // non-owning
    ID3D11ShaderResourceView* normalMap = nullptr;  // non-owning
};

class Texture {
public:
    Texture() = default;
    ~Texture();
    Texture(const Texture&) = delete;
    Texture& operator=(const Texture&) = delete;
    Texture(Texture&& other) noexcept;
    Texture& operator=(Texture&& other) noexcept;

    ID3D11ShaderResourceView* SRV() const { return m_srv; }

    static Texture FromPixels(ID3D11Device* device, int width, int height, const uint8_t* rgba, bool mipmaps = true);
    static Texture Load(ID3D11Device* device, const std::wstring& path);
    static Texture White(ID3D11Device* device);
    static Texture Checker(ID3D11Device* device, int size = 256);
    static Texture Grass(ID3D11Device* device, int size = 512);
    static Texture Stone(ID3D11Device* device, int size = 512);
    static Texture Brick(ID3D11Device* device, int size = 512);
    static Texture Wood(ID3D11Device* device, int size = 512);
    static Texture Metal(ID3D11Device* device, int size = 512);
    static Texture FlatNormal(ID3D11Device* device);
    static Texture GrassNormal(ID3D11Device* device, int size = 512);
    static Texture StoneNormal(ID3D11Device* device, int size = 512);
    static Texture BrickNormal(ID3D11Device* device, int size = 512);
    static Texture WoodNormal(ID3D11Device* device, int size = 512);
    static Texture MetalNormal(ID3D11Device* device, int size = 512);

private:
    void Reset();
    ID3D11Texture2D*          m_tex = nullptr;
    ID3D11ShaderResourceView* m_srv = nullptr;
};

struct ConstantBufferData {
    XMMATRIX worldViewProj;
    XMMATRIX world;
    XMMATRIX normalMatrix;
    XMMATRIX lightViewProj;
    XMFLOAT4 lightDir;
    XMFLOAT4 lightColor;
    XMFLOAT4 ambientSky;
    XMFLOAT4 ambientGround;
    XMFLOAT4 cameraPos;
    XMFLOAT4 fogColor;
    XMFLOAT4 fogParams;
    XMFLOAT4 material;
    XMFLOAT4 tint;
    XMFLOAT4 material2;
    XMFLOAT4 material3;   // x = normalStrength, y = useNormalMap
    XMFLOAT4 pointCount;
    XMFLOAT4 pointPos[kMaxPointLights];
    XMFLOAT4 pointColor[kMaxPointLights];
};

class Renderer {
public:
    Renderer(HWND hwnd, int width, int height);
    ~Renderer();

    ID3D11Device*        GetDevice()  const { return m_device; }
    ID3D11DeviceContext* GetContext() const { return m_context; }
    int Width()  const { return m_width; }
    int Height() const { return m_height; }

    GpuMesh CreateMesh(const Vertex* vertices, UINT vertexCount, const UINT* indices, UINT indexCount);
    GpuMesh CreateMesh(const Mesh& mesh);
    void    ReleaseMesh(GpuMesh& mesh);

    bool Resize(int width, int height);
    bool ResizeViewport(int width, int height);
    void SetEditorViewportEnabled(bool enabled) { m_editorViewport = enabled; }
    bool EditorViewportEnabled() const { return m_editorViewport; }
    bool IsMinimized() const { return m_minimized; }
    void BindBackbuffer();
    void BindViewportTarget();
    void BeginBackbufferPass();
    ID3D11ShaderResourceView* ViewportSRV() const { return m_viewportSRV; }
    int ViewportWidth() const { return m_width; }
    int ViewportHeight() const { return m_height; }
    int SceneTargetCreateCount() const { return m_sceneTargetCreates; }
    bool SaveViewportScreenshot(const std::wstring& path);

    void BeginShadowPass();
    void DrawShadow(const GpuMesh& mesh, const XMMATRIX& world);
    void EndShadowPass();

    void BeginFrame();
    void DrawSky();
    void DrawMesh(const GpuMesh& mesh, const XMMATRIX& world, const Material& material);
    void EndScene();
    void EndFrame();

    bool SaveScreenshot(const std::wstring& path);
    void ReportDebugMessages();

    void SetCamera(const XMVECTOR& eye, const XMVECTOR& at, const XMVECTOR& up);
    void SetProjection(float fovY, float nearZ = 0.1f, float farZ = 1000.f);

    void SetLight(const XMFLOAT3& direction, const XMFLOAT3& color = { 1, 1, 1 },
        float intensity = 1.0f,
        const XMFLOAT3& skyAmbient = { 0.35f, 0.42f, 0.55f },
        const XMFLOAT3& groundAmbient = { 0.18f, 0.16f, 0.12f });

    void SetFog(const XMFLOAT3& color, float start, float end);
    void SetSky(const XMFLOAT3& zenith, const XMFLOAT3& horizon);

    void ClearPointLights();
    void AddPointLight(const XMFLOAT3& position, const XMFLOAT3& color, float intensity, float range);

    void SetShadowsEnabled(bool enabled) { m_shadowsEnabled = enabled; }
    void SetFogEnabled(bool enabled) { m_fogEnabled = enabled; }
    void SetBloomEnabled(bool enabled) { m_bloomEnabled = enabled; }
    void SetWireframe(bool enabled) { m_wireframe = enabled; }
    void SetNormalMapsEnabled(bool enabled) { m_normalMapsEnabled = enabled; }

    bool ShadowsEnabled() const { return m_shadowsEnabled; }
    bool FogEnabled()     const { return m_fogEnabled; }
    bool BloomEnabled()   const { return m_bloomEnabled; }
    bool Wireframe()      const { return m_wireframe; }
    bool NormalMapsEnabled() const { return m_normalMapsEnabled; }

    void ResetStats();
    int  DrawCalls() const { return m_drawCalls; }
    int  Triangles() const { return m_triangles; }

private:
    void InitDevice(HWND hwnd, int width, int height);
    void InitTargets();
    void InitShaders();
    void InitDefaultStates();
    void InitShadowMap();
    void InitPostProcess();
    void ReleaseSwapChainTargets();
    void ReleaseSceneTargets();
    void CreateSwapChainTargets();
    void CreateSceneTargets();
    void CreateViewportTarget();
    void ReleaseViewportTarget();
    void UpdateLightMatrices();
    void BindMainTargets();
    void DrawFullscreen(ID3D11PixelShader* ps, ID3D11ShaderResourceView* t0, ID3D11ShaderResourceView* t1,
        ID3D11RenderTargetView* rtv, int w, int h, const XMFLOAT4& params, const XMFLOAT4& direction);

    ID3D11Device*           m_device = nullptr;
    ID3D11DeviceContext*    m_context = nullptr;
    IDXGISwapChain*         m_swapChain = nullptr;
    ID3D11RenderTargetView* m_backRTV = nullptr;
    ID3D11Texture2D*        m_backBuffer = nullptr;
    ID3D11DepthStencilView* m_depthStencil = nullptr;

    ID3D11Texture2D*          m_hdrTex = nullptr;
    ID3D11RenderTargetView*   m_hdrRTV = nullptr;
    ID3D11ShaderResourceView* m_hdrSRV = nullptr;

    ID3D11Texture2D*          m_viewportTex = nullptr;
    ID3D11RenderTargetView*   m_viewportRTV = nullptr;
    ID3D11ShaderResourceView* m_viewportSRV = nullptr;

    ID3D11Texture2D*          m_bloomTex[2] = {};
    ID3D11RenderTargetView*   m_bloomRTV[2] = {};
    ID3D11ShaderResourceView* m_bloomSRV[2] = {};

    ID3D11VertexShader*  m_vs = nullptr;
    ID3D11PixelShader*   m_ps = nullptr;
    ID3D11InputLayout*   m_inputLayout = nullptr;
    ID3D11Buffer*        m_cbuffer = nullptr;

    ID3D11VertexShader*  m_shadowVS = nullptr;
    ID3D11InputLayout*   m_shadowLayout = nullptr;
    ID3D11Buffer*        m_shadowCB = nullptr;
    ID3D11Texture2D*          m_shadowTex = nullptr;
    ID3D11DepthStencilView*   m_shadowDSV = nullptr;
    ID3D11ShaderResourceView* m_shadowSRV = nullptr;
    ID3D11SamplerState*       m_shadowSampler = nullptr;
    ID3D11RasterizerState*    m_shadowRaster = nullptr;
    ID3D11RasterizerState*    m_shadowRasterMirrored = nullptr;

    ID3D11VertexShader*  m_skyVS = nullptr;
    ID3D11PixelShader*   m_skyPS = nullptr;
    ID3D11Buffer*        m_skyCB = nullptr;
    ID3D11DepthStencilState* m_skyDS = nullptr;
    ID3D11RasterizerState*   m_skyRaster = nullptr;

    ID3D11VertexShader*  m_fsVS = nullptr;
    ID3D11PixelShader*   m_brightPS = nullptr;
    ID3D11PixelShader*   m_blurPS = nullptr;
    ID3D11PixelShader*   m_tonemapPS = nullptr;
    ID3D11Buffer*        m_postCB = nullptr;
    ID3D11SamplerState*  m_linearClamp = nullptr;
    ID3D11DepthStencilState* m_noDepth = nullptr;

    ID3D11RasterizerState*   m_rasterState = nullptr;
    ID3D11RasterizerState*   m_rasterStateMirrored = nullptr;
    ID3D11RasterizerState*   m_wireRaster = nullptr;
    ID3D11DepthStencilState* m_dsState = nullptr;
    ID3D11SamplerState*      m_albedoSampler = nullptr;
    ID3D11ShaderResourceView* m_whiteSRV = nullptr;
    ID3D11Texture2D*          m_whiteTex = nullptr;
    ID3D11ShaderResourceView* m_flatNormalSRV = nullptr;
    ID3D11Texture2D*          m_flatNormalTex = nullptr;

    XMMATRIX m_view = XMMatrixIdentity();
    XMMATRIX m_projection = XMMatrixIdentity();
    XMMATRIX m_lightViewProj = XMMatrixIdentity();
    XMFLOAT3 m_cameraPos = { 0, 0, 0 };

    XMFLOAT4 m_lightDir = { 0.5f, -1.f, 0.5f, 0.f };
    XMFLOAT4 m_lightColor = { 1.f, 1.f, 1.f, 1.f };
    XMFLOAT4 m_ambientSky = { 0.35f, 0.42f, 0.55f, 1.f };
    XMFLOAT4 m_ambientGround = { 0.18f, 0.16f, 0.12f, 1.f };
    XMFLOAT4 m_fogColor = { 0.72f, 0.78f, 0.86f, 1.f };
    XMFLOAT4 m_fogParams = { 18.f, 70.f, 0.f, 0.f };
    XMFLOAT4 m_skyZenith = { 0.22f, 0.42f, 0.78f, 1.f };
    XMFLOAT4 m_skyHorizon = { 0.78f, 0.70f, 0.58f, 1.f };

    XMFLOAT4 m_pointPos[kMaxPointLights] = {};
    XMFLOAT4 m_pointColor[kMaxPointLights] = {};
    int m_pointLightCount = 0;

    bool m_shadowsEnabled = true;
    bool m_fogEnabled = true;
    bool m_bloomEnabled = true;
    bool m_wireframe = false;
    bool m_normalMapsEnabled = true;

    int m_drawCalls = 0;
    int m_triangles = 0;
    int m_width = 0, m_height = 0;
    int m_swapWidth = 0, m_swapHeight = 0;
    bool m_minimized = false;
    bool m_editorViewport = false;
    int m_sceneTargetCreates = 0;
    bool m_debugLayer = false;
    float m_fovY = XMConvertToRadians(60.f);
    float m_nearZ = 0.1f;
    float m_farZ = 1000.f;
    ID3D11InfoQueue* m_infoQueue = nullptr;
    static constexpr UINT kShadowSize = 2048;
};

class UI {
public:
    void Init(ID3D11Device* device, ID3D11DeviceContext* context, int width, int height);
    void Resize(int width, int height);
    void Shutdown();
    void Begin();
    void Rect(float x, float y, float w, float h, XMFLOAT4 color);
    void Text(float x, float y, const std::string& text, XMFLOAT4 color, float scale = 2.f);
    void End();

private:
    struct UIVertex { XMFLOAT2 pos; XMFLOAT2 uv; XMFLOAT4 color; };

    void Flush();
    void CreateFont();

    ID3D11Device*             m_device = nullptr;
    ID3D11DeviceContext*      m_context = nullptr;
    ID3D11VertexShader*       m_vs = nullptr;
    ID3D11PixelShader*        m_ps = nullptr;
    ID3D11InputLayout*        m_layout = nullptr;
    ID3D11Buffer*             m_vb = nullptr;
    ID3D11Buffer*             m_cb = nullptr;
    ID3D11BlendState*         m_blend = nullptr;
    ID3D11DepthStencilState*  m_depth = nullptr;
    ID3D11RasterizerState*    m_raster = nullptr;
    ID3D11SamplerState*       m_sampler = nullptr;
    ID3D11Texture2D*          m_fontTex = nullptr;
    ID3D11ShaderResourceView* m_fontSRV = nullptr;
    ID3D11ShaderResourceView* m_whiteSRV = nullptr;
    ID3D11Texture2D*          m_whiteTex = nullptr;
    std::vector<UIVertex>     m_verts;
    ID3D11ShaderResourceView* m_currentSRV = nullptr;
    int m_width = 0, m_height = 0;
    static constexpr int kMaxVerts = 8192;
};

struct AABB {
    XMFLOAT3 mins;
    XMFLOAT3 maxs;
};

struct PhysicsBody {
    XMFLOAT3 position = { 0, 0, 0 };
    XMFLOAT3 velocity = { 0, 0, 0 };
    XMFLOAT3 halfExtent = { 0.5f, 0.5f, 0.5f };
    bool     isStatic = false;
    bool     onGround = false;

    AABB GetAABB() const {
        return {
            { position.x - halfExtent.x, position.y - halfExtent.y, position.z - halfExtent.z },
            { position.x + halfExtent.x, position.y + halfExtent.y, position.z + halfExtent.z }
        };
    }
};

class Physics {
public:
    float Gravity = -18.0f;
    float GroundY = 0.0f;

    int  AddBody(const PhysicsBody& body);
    PhysicsBody& GetBody(int index);
    int BodyCount() const { return (int)m_bodies.size(); }
    void Clear();
    void Step(float dt);
    void ApplyImpulse(int index, const XMFLOAT3& impulse);

private:
    void ResolveAABBCollision(PhysicsBody& a, PhysicsBody& b);
    std::vector<PhysicsBody> m_bodies;
};

class Camera {
public:
    Camera(int windowWidth, int windowHeight);

    void Update(float dt, HWND hwnd, Physics* physics = nullptr, int bodyIndex = -1);
    void SetLook(float yaw, float pitch);
    void Resize(int width, int height);
    void SetFlyMode(bool fly) { m_flyMode = fly; }

    XMMATRIX GetView()     const { return m_view; }
    XMVECTOR GetPosition() const { return m_position; }
    float    GetYaw()      const { return m_yaw; }
    float    GetPitch()    const { return m_pitch; }
    bool     FlyMode()     const { return m_flyMode; }
    void     SetPosition(XMVECTOR p) { m_position = p; UpdateView(); }

    float MoveSpeed  = 6.0f;
    float LookSpeed  = 0.002f;
    float SprintMult = 2.5f;
    float JumpForce  = 8.0f;
    float EyeHeight  = 0.8f;

private:
    void UpdateView();

    XMVECTOR m_position = XMVectorSet(0, 2, -5, 0);
    float    m_yaw = 0.f;
    float    m_pitch = 0.f;
    XMMATRIX m_view = XMMatrixIdentity();
    bool     m_flyMode = false;

    int   m_winW = 0, m_winH = 0;
    bool  m_firstMouse = true;
    POINT m_lastMouse = {};
};

#include <fstream>
#include <sstream>
#include <unordered_map>

class ObjLoader {
public:
    static Mesh Load(const std::string& filename, XMFLOAT4 color = { 1, 1, 1, 1 });
};

class Timer {
public:
    Timer();
    void  Tick();
    float DeltaTime() const { return m_deltaTime; }
    float TotalTime() const { return m_totalTime; }

private:
    LARGE_INTEGER m_frequency{};
    LARGE_INTEGER m_last{};
    float m_deltaTime = 0.f;
    float m_totalTime = 0.f;
};
