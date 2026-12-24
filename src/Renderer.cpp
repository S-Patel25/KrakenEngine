#include "../include/Engine.h"
#include <stdexcept>
#include <string>
#include <wincodec.h>
#include <vector>
#include <cstring>
#include <d3d11sdklayers.h>
#include <cmath>

#pragma comment(lib, "windowscodecs.lib")

static const char* g_ShaderSource = R"hlsl(

cbuffer ConstantBuffer : register(b0)
{
    matrix worldViewProj;
    matrix world;
    matrix normalMatrix;
    matrix lightViewProj;
    float4 lightDir;
    float4 lightColor;
    float4 ambientSky;
    float4 ambientGround;
    float4 cameraPos;
    float4 fogColor;
    float4 fogParams;
    float4 material;
    float4 tint;
    float4 material2;
    float4 material3;
    float4 pointCount;
    float4 pointPos[8];
    float4 pointColor[8];
}

Texture2D    albedoTex : register(t0);
Texture2D    shadowTex : register(t1);
Texture2D    normalTex : register(t2);
SamplerState albedoSamp : register(s0);
SamplerState shadowSamp : register(s1);

struct VSIn {
    float3 pos     : POSITION;
    float3 normal  : NORMAL;
    float2 uv      : TEXCOORD;
    float4 color   : COLOR;
    float4 tangent : TANGENT;
};

struct PSIn {
    float4 pos      : SV_POSITION;
    float3 worldPos : TEXCOORD0;
    float3 normal   : NORMAL;
    float2 uv       : TEXCOORD1;
    float4 color    : COLOR;
    float4 lightPos : TEXCOORD2;
    float4 tangent  : TEXCOORD3;
};

PSIn VS(VSIn i)
{
    PSIn o;
    float4 wp = mul(float4(i.pos, 1.0f), world);
    o.worldPos = wp.xyz;
    o.pos      = mul(float4(i.pos, 1.0f), worldViewProj);
    o.normal   = mul(float4(i.normal, 0.0f), normalMatrix).xyz;
    float3x3 world3 = (float3x3)world;
    float det = determinant(world3);
    float handed = i.tangent.w * (det < 0.0f ? -1.0f : 1.0f);
    o.tangent  = float4(mul(float4(i.tangent.xyz, 0.0f), world).xyz, handed);
    o.uv       = i.uv * material.z;
    o.color    = i.color * tint;
    o.lightPos = mul(wp, lightViewProj);
    return o;
}

float3 ApplyNormalMap(PSIn i)
{
    float3 n = i.normal;
    float nLen = length(n);
    n = nLen > 1e-5f ? n / nLen : float3(0.0f, 1.0f, 0.0f);
    if (material3.y < 0.5f) return n;

    float3 t = i.tangent.xyz - n * dot(n, i.tangent.xyz);
    float tLen = length(t);
    t = tLen > 1e-5f ? t / tLen : normalize(cross(n, float3(0.0f, 1.0f, 0.0f)));
    float3 b = normalize(cross(n, t)) * i.tangent.w;
    float3 nTS = normalTex.Sample(albedoSamp, i.uv).xyz * 2.0f - 1.0f;
    nTS.xy *= material3.x;
    nTS = normalize(nTS);
    return normalize(t * nTS.x + b * nTS.y + n * nTS.z);
}

float SampleShadow(float4 lightPos, float3 n, float3 l)
{
    if (material2.y < 0.5f) return 1.0f;
    float3 proj = lightPos.xyz / lightPos.w;
    float2 uv = proj.xy * float2(0.5f, -0.5f) + 0.5f;
    if (uv.x < 0.0f || uv.x > 1.0f || uv.y < 0.0f || uv.y > 1.0f || proj.z > 1.0f)
        return 1.0f;

    float bias = max(0.0025f * (1.0f - saturate(dot(n, l))), 0.0008f);
    float shadow = 0.0f;
    float texel = 1.0f / 2048.0f;
    [unroll] for (int y = -1; y <= 1; y++) {
        [unroll] for (int x = -1; x <= 1; x++) {
            float d = shadowTex.Sample(shadowSamp, uv + float2(x, y) * texel).r;
            shadow += (proj.z - bias) <= d ? 1.0f : 0.0f;
        }
    }
    return shadow / 9.0f;
}

float4 PS(PSIn i) : SV_TARGET
{
    float4 albedo = i.color;
    if (material.w > 0.5f)
        albedo *= albedoTex.Sample(albedoSamp, i.uv);

    if (material2.x > 0.01f)
        return float4(albedo.rgb * (1.0f + material2.x * 3.5f), albedo.a);

    float3 n = ApplyNormalMap(i);
    float3 l = normalize(-lightDir.xyz);
    float3 v = normalize(cameraPos.xyz - i.worldPos);
    float3 h = normalize(l + v);

    float ndotl = saturate(dot(n, l));
    float spec  = pow(saturate(dot(n, h)), max(material.y, 1.0f)) * material.x;
    float hemi  = n.y * 0.5f + 0.5f;
    float3 ambient = lerp(ambientGround.rgb, ambientSky.rgb, hemi);
    float shadow = SampleShadow(i.lightPos, n, l);

    float3 lighting = ambient + (lightColor.rgb * lightColor.a) * (ndotl * shadow);
    float3 specCol = spec * shadow * lightColor.rgb * lightColor.a;

    int count = (int)pointCount.x;
    [loop] for (int p = 0; p < count; p++) {
        float3 toL = pointPos[p].xyz - i.worldPos;
        float dist = length(toL);
        float3 lp = toL / max(dist, 0.001f);
        float range = max(pointPos[p].w, 0.001f);
        float atten = saturate(1.0f - dist / range);
        atten *= atten;
        float ndotlp = saturate(dot(n, lp));
        float3 hp = normalize(lp + v);
        float sp = pow(saturate(dot(n, hp)), max(material.y, 1.0f)) * material.x;
        lighting += pointColor[p].rgb * pointColor[p].a * ndotlp * atten;
        specCol  += pointColor[p].rgb * pointColor[p].a * sp * atten;
    }

    float3 color = albedo.rgb * lighting + specCol;

    if (material2.z > 0.5f) {
        float distCam = length(cameraPos.xyz - i.worldPos);
        float fog = saturate((distCam - fogParams.x) / max(fogParams.y - fogParams.x, 0.001f));
        color = lerp(color, fogColor.rgb, fog);
    }
    return float4(color, albedo.a);
}

)hlsl";

static const char* g_ShadowShader = R"hlsl(
cbuffer ShadowBuffer : register(b0) { matrix lightWVP; }
float4 VS(float3 pos : POSITION) : SV_POSITION {
    return mul(float4(pos, 1.0f), lightWVP);
}
)hlsl";

static const char* g_SkyShader = R"hlsl(
cbuffer SkyBuffer : register(b0)
{
    matrix invViewProj;
    float4 sunDir;
    float4 zenith;
    float4 horizon;
    float4 cameraPos;
}
struct VSOut { float4 pos : SV_POSITION; float3 dir : TEXCOORD0; };
VSOut VS(uint id : SV_VertexID)
{
    VSOut o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.pos = float4(uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 1.0f, 1.0f);
    float4 world = mul(o.pos, invViewProj);
    o.dir = world.xyz / world.w - cameraPos.xyz;
    return o;
}
float4 PS(VSOut i) : SV_TARGET
{
    float3 dir = normalize(i.dir);
    float h = saturate(dir.y * 0.5f + 0.5f);
    float3 sky = lerp(horizon.rgb, zenith.rgb, pow(h, 0.65f));
    float3 sun = normalize(-sunDir.xyz);
    float sunDot = saturate(dot(dir, sun));
    sky += float3(1.0f, 0.86f, 0.55f) * (pow(sunDot, 350.0f) * 4.5f + pow(sunDot, 8.0f) * 0.45f);
    sky += saturate(1.0f - dir.y) * 0.08f;
    return float4(sky, 1.0f);
}
)hlsl";

static const char* g_PostShader = R"hlsl(
cbuffer PostBuffer : register(b0)
{
    float4 params;
    float4 direction;
}
Texture2D tex0 : register(t0);
Texture2D tex1 : register(t1);
SamplerState samp : register(s0);

struct VSOut { float4 pos : SV_POSITION; float2 uv : TEXCOORD0; };

VSOut VS(uint id : SV_VertexID)
{
    VSOut o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.uv = uv;
    o.pos = float4(uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    return o;
}

float4 BrightPS(VSOut i) : SV_TARGET
{
    float3 c = tex0.Sample(samp, i.uv).rgb;
    float lum = dot(c, float3(0.2126f, 0.7152f, 0.0722f));
    float knee = saturate((lum - params.x) / max(params.x, 0.001f));
    return float4(c * knee, 1.0f);
}

float4 BlurPS(VSOut i) : SV_TARGET
{
    float2 texel = direction.xy;
    float3 c = tex0.Sample(samp, i.uv).rgb * 0.227027f;
    c += tex0.Sample(samp, i.uv + texel * 1.384615f).rgb * 0.316216f;
    c += tex0.Sample(samp, i.uv - texel * 1.384615f).rgb * 0.316216f;
    c += tex0.Sample(samp, i.uv + texel * 3.230769f).rgb * 0.070270f;
    c += tex0.Sample(samp, i.uv - texel * 3.230769f).rgb * 0.070270f;
    return float4(c, 1.0f);
}

float3 ACES(float3 x)
{
    return saturate((x * (2.51f * x + 0.03f)) / (x * (2.43f * x + 0.59f) + 0.14f));
}

float4 TonemapPS(VSOut i) : SV_TARGET
{
    float3 hdr = tex0.Sample(samp, i.uv).rgb;
    float3 bloom = tex1.Sample(samp, i.uv).rgb;
    float3 color = ACES(hdr + bloom * params.y);
    return float4(color, 1.0f);
}
)hlsl";

struct ShadowCBData { XMMATRIX lightWVP; };
struct SkyCBData {
    XMMATRIX invViewProj;
    XMFLOAT4 sunDir, zenith, horizon, cameraPos;
};
struct PostCBData { XMFLOAT4 params; XMFLOAT4 direction; };

static void HR(HRESULT hr, const char* msg) {
    if (FAILED(hr)) throw std::runtime_error(std::string(msg) + " HRESULT=" + std::to_string(hr));
}

static ID3DBlob* Compile(const char* src, const char* entry, const char* target) {
    ID3DBlob* blob = nullptr;
    ID3DBlob* err = nullptr;
    HRESULT hr = D3DCompile(src, strlen(src), nullptr, nullptr, nullptr,
        entry, target, D3DCOMPILE_ENABLE_STRICTNESS, 0, &blob, &err);
    if (FAILED(hr)) {
        std::string msg = err ? (char*)err->GetBufferPointer() : "unknown";
        if (err) err->Release();
        throw std::runtime_error(std::string(entry) + " compile failed: " + msg);
    }
    if (err) err->Release();
    return blob;
}

Renderer::Renderer(HWND hwnd, int width, int height)
    : m_width(width), m_height(height), m_swapWidth(width), m_swapHeight(height)
{
    InitDevice(hwnd, width, height);
    InitTargets();
    InitShadowMap();
    InitPostProcess();
    InitShaders();
    InitDefaultStates();
    SetCamera(XMVectorSet(0, 1, -4, 0), XMVectorSet(0, 0, 0, 0), XMVectorSet(0, 1, 0, 0));
    SetProjection(XMConvertToRadians(60.f));
    UpdateLightMatrices();
}

void Renderer::ReportDebugMessages() {
    if (!m_infoQueue) return;
    UINT64 count = m_infoQueue->GetNumStoredMessages();
    for (UINT64 i = 0; i < count; i++) {
        SIZE_T len = 0;
        m_infoQueue->GetMessage(i, nullptr, &len);
        if (!len) continue;
        std::vector<char> bytes(len);
        D3D11_MESSAGE* msg = (D3D11_MESSAGE*)bytes.data();
        if (SUCCEEDED(m_infoQueue->GetMessage(i, msg, &len)) && msg->pDescription) {
            OutputDebugStringA(msg->pDescription);
            OutputDebugStringA("\n");
        }
    }
    m_infoQueue->ClearStoredMessages();
}

Renderer::~Renderer() {
    auto rel = [](auto*& p) { if (p) { p->Release(); p = nullptr; } };
    if (m_context) {
        m_context->ClearState();
        m_context->Flush();
    }
    ReportDebugMessages();
    rel(m_flatNormalSRV); rel(m_flatNormalTex);
    rel(m_whiteSRV); rel(m_whiteTex);
    rel(m_albedoSampler); rel(m_shadowSampler); rel(m_linearClamp);
    rel(m_noDepth); rel(m_postCB); rel(m_tonemapPS); rel(m_blurPS); rel(m_brightPS); rel(m_fsVS);
    for (int i = 0; i < 2; i++) { rel(m_bloomSRV[i]); rel(m_bloomRTV[i]); rel(m_bloomTex[i]); }
    rel(m_hdrSRV); rel(m_hdrRTV); rel(m_hdrTex);
    rel(m_viewportSRV); rel(m_viewportRTV); rel(m_viewportTex);
    rel(m_skyRaster); rel(m_skyDS); rel(m_skyCB); rel(m_skyPS); rel(m_skyVS);
    rel(m_shadowRasterMirrored); rel(m_shadowRaster); rel(m_shadowSRV); rel(m_shadowDSV); rel(m_shadowTex);
    rel(m_shadowCB); rel(m_shadowLayout); rel(m_shadowVS);
    rel(m_dsState); rel(m_wireRaster); rel(m_rasterStateMirrored); rel(m_rasterState); rel(m_cbuffer); rel(m_inputLayout);
    rel(m_ps); rel(m_vs);
    rel(m_depthStencil); rel(m_backRTV); rel(m_backBuffer);
    rel(m_swapChain);
    rel(m_infoQueue);
    // Release the immediate context before the live-object report. Reporting
    // while the device and context are still owned produces expected LIVE_DEVICE
    // / LIVE_CONTEXT messages that are not application leaks.
    rel(m_context);
    if (m_debugLayer && m_device) {
        ID3D11Debug* debug = nullptr;
        if (SUCCEEDED(m_device->QueryInterface(__uuidof(ID3D11Debug), (void**)&debug))) {
            OutputDebugStringA("D3D11 live-object report begin\n");
            debug->ReportLiveDeviceObjects(D3D11_RLDO_DETAIL | D3D11_RLDO_IGNORE_INTERNAL);
            OutputDebugStringA("D3D11 live-object report end\n");
            debug->Release();
        }
    }
    rel(m_device);
}

void Renderer::InitDevice(HWND hwnd, int width, int height) {
    DXGI_SWAP_CHAIN_DESC sd = {};
    sd.BufferCount = 1;
    sd.BufferDesc.Width = width;
    sd.BufferDesc.Height = height;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    D3D_FEATURE_LEVEL featureLevels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1 };
    D3D_FEATURE_LEVEL selectedLevel;

    UINT flags = 0;
#if defined(_DEBUG)
    flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
        featureLevels, 2, D3D11_SDK_VERSION, &sd,
        &m_swapChain, &m_device, &selectedLevel, &m_context
    );

#if defined(_DEBUG)
    if (FAILED(hr)) {
        flags &= ~D3D11_CREATE_DEVICE_DEBUG;
        hr = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
            featureLevels, 2, D3D11_SDK_VERSION, &sd,
            &m_swapChain, &m_device, &selectedLevel, &m_context
        );
        OutputDebugStringA("D3D11 debug layer unavailable; continuing without it.\n");
    }
    else {
        m_debugLayer = true;
        if (SUCCEEDED(m_device->QueryInterface(__uuidof(ID3D11InfoQueue), (void**)&m_infoQueue))) {
            m_infoQueue->SetBreakOnSeverity(D3D11_MESSAGE_SEVERITY_CORRUPTION, FALSE);
            m_infoQueue->SetBreakOnSeverity(D3D11_MESSAGE_SEVERITY_ERROR, FALSE);
        }
        OutputDebugStringA("D3D11 debug layer enabled.\n");
    }
#endif

    HR(hr, "D3D11CreateDeviceAndSwapChain");
}

void Renderer::CreateSwapChainTargets() {
    HR(m_swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&m_backBuffer), "GetBuffer");
    HR(m_device->CreateRenderTargetView(m_backBuffer, nullptr, &m_backRTV), "CreateBackRTV");
}

void Renderer::CreateSceneTargets() {
    D3D11_TEXTURE2D_DESC hdr = {};
    hdr.Width = m_width;
    hdr.Height = m_height;
    hdr.MipLevels = 1;
    hdr.ArraySize = 1;
    hdr.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    hdr.SampleDesc.Count = 1;
    hdr.Usage = D3D11_USAGE_DEFAULT;
    hdr.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    HR(m_device->CreateTexture2D(&hdr, nullptr, &m_hdrTex), "CreateHDR");
    HR(m_device->CreateRenderTargetView(m_hdrTex, nullptr, &m_hdrRTV), "CreateHDRRTV");
    HR(m_device->CreateShaderResourceView(m_hdrTex, nullptr, &m_hdrSRV), "CreateHDRSRV");

    D3D11_TEXTURE2D_DESC depthDesc = {};
    depthDesc.Width = m_width;
    depthDesc.Height = m_height;
    depthDesc.MipLevels = 1;
    depthDesc.ArraySize = 1;
    depthDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    depthDesc.SampleDesc.Count = 1;
    depthDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    ID3D11Texture2D* depthTex = nullptr;
    HR(m_device->CreateTexture2D(&depthDesc, nullptr, &depthTex), "CreateDepthTex");
    HRESULT dsvHr = m_device->CreateDepthStencilView(depthTex, nullptr, &m_depthStencil);
    depthTex->Release();
    HR(dsvHr, "CreateDSV");

    D3D11_VIEWPORT vp = {};
    vp.Width = (float)m_width;
    vp.Height = (float)m_height;
    vp.MaxDepth = 1.f;
    m_context->RSSetViewports(1, &vp);
    m_sceneTargetCreates++;
}

void Renderer::CreateViewportTarget() {
    ReleaseViewportTarget();
    if (m_width <= 0 || m_height <= 0) return;

    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = m_width;
    desc.Height = m_height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    HR(m_device->CreateTexture2D(&desc, nullptr, &m_viewportTex), "CreateViewportTex");
    HR(m_device->CreateRenderTargetView(m_viewportTex, nullptr, &m_viewportRTV), "CreateViewportRTV");
    HR(m_device->CreateShaderResourceView(m_viewportTex, nullptr, &m_viewportSRV), "CreateViewportSRV");
}

void Renderer::ReleaseViewportTarget() {
    auto rel = [](auto*& p) { if (p) { p->Release(); p = nullptr; } };
    rel(m_viewportSRV);
    rel(m_viewportRTV);
    rel(m_viewportTex);
}

void Renderer::InitTargets() {
    CreateSwapChainTargets();
    CreateSceneTargets();
    CreateViewportTarget();
}

void Renderer::ReleaseSwapChainTargets() {
    if (m_backRTV) { m_backRTV->Release(); m_backRTV = nullptr; }
    if (m_backBuffer) { m_backBuffer->Release(); m_backBuffer = nullptr; }
}

void Renderer::ReleaseSceneTargets() {
    auto rel = [](auto*& p) { if (p) { p->Release(); p = nullptr; } };
    for (int i = 0; i < 2; i++) {
        rel(m_bloomSRV[i]);
        rel(m_bloomRTV[i]);
        rel(m_bloomTex[i]);
    }
    rel(m_hdrSRV);
    rel(m_hdrRTV);
    rel(m_hdrTex);
    rel(m_depthStencil);
    ReleaseViewportTarget();
}

bool Renderer::Resize(int width, int height) {
    if (width <= 0 || height <= 0) {
        m_minimized = true;
        return true;
    }
    if (!m_minimized && width == m_swapWidth && height == m_swapHeight)
        return true;

    m_minimized = false;
    if (m_context) {
        m_context->OMSetRenderTargets(0, nullptr, nullptr);
        ID3D11ShaderResourceView* nulls[3] = {};
        m_context->PSSetShaderResources(0, 3, nulls);
        m_context->Flush();
    }

    ReleaseSwapChainTargets();

    HRESULT hr = m_swapChain->ResizeBuffers(0, (UINT)width, (UINT)height, DXGI_FORMAT_UNKNOWN, 0);
    if (FAILED(hr)) return false;

    m_swapWidth = width;
    m_swapHeight = height;
    CreateSwapChainTargets();
    if (!m_editorViewport)
        return ResizeViewport(width, height);
    return true;
}

bool Renderer::ResizeViewport(int width, int height) {
    if (width <= 0 || height <= 0)
        return true;
    if (width == m_width && height == m_height && m_hdrRTV && m_viewportRTV)
        return true;

    if (m_context) {
        m_context->OMSetRenderTargets(0, nullptr, nullptr);
        ID3D11ShaderResourceView* nulls[3] = {};
        m_context->PSSetShaderResources(0, 3, nulls);
        m_context->Flush();
    }

    ReleaseSceneTargets();
    m_width = width;
    m_height = height;
    CreateSceneTargets();
    CreateViewportTarget();
    InitPostProcess();
    SetProjection(m_fovY, m_nearZ, m_farZ);
    return true;
}

void Renderer::InitShadowMap() {
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = kShadowSize;
    desc.Height = kShadowSize;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R32_TYPELESS;
    desc.SampleDesc.Count = 1;
    desc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    HR(m_device->CreateTexture2D(&desc, nullptr, &m_shadowTex), "CreateShadowTex");

    D3D11_DEPTH_STENCIL_VIEW_DESC dsv = {};
    dsv.Format = DXGI_FORMAT_D32_FLOAT;
    dsv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    HR(m_device->CreateDepthStencilView(m_shadowTex, &dsv, &m_shadowDSV), "CreateShadowDSV");

    D3D11_SHADER_RESOURCE_VIEW_DESC srv = {};
    srv.Format = DXGI_FORMAT_R32_FLOAT;
    srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srv.Texture2D.MipLevels = 1;
    HR(m_device->CreateShaderResourceView(m_shadowTex, &srv, &m_shadowSRV), "CreateShadowSRV");
}

void Renderer::InitPostProcess() {
    int bw = std::max(1, m_width / 2);
    int bh = std::max(1, m_height / 2);
    for (int i = 0; i < 2; i++) {
        D3D11_TEXTURE2D_DESC d = {};
        d.Width = bw; d.Height = bh; d.MipLevels = 1; d.ArraySize = 1;
        d.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        d.SampleDesc.Count = 1;
        d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        HR(m_device->CreateTexture2D(&d, nullptr, &m_bloomTex[i]), "CreateBloom");
        HR(m_device->CreateRenderTargetView(m_bloomTex[i], nullptr, &m_bloomRTV[i]), "CreateBloomRTV");
        HR(m_device->CreateShaderResourceView(m_bloomTex[i], nullptr, &m_bloomSRV[i]), "CreateBloomSRV");
    }
}

void Renderer::InitShaders() {
    ID3DBlob* vsBlob = Compile(g_ShaderSource, "VS", "vs_5_0");
    ID3DBlob* psBlob = Compile(g_ShaderSource, "PS", "ps_5_0");
    HR(m_device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &m_vs), "CreateVS");
    HR(m_device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &m_ps), "CreatePS");

    D3D11_INPUT_ELEMENT_DESC layout[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 0,                            D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TANGENT",  0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    HR(m_device->CreateInputLayout(layout, 5, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &m_inputLayout), "CreateInputLayout");
    vsBlob->Release();
    psBlob->Release();

    D3D11_BUFFER_DESC cbd = {};
    cbd.ByteWidth = sizeof(ConstantBufferData);
    cbd.Usage = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    HR(m_device->CreateBuffer(&cbd, nullptr, &m_cbuffer), "CreateCBuffer");

    ID3DBlob* shadowVS = Compile(g_ShadowShader, "VS", "vs_5_0");
    HR(m_device->CreateVertexShader(shadowVS->GetBufferPointer(), shadowVS->GetBufferSize(), nullptr, &m_shadowVS), "CreateShadowVS");
    D3D11_INPUT_ELEMENT_DESC shadowLayout[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    HR(m_device->CreateInputLayout(shadowLayout, 1, shadowVS->GetBufferPointer(), shadowVS->GetBufferSize(), &m_shadowLayout), "CreateShadowLayout");
    shadowVS->Release();

    cbd.ByteWidth = sizeof(ShadowCBData);
    HR(m_device->CreateBuffer(&cbd, nullptr, &m_shadowCB), "CreateShadowCB");

    ID3DBlob* skyVS = Compile(g_SkyShader, "VS", "vs_5_0");
    ID3DBlob* skyPS = Compile(g_SkyShader, "PS", "ps_5_0");
    HR(m_device->CreateVertexShader(skyVS->GetBufferPointer(), skyVS->GetBufferSize(), nullptr, &m_skyVS), "CreateSkyVS");
    HR(m_device->CreatePixelShader(skyPS->GetBufferPointer(), skyPS->GetBufferSize(), nullptr, &m_skyPS), "CreateSkyPS");
    skyVS->Release(); skyPS->Release();

    cbd.ByteWidth = sizeof(SkyCBData);
    HR(m_device->CreateBuffer(&cbd, nullptr, &m_skyCB), "CreateSkyCB");

    ID3DBlob* fsVS = Compile(g_PostShader, "VS", "vs_5_0");
    ID3DBlob* bright = Compile(g_PostShader, "BrightPS", "ps_5_0");
    ID3DBlob* blur = Compile(g_PostShader, "BlurPS", "ps_5_0");
    ID3DBlob* tone = Compile(g_PostShader, "TonemapPS", "ps_5_0");
    HR(m_device->CreateVertexShader(fsVS->GetBufferPointer(), fsVS->GetBufferSize(), nullptr, &m_fsVS), "CreateFSVS");
    HR(m_device->CreatePixelShader(bright->GetBufferPointer(), bright->GetBufferSize(), nullptr, &m_brightPS), "CreateBrightPS");
    HR(m_device->CreatePixelShader(blur->GetBufferPointer(), blur->GetBufferSize(), nullptr, &m_blurPS), "CreateBlurPS");
    HR(m_device->CreatePixelShader(tone->GetBufferPointer(), tone->GetBufferSize(), nullptr, &m_tonemapPS), "CreateTonePS");
    fsVS->Release(); bright->Release(); blur->Release(); tone->Release();

    cbd.ByteWidth = sizeof(PostCBData);
    HR(m_device->CreateBuffer(&cbd, nullptr, &m_postCB), "CreatePostCB");

    uint8_t white[4] = { 255, 255, 255, 255 };
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = 1; td.Height = 1; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA srd = { white, 4, 0 };
    HR(m_device->CreateTexture2D(&td, &srd, &m_whiteTex), "CreateWhiteTex");
    HR(m_device->CreateShaderResourceView(m_whiteTex, nullptr, &m_whiteSRV), "CreateWhiteSRV");

    uint8_t flatN[4] = { 128, 128, 255, 255 };
    D3D11_SUBRESOURCE_DATA nrd = { flatN, 4, 0 };
    HR(m_device->CreateTexture2D(&td, &nrd, &m_flatNormalTex), "CreateFlatNormalTex");
    HR(m_device->CreateShaderResourceView(m_flatNormalTex, nullptr, &m_flatNormalSRV), "CreateFlatNormalSRV");
}

void Renderer::InitDefaultStates() {
    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_BACK;
    rd.FrontCounterClockwise = FALSE;
    rd.DepthClipEnable = TRUE;
    HR(m_device->CreateRasterizerState(&rd, &m_rasterState), "CreateRasterState");

    rd.FrontCounterClockwise = TRUE;
    HR(m_device->CreateRasterizerState(&rd, &m_rasterStateMirrored), "CreateRasterStateMirrored");
    rd.FrontCounterClockwise = FALSE;

    rd.FillMode = D3D11_FILL_WIREFRAME;
    rd.CullMode = D3D11_CULL_NONE;
    HR(m_device->CreateRasterizerState(&rd, &m_wireRaster), "CreateWireRaster");

    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_FRONT;
    rd.FrontCounterClockwise = FALSE;
    rd.DepthBias = 1200;
    rd.SlopeScaledDepthBias = 2.0f;
    HR(m_device->CreateRasterizerState(&rd, &m_shadowRaster), "CreateShadowRaster");

    rd.FrontCounterClockwise = TRUE;
    HR(m_device->CreateRasterizerState(&rd, &m_shadowRasterMirrored), "CreateShadowRasterMirrored");
    rd.FrontCounterClockwise = FALSE;

    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthBias = 0;
    rd.SlopeScaledDepthBias = 0.f;
    HR(m_device->CreateRasterizerState(&rd, &m_skyRaster), "CreateSkyRaster");

    D3D11_DEPTH_STENCIL_DESC dsd = {};
    dsd.DepthEnable = TRUE;
    dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    dsd.DepthFunc = D3D11_COMPARISON_LESS;
    HR(m_device->CreateDepthStencilState(&dsd, &m_dsState), "CreateDSState");

    dsd.DepthEnable = FALSE;
    dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    HR(m_device->CreateDepthStencilState(&dsd, &m_skyDS), "CreateSkyDS");
    HR(m_device->CreateDepthStencilState(&dsd, &m_noDepth), "CreateNoDepth");

    D3D11_SAMPLER_DESC samp = {};
    samp.Filter = D3D11_FILTER_ANISOTROPIC;
    samp.AddressU = samp.AddressV = samp.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    samp.MaxAnisotropy = 8;
    samp.MaxLOD = D3D11_FLOAT32_MAX;
    HR(m_device->CreateSamplerState(&samp, &m_albedoSampler), "CreateAlbedoSampler");

    samp.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    samp.AddressU = samp.AddressV = samp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    samp.MaxAnisotropy = 1;
    HR(m_device->CreateSamplerState(&samp, &m_shadowSampler), "CreateShadowSampler");

    samp.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    HR(m_device->CreateSamplerState(&samp, &m_linearClamp), "CreateLinearClamp");
}

GpuMesh Renderer::CreateMesh(const Vertex* vertices, UINT vertexCount, const UINT* indices, UINT indexCount) {
    if (!vertices || !indices || vertexCount == 0 || indexCount == 0)
        throw std::runtime_error("CreateMesh: empty mesh data");

    GpuMesh mesh;
    mesh.vertexCount = vertexCount;
    mesh.indexCount = indexCount;
    D3D11_BUFFER_DESC vbd = {};
    vbd.ByteWidth = sizeof(Vertex) * vertexCount;
    vbd.Usage = D3D11_USAGE_IMMUTABLE;
    vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA vsd = { vertices, 0, 0 };
    HR(m_device->CreateBuffer(&vbd, &vsd, mesh.vb.GetAddressOf()), "CreateVB");
    D3D11_BUFFER_DESC ibd = {};
    ibd.ByteWidth = sizeof(UINT) * indexCount;
    ibd.Usage = D3D11_USAGE_IMMUTABLE;
    ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
    D3D11_SUBRESOURCE_DATA isd = { indices, 0, 0 };
    HR(m_device->CreateBuffer(&ibd, &isd, mesh.ib.GetAddressOf()), "CreateIB");
    return mesh;
}

GpuMesh Renderer::CreateMesh(const Mesh& mesh) {
    return CreateMesh(mesh.vertices.data(), (UINT)mesh.vertices.size(),
        mesh.indices.data(), (UINT)mesh.indices.size());
}

void Renderer::ReleaseMesh(GpuMesh& mesh) {
    mesh.Reset();
}

void Renderer::UpdateLightMatrices() {
    XMVECTOR dir = XMVector3Normalize(XMLoadFloat4(&m_lightDir));
    XMVECTOR center = XMVectorSet(0.f, 2.f, 6.f, 0.f);
    XMVECTOR eye = XMVectorSubtract(center, XMVectorScale(dir, 40.f));
    XMMATRIX view = XMMatrixLookAtLH(eye, center, XMVectorSet(0, 1, 0, 0));
    XMMATRIX proj = XMMatrixOrthographicLH(56.f, 56.f, 1.f, 90.f);
    m_lightViewProj = view * proj;
}

void Renderer::ResetStats() { m_drawCalls = 0; m_triangles = 0; }

void Renderer::ClearPointLights() { m_pointLightCount = 0; }

void Renderer::AddPointLight(const XMFLOAT3& position, const XMFLOAT3& color, float intensity, float range) {
    if (m_pointLightCount >= kMaxPointLights) return;
    m_pointPos[m_pointLightCount] = { position.x, position.y, position.z, range };
    m_pointColor[m_pointLightCount] = { color.x, color.y, color.z, intensity };
    m_pointLightCount++;
}

void Renderer::BeginShadowPass() {
    if (!m_shadowsEnabled) return;
    ID3D11ShaderResourceView* nullSRV[2] = { nullptr, nullptr };
    m_context->PSSetShaderResources(0, 2, nullSRV);
    m_context->OMSetRenderTargets(0, nullptr, m_shadowDSV);
    m_context->ClearDepthStencilView(m_shadowDSV, D3D11_CLEAR_DEPTH, 1.f, 0);
    D3D11_VIEWPORT vp = {};
    vp.Width = (float)kShadowSize;
    vp.Height = (float)kShadowSize;
    vp.MaxDepth = 1.f;
    m_context->RSSetViewports(1, &vp);
    m_context->RSSetState(m_shadowRaster);
    m_context->OMSetDepthStencilState(m_dsState, 0);
    m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_context->IASetInputLayout(m_shadowLayout);
    m_context->VSSetShader(m_shadowVS, nullptr, 0);
    m_context->PSSetShader(nullptr, nullptr, 0);
    m_context->VSSetConstantBuffers(0, 1, &m_shadowCB);
}

static bool WorldIsMirrored(const XMMATRIX& world) {
    XMVECTOR det = XMMatrixDeterminant(world);
    return XMVectorGetX(det) < 0.f;
}

void Renderer::DrawShadow(const GpuMesh& mesh, const XMMATRIX& world) {
    if (!m_shadowsEnabled) return;
    m_context->RSSetState(WorldIsMirrored(world) ? m_shadowRasterMirrored : m_shadowRaster);
    UINT stride = sizeof(Vertex), offset = 0;
    ID3D11Buffer* vb = mesh.vb.Get();
    ID3D11Buffer* ib = mesh.ib.Get();
    m_context->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
    m_context->IASetIndexBuffer(ib, DXGI_FORMAT_R32_UINT, 0);
    ShadowCBData cb;
    cb.lightWVP = XMMatrixTranspose(world * m_lightViewProj);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    m_context->Map(m_shadowCB, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
    memcpy(mapped.pData, &cb, sizeof(cb));
    m_context->Unmap(m_shadowCB, 0);
    m_context->DrawIndexed(mesh.indexCount, 0, 0);
}

void Renderer::EndShadowPass() {
    D3D11_VIEWPORT vp = {};
    vp.Width = (float)m_width;
    vp.Height = (float)m_height;
    vp.MaxDepth = 1.f;
    m_context->RSSetViewports(1, &vp);
}

void Renderer::BindMainTargets() {
    m_context->OMSetRenderTargets(1, &m_hdrRTV, m_depthStencil);
}

void Renderer::BeginFrame() {
    if (m_minimized || !m_hdrRTV || !m_depthStencil) return;
    ResetStats();
    float clearColor[4] = { m_skyHorizon.x, m_skyHorizon.y, m_skyHorizon.z, 1.f };
    m_context->ClearRenderTargetView(m_hdrRTV, clearColor);
    m_context->ClearDepthStencilView(m_depthStencil, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);
    BindMainTargets();
    m_context->OMSetDepthStencilState(m_dsState, 0);
    m_context->RSSetState(m_wireframe ? m_wireRaster : m_rasterState);
    m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_context->IASetInputLayout(m_inputLayout);
    m_context->VSSetShader(m_vs, nullptr, 0);
    m_context->PSSetShader(m_ps, nullptr, 0);
    m_context->VSSetConstantBuffers(0, 1, &m_cbuffer);
    m_context->PSSetConstantBuffers(0, 1, &m_cbuffer);
    m_context->PSSetSamplers(0, 1, &m_albedoSampler);
    m_context->PSSetSamplers(1, 1, &m_shadowSampler);
    m_context->PSSetShaderResources(1, 1, &m_shadowSRV);
}

void Renderer::DrawSky() {
    if (m_wireframe) return;
    XMMATRIX inv = XMMatrixInverse(nullptr, m_view * m_projection);
    SkyCBData cb;
    cb.invViewProj = XMMatrixTranspose(inv);
    cb.sunDir = m_lightDir;
    cb.zenith = m_skyZenith;
    cb.horizon = m_skyHorizon;
    cb.cameraPos = { m_cameraPos.x, m_cameraPos.y, m_cameraPos.z, 1.f };
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    m_context->Map(m_skyCB, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
    memcpy(mapped.pData, &cb, sizeof(cb));
    m_context->Unmap(m_skyCB, 0);

    m_context->OMSetDepthStencilState(m_skyDS, 0);
    m_context->RSSetState(m_skyRaster);
    m_context->IASetInputLayout(nullptr);
    m_context->VSSetShader(m_skyVS, nullptr, 0);
    m_context->PSSetShader(m_skyPS, nullptr, 0);
    m_context->VSSetConstantBuffers(0, 1, &m_skyCB);
    m_context->PSSetConstantBuffers(0, 1, &m_skyCB);
    m_context->Draw(3, 0);

    m_context->OMSetDepthStencilState(m_dsState, 0);
    m_context->RSSetState(m_wireframe ? m_wireRaster : m_rasterState);
    m_context->IASetInputLayout(m_inputLayout);
    m_context->VSSetShader(m_vs, nullptr, 0);
    m_context->PSSetShader(m_ps, nullptr, 0);
    m_context->VSSetConstantBuffers(0, 1, &m_cbuffer);
    m_context->PSSetConstantBuffers(0, 1, &m_cbuffer);
}

void Renderer::DrawMesh(const GpuMesh& mesh, const XMMATRIX& world, const Material& material) {
    if (m_wireframe)
        m_context->RSSetState(m_wireRaster);
    else
        m_context->RSSetState(WorldIsMirrored(world) ? m_rasterStateMirrored : m_rasterState);
    UINT stride = sizeof(Vertex), offset = 0;
    ID3D11Buffer* vb = mesh.vb.Get();
    ID3D11Buffer* ib = mesh.ib.Get();
    m_context->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
    m_context->IASetIndexBuffer(ib, DXGI_FORMAT_R32_UINT, 0);
    ID3D11ShaderResourceView* srv = material.albedo ? material.albedo : m_whiteSRV;
    ID3D11ShaderResourceView* nsrv = (m_normalMapsEnabled && material.normalMap) ? material.normalMap : m_flatNormalSRV;
    m_context->PSSetShaderResources(0, 1, &srv);
    m_context->PSSetShaderResources(2, 1, &nsrv);

    ConstantBufferData cb = {};
    cb.worldViewProj = XMMatrixTranspose(world * m_view * m_projection);
    cb.world = XMMatrixTranspose(world);
    XMVECTOR det;
    XMMATRIX invWorld = XMMatrixInverse(&det, world);
    if (std::fabs(XMVectorGetX(det)) < 1e-8f)
        invWorld = XMMatrixIdentity();
    cb.normalMatrix = invWorld;
    cb.lightViewProj = XMMatrixTranspose(m_lightViewProj);
    cb.lightDir = m_lightDir;
    cb.lightColor = m_lightColor;
    cb.ambientSky = m_ambientSky;
    cb.ambientGround = m_ambientGround;
    cb.cameraPos = { m_cameraPos.x, m_cameraPos.y, m_cameraPos.z, 1.f };
    cb.fogColor = m_fogColor;
    cb.fogParams = m_fogParams;
    cb.material = { material.specular, material.shininess, material.uvScale, material.albedo ? 1.f : 0.f };
    cb.tint = material.tint;
    cb.material2 = { material.emissive, m_shadowsEnabled ? 1.f : 0.f, m_fogEnabled ? 1.f : 0.f, 0.f };
    cb.material3 = { material.normalStrength, (m_normalMapsEnabled && material.normalMap) ? 1.f : 0.f, 0.f, 0.f };
    cb.pointCount = { (float)m_pointLightCount, 0, 0, 0 };
    memcpy(cb.pointPos, m_pointPos, sizeof(m_pointPos));
    memcpy(cb.pointColor, m_pointColor, sizeof(m_pointColor));

    D3D11_MAPPED_SUBRESOURCE mapped = {};
    m_context->Map(m_cbuffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
    memcpy(mapped.pData, &cb, sizeof(cb));
    m_context->Unmap(m_cbuffer, 0);
    m_context->DrawIndexed(mesh.indexCount, 0, 0);
    m_drawCalls++;
    m_triangles += (int)mesh.indexCount / 3;
}

void Renderer::DrawFullscreen(ID3D11PixelShader* ps, ID3D11ShaderResourceView* t0, ID3D11ShaderResourceView* t1,
    ID3D11RenderTargetView* rtv, int w, int h, const XMFLOAT4& params, const XMFLOAT4& direction)
{
    ID3D11ShaderResourceView* nulls[2] = { nullptr, nullptr };
    m_context->PSSetShaderResources(0, 2, nulls);
    m_context->OMSetRenderTargets(1, &rtv, nullptr);

    D3D11_VIEWPORT vp = {};
    vp.Width = (float)w; vp.Height = (float)h; vp.MaxDepth = 1.f;
    m_context->RSSetViewports(1, &vp);

    PostCBData cb = { params, direction };
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    m_context->Map(m_postCB, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
    memcpy(mapped.pData, &cb, sizeof(cb));
    m_context->Unmap(m_postCB, 0);

    m_context->OMSetDepthStencilState(m_noDepth, 0);
    m_context->RSSetState(m_skyRaster);
    m_context->IASetInputLayout(nullptr);
    m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_context->VSSetShader(m_fsVS, nullptr, 0);
    m_context->PSSetShader(ps, nullptr, 0);
    m_context->PSSetConstantBuffers(0, 1, &m_postCB);
    m_context->PSSetSamplers(0, 1, &m_linearClamp);
    ID3D11ShaderResourceView* srvs[2] = { t0, t1 };
    m_context->PSSetShaderResources(0, 2, srvs);
    m_context->Draw(3, 0);
    m_context->PSSetShaderResources(0, 2, nulls);
}

void Renderer::EndScene() {
    int bw = std::max(1, m_width / 2);
    int bh = std::max(1, m_height / 2);

    if (m_bloomEnabled) {
        DrawFullscreen(m_brightPS, m_hdrSRV, nullptr, m_bloomRTV[0], bw, bh, { 0.85f, 0, 0, 0 }, { 0, 0, 0, 0 });
        for (int i = 0; i < 3; i++) {
            DrawFullscreen(m_blurPS, m_bloomSRV[0], nullptr, m_bloomRTV[1], bw, bh, { 0, 0, 0, 0 }, { 1.f / bw, 0, 0, 0 });
            DrawFullscreen(m_blurPS, m_bloomSRV[1], nullptr, m_bloomRTV[0], bw, bh, { 0, 0, 0, 0 }, { 0, 1.f / bh, 0, 0 });
        }
        DrawFullscreen(m_tonemapPS, m_hdrSRV, m_bloomSRV[0],
            m_editorViewport ? m_viewportRTV : m_backRTV, m_width, m_height, { 0, 0.55f, 0, 0 }, { 0, 0, 0, 0 });
    }
    else {
        DrawFullscreen(m_tonemapPS, m_hdrSRV, m_whiteSRV,
            m_editorViewport ? m_viewportRTV : m_backRTV, m_width, m_height, { 0, 0.f, 0, 0 }, { 0, 0, 0, 0 });
    }

    ID3D11ShaderResourceView* nulls[3] = {};
    m_context->PSSetShaderResources(0, 3, nulls);
    m_context->OMSetRenderTargets(0, nullptr, nullptr);
}

void Renderer::BindViewportTarget() {
    if (m_minimized || !m_viewportRTV) return;
    ID3D11ShaderResourceView* nulls[3] = {};
    m_context->PSSetShaderResources(0, 3, nulls);
    m_context->OMSetRenderTargets(1, &m_viewportRTV, nullptr);
    D3D11_VIEWPORT vp = {};
    vp.Width = (float)m_width;
    vp.Height = (float)m_height;
    vp.MaxDepth = 1.f;
    m_context->RSSetViewports(1, &vp);
}

void Renderer::BindBackbuffer() {
    if (m_minimized || !m_backRTV) return;
    ID3D11ShaderResourceView* nulls[3] = {};
    m_context->PSSetShaderResources(0, 3, nulls);
    m_context->OMSetRenderTargets(1, &m_backRTV, nullptr);
    D3D11_VIEWPORT vp = {};
    vp.Width = (float)m_swapWidth;
    vp.Height = (float)m_swapHeight;
    vp.MaxDepth = 1.f;
    m_context->RSSetViewports(1, &vp);
}

void Renderer::BeginBackbufferPass() {
    BindBackbuffer();
    if (m_minimized || !m_backRTV) return;
    float clear[4] = { 0.07f, 0.07f, 0.08f, 1.f };
    m_context->ClearRenderTargetView(m_backRTV, clear);
}

void Renderer::EndFrame() {
    if (m_minimized || !m_swapChain) return;
    m_swapChain->Present(1, 0);
}

bool Renderer::SaveScreenshot(const std::wstring& path) {
    if (!m_backBuffer || !m_device || !m_context) return false;

    ID3D11RenderTargetView* nullRTV = nullptr;
    m_context->OMSetRenderTargets(1, &nullRTV, nullptr);

    D3D11_TEXTURE2D_DESC srcDesc = {};
    m_backBuffer->GetDesc(&srcDesc);

    D3D11_TEXTURE2D_DESC stagingDesc = {};
    stagingDesc.Width = srcDesc.Width;
    stagingDesc.Height = srcDesc.Height;
    stagingDesc.MipLevels = 1;
    stagingDesc.ArraySize = 1;
    stagingDesc.Format = srcDesc.Format;
    stagingDesc.SampleDesc.Count = 1;
    stagingDesc.SampleDesc.Quality = 0;
    stagingDesc.Usage = D3D11_USAGE_STAGING;
    stagingDesc.BindFlags = 0;
    stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    stagingDesc.MiscFlags = 0;

    ID3D11Texture2D* staging = nullptr;
    if (FAILED(m_device->CreateTexture2D(&stagingDesc, nullptr, &staging)))
        return false;

    m_context->CopyResource(staging, m_backBuffer);

    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(m_context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped)) || !mapped.pData) {
        staging->Release();
        return false;
    }

    const UINT width = srcDesc.Width;
    const UINT height = srcDesc.Height;
    const UINT dstStride = width * 4;
    if (mapped.RowPitch < dstStride) {
        m_context->Unmap(staging, 0);
        staging->Release();
        return false;
    }

    std::vector<uint8_t> bgra((size_t)dstStride * height);
    for (UINT y = 0; y < height; y++) {
        const uint8_t* srcRow = (const uint8_t*)mapped.pData + (size_t)y * mapped.RowPitch;
        uint8_t* dstRow = bgra.data() + (size_t)y * dstStride;
        for (UINT x = 0; x < width; x++) {
            dstRow[x * 4 + 0] = srcRow[x * 4 + 2];
            dstRow[x * 4 + 1] = srcRow[x * 4 + 1];
            dstRow[x * 4 + 2] = srcRow[x * 4 + 0];
            dstRow[x * 4 + 3] = srcRow[x * 4 + 3];
        }
    }
    m_context->Unmap(staging, 0);
    staging->Release();

    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool uninit = SUCCEEDED(hr);

    IWICImagingFactory* factory = nullptr;
    IWICStream* stream = nullptr;
    IWICBitmapEncoder* encoder = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    bool ok = false;

    hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    if (SUCCEEDED(hr) && factory &&
        SUCCEEDED(factory->CreateStream(&stream)) && stream &&
        SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) && encoder &&
        SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache)) &&
        SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && frame &&
        SUCCEEDED(frame->Initialize(nullptr)) &&
        SUCCEEDED(frame->SetSize(width, height)))
    {
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        if (SUCCEEDED(frame->SetPixelFormat(&format)) &&
            SUCCEEDED(frame->WritePixels(height, dstStride, (UINT)bgra.size(), bgra.data())) &&
            SUCCEEDED(frame->Commit()) &&
            SUCCEEDED(encoder->Commit()))
        {
            ok = true;
        }
    }

    if (frame) frame->Release();
    if (encoder) encoder->Release();
    if (stream) stream->Release();
    if (factory) factory->Release();
    if (uninit) CoUninitialize();

    if (m_backRTV)
        m_context->OMSetRenderTargets(1, &m_backRTV, nullptr);
    return ok;
}

bool Renderer::SaveViewportScreenshot(const std::wstring& path) {
    if (!m_viewportTex || !m_device || !m_context) return false;

    ID3D11ShaderResourceView* nulls[3] = {};
    m_context->PSSetShaderResources(0, 3, nulls);
    m_context->OMSetRenderTargets(0, nullptr, nullptr);

    D3D11_TEXTURE2D_DESC srcDesc = {};
    m_viewportTex->GetDesc(&srcDesc);

    D3D11_TEXTURE2D_DESC stagingDesc = srcDesc;
    stagingDesc.Usage = D3D11_USAGE_STAGING;
    stagingDesc.BindFlags = 0;
    stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    stagingDesc.MiscFlags = 0;

    ID3D11Texture2D* staging = nullptr;
    if (FAILED(m_device->CreateTexture2D(&stagingDesc, nullptr, &staging)))
        return false;
    m_context->CopyResource(staging, m_viewportTex);

    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(m_context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) {
        staging->Release();
        return false;
    }

    UINT width = srcDesc.Width;
    UINT height = srcDesc.Height;
    UINT dstStride = width * 4;
    std::vector<uint8_t> bgra(dstStride * height);
    for (UINT y = 0; y < height; y++) {
        const uint8_t* src = (const uint8_t*)mapped.pData + y * mapped.RowPitch;
        uint8_t* dst = bgra.data() + y * dstStride;
        for (UINT x = 0; x < width; x++) {
            dst[x * 4 + 0] = src[x * 4 + 2];
            dst[x * 4 + 1] = src[x * 4 + 1];
            dst[x * 4 + 2] = src[x * 4 + 0];
            dst[x * 4 + 3] = src[x * 4 + 3];
        }
    }
    m_context->Unmap(staging, 0);
    staging->Release();

    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool uninit = SUCCEEDED(hr);
    IWICImagingFactory* factory = nullptr;
    IWICStream* stream = nullptr;
    IWICBitmapEncoder* encoder = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    bool ok = false;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->CreateStream(&stream)) &&
        SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
        SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache)) &&
        SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) &&
        SUCCEEDED(frame->Initialize(nullptr)) &&
        SUCCEEDED(frame->SetSize(width, height)))
    {
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        if (SUCCEEDED(frame->SetPixelFormat(&format)) &&
            SUCCEEDED(frame->WritePixels(height, dstStride, (UINT)bgra.size(), bgra.data())) &&
            SUCCEEDED(frame->Commit()) &&
            SUCCEEDED(encoder->Commit()))
            ok = true;
    }
    if (frame) frame->Release();
    if (encoder) encoder->Release();
    if (stream) stream->Release();
    if (factory) factory->Release();
    if (uninit) CoUninitialize();
    return ok;
}

void Renderer::SetCamera(const XMVECTOR& eye, const XMVECTOR& at, const XMVECTOR& up) {
    m_view = XMMatrixLookAtLH(eye, at, up);
    XMStoreFloat3(&m_cameraPos, eye);
}

void Renderer::SetProjection(float fovY, float nearZ, float farZ) {
    m_fovY = fovY;
    m_nearZ = nearZ;
    m_farZ = farZ;
    float aspect = (m_height > 0) ? (float)m_width / (float)m_height : 1.f;
    m_projection = XMMatrixPerspectiveFovLH(fovY, aspect, nearZ, farZ);
}

void Renderer::SetLight(const XMFLOAT3& direction, const XMFLOAT3& color,
    float intensity, const XMFLOAT3& skyAmbient, const XMFLOAT3& groundAmbient)
{
    XMVECTOR d = XMVector3Normalize(XMLoadFloat3(&direction));
    XMStoreFloat4(&m_lightDir, d);
    m_lightDir.w = 0.f;
    m_lightColor = { color.x, color.y, color.z, intensity };
    m_ambientSky = { skyAmbient.x, skyAmbient.y, skyAmbient.z, 1.f };
    m_ambientGround = { groundAmbient.x, groundAmbient.y, groundAmbient.z, 1.f };
    UpdateLightMatrices();
}

void Renderer::SetFog(const XMFLOAT3& color, float start, float end) {
    m_fogColor = { color.x, color.y, color.z, 1.f };
    m_fogParams = { start, end, 0.f, 0.f };
}

void Renderer::SetSky(const XMFLOAT3& zenith, const XMFLOAT3& horizon) {
    m_skyZenith = { zenith.x, zenith.y, zenith.z, 1.f };
    m_skyHorizon = { horizon.x, horizon.y, horizon.z, 1.f };
}
