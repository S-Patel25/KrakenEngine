#include "../include/Engine.h"
#include <cstring>

static const char* g_UIShader = R"hlsl(
cbuffer UIBuffer : register(b0) { matrix proj; }
Texture2D tex : register(t0);
SamplerState samp : register(s0);
struct VSIn { float2 pos : POSITION; float2 uv : TEXCOORD; float4 color : COLOR; };
struct PSIn { float4 pos : SV_POSITION; float2 uv : TEXCOORD; float4 color : COLOR; };
PSIn VS(VSIn i) {
    PSIn o;
    o.pos = mul(float4(i.pos, 0, 1), proj);
    o.uv = i.uv;
    o.color = i.color;
    return o;
}
float4 PS(PSIn i) : SV_TARGET {
    float4 t = tex.Sample(samp, i.uv);
    return t * i.color;
}
)hlsl";

// 5x7 glyphs for ASCII 32..90, packed as 7 rows of 5 bits.
static const uint8_t kGlyphs[][7] = {
    {0,0,0,0,0,0,0},             // space
    {4,4,4,4,0,4,0},             // !
    {10,10,0,0,0,0,0},           // "
    {10,31,10,31,10,0,0},        // #
    {4,15,20,14,5,30,4},         // $
    {17,18,4,8,19,0,0},          // %
    {8,20,8,21,18,13,0},         // &
    {4,4,0,0,0,0,0},             // '
    {2,4,8,8,8,4,2},             // (
    {8,4,2,2,2,4,8},             // )
    {0,10,4,31,4,10,0},          // *
    {0,4,4,31,4,4,0},            // +
    {0,0,0,0,4,4,8},             // ,
    {0,0,0,31,0,0,0},            // -
    {0,0,0,0,0,4,0},             // .
    {1,2,4,8,16,0,0},            // /
    {14,17,19,21,25,14,0},       // 0
    {4,12,4,4,4,14,0},           // 1
    {14,17,1,6,8,31,0},          // 2
    {14,17,6,1,17,14,0},         // 3
    {2,6,10,18,31,2,0},          // 4
    {31,16,30,1,17,14,0},        // 5
    {6,8,30,17,17,14,0},         // 6
    {31,1,2,4,8,8,0},            // 7
    {14,17,14,17,17,14,0},       // 8
    {14,17,17,15,1,12,0},        // 9
    {0,4,0,0,4,0,0},             // :
    {0,4,0,0,4,4,8},             // ;
    {2,4,8,4,2,0,0},             // <
    {0,0,31,0,31,0,0},           // =
    {8,4,2,4,8,0,0},             // >
    {14,17,2,4,0,4,0},           // ?
    {14,17,23,21,23,16,14},      // @
    {14,17,17,31,17,17,0},       // A
    {30,17,30,17,17,30,0},       // B
    {14,17,16,16,17,14,0},       // C
    {30,17,17,17,17,30,0},       // D
    {31,16,30,16,16,31,0},       // E
    {31,16,30,16,16,16,0},       // F
    {14,17,16,23,17,14,0},       // G
    {17,17,31,17,17,17,0},       // H
    {14,4,4,4,4,14,0},           // I
    {1,1,1,1,17,14,0},           // J
    {17,18,28,18,17,17,0},       // K
    {16,16,16,16,16,31,0},       // L
    {17,27,21,17,17,17,0},       // M
    {17,25,21,19,17,17,0},       // N
    {14,17,17,17,17,14,0},       // O
    {30,17,17,30,16,16,0},       // P
    {14,17,17,21,18,13,0},       // Q
    {30,17,17,30,18,17,0},       // R
    {15,16,14,1,1,30,0},         // S
    {31,4,4,4,4,4,0},            // T
    {17,17,17,17,17,14,0},       // U
    {17,17,17,17,10,4,0},        // V
    {17,17,17,21,21,10,0},       // W
    {17,10,4,4,10,17,0},         // X
    {17,10,4,4,4,4,0},           // Y
    {31,2,4,8,16,31,0},          // Z
};

static ID3DBlob* CompileUI(const char* src, const char* entry, const char* target) {
    ID3DBlob* blob = nullptr;
    ID3DBlob* err = nullptr;
    HRESULT hr = D3DCompile(src, strlen(src), nullptr, nullptr, nullptr, entry, target, 0, 0, &blob, &err);
    if (FAILED(hr)) {
        std::string msg = err ? (char*)err->GetBufferPointer() : "ui shader";
        if (err) err->Release();
        throw std::runtime_error(msg);
    }
    if (err) err->Release();
    return blob;
}

static void UIHR(HRESULT hr, const char* msg) {
    if (FAILED(hr)) throw std::runtime_error(msg);
}

void UI::Init(ID3D11Device* device, ID3D11DeviceContext* context, int width, int height) {
    m_device = device;
    m_context = context;
    m_width = width;
    m_height = height;

    ID3DBlob* vs = CompileUI(g_UIShader, "VS", "vs_5_0");
    ID3DBlob* ps = CompileUI(g_UIShader, "PS", "ps_5_0");
    UIHR(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &m_vs), "UI CreateVS failed");
    UIHR(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &m_ps), "UI CreatePS failed");

    D3D11_INPUT_ELEMENT_DESC layout[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    HRESULT layoutHr = device->CreateInputLayout(layout, 3, vs->GetBufferPointer(), vs->GetBufferSize(), &m_layout);
    vs->Release(); ps->Release();
    UIHR(layoutHr, "UI CreateInputLayout failed");

    D3D11_BUFFER_DESC vbd = {};
    vbd.ByteWidth = sizeof(UIVertex) * kMaxVerts;
    vbd.Usage = D3D11_USAGE_DYNAMIC;
    vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    UIHR(device->CreateBuffer(&vbd, nullptr, &m_vb), "UI CreateVB failed");

    D3D11_BUFFER_DESC cbd = {};
    cbd.ByteWidth = 64;
    cbd.Usage = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    UIHR(device->CreateBuffer(&cbd, nullptr, &m_cb), "UI CreateCB failed");

    D3D11_BLEND_DESC bd = {};
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    UIHR(device->CreateBlendState(&bd, &m_blend), "UI CreateBlend failed");

    D3D11_DEPTH_STENCIL_DESC dd = {};
    dd.DepthEnable = FALSE;
    UIHR(device->CreateDepthStencilState(&dd, &m_depth), "UI CreateDepth failed");

    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    UIHR(device->CreateRasterizerState(&rd, &m_raster), "UI CreateRaster failed");

    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    UIHR(device->CreateSamplerState(&sd, &m_sampler), "UI CreateSampler failed");

    uint8_t white[4] = { 255, 255, 255, 255 };
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = 1; td.Height = 1; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA srd = { white, 4, 0 };
    UIHR(device->CreateTexture2D(&td, &srd, &m_whiteTex), "UI CreateWhiteTex failed");
    UIHR(device->CreateShaderResourceView(m_whiteTex, nullptr, &m_whiteSRV), "UI CreateWhiteSRV failed");

    CreateFont();
}

void UI::CreateFont() {
    const int gw = 6, gh = 8, cols = 16, rows = 6;
    const int tw = cols * gw, th = rows * gh;
    std::vector<uint8_t> px((size_t)tw * th * 4, 0);

    auto plot = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= tw || y >= th) return;
        int i = (y * tw + x) * 4;
        px[i] = px[i + 1] = px[i + 2] = px[i + 3] = 255;
    };

    for (int c = 32; c <= 90; c++) {
        int gi = c - 32;
        int cx = (gi % cols) * gw;
        int cy = (gi / cols) * gh;
        const uint8_t* g = kGlyphs[gi];
        for (int row = 0; row < 7; row++) {
            for (int col = 0; col < 5; col++) {
                if (g[row] & (1 << (4 - col)))
                    plot(cx + col, cy + row);
            }
        }
    }

    D3D11_TEXTURE2D_DESC td = {};
    td.Width = tw; td.Height = th; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA srd = { px.data(), (UINT)tw * 4, 0 };
    UIHR(m_device->CreateTexture2D(&td, &srd, &m_fontTex), "UI CreateFontTex failed");
    UIHR(m_device->CreateShaderResourceView(m_fontTex, nullptr, &m_fontSRV), "UI CreateFontSRV failed");
}

void UI::Resize(int width, int height) {
    if (width > 0) m_width = width;
    if (height > 0) m_height = height;
}

void UI::Shutdown() {
    auto rel = [](auto*& p) { if (p) { p->Release(); p = nullptr; } };
    rel(m_fontSRV); rel(m_fontTex); rel(m_whiteSRV); rel(m_whiteTex);
    rel(m_sampler); rel(m_raster); rel(m_depth); rel(m_blend);
    rel(m_cb); rel(m_vb); rel(m_layout); rel(m_ps); rel(m_vs);
}

void UI::Begin() {
    m_verts.clear();
    m_currentSRV = m_whiteSRV;
}

void UI::Flush() {
    if (m_verts.empty()) return;
    if ((int)m_verts.size() > kMaxVerts) m_verts.resize(kMaxVerts);

    D3D11_MAPPED_SUBRESOURCE mapped = {};
    m_context->Map(m_vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
    memcpy(mapped.pData, m_verts.data(), m_verts.size() * sizeof(UIVertex));
    m_context->Unmap(m_vb, 0);

    UINT stride = sizeof(UIVertex), offset = 0;
    m_context->IASetVertexBuffers(0, 1, &m_vb, &stride, &offset);
    m_context->IASetInputLayout(m_layout);
    m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_context->VSSetShader(m_vs, nullptr, 0);
    m_context->PSSetShader(m_ps, nullptr, 0);
    m_context->VSSetConstantBuffers(0, 1, &m_cb);
    m_context->PSSetShaderResources(0, 1, &m_currentSRV);
    m_context->PSSetSamplers(0, 1, &m_sampler);
    m_context->OMSetBlendState(m_blend, nullptr, 0xffffffff);
    m_context->OMSetDepthStencilState(m_depth, 0);
    m_context->RSSetState(m_raster);
    m_context->Draw((UINT)m_verts.size(), 0);
    m_verts.clear();
}

void UI::Rect(float x, float y, float w, float h, XMFLOAT4 color) {
    if (m_currentSRV != m_whiteSRV) { Flush(); m_currentSRV = m_whiteSRV; }
    UIVertex v[6] = {
        {{x, y}, {0, 0}, color}, {{x + w, y}, {1, 0}, color}, {{x + w, y + h}, {1, 1}, color},
        {{x, y}, {0, 0}, color}, {{x + w, y + h}, {1, 1}, color}, {{x, y + h}, {0, 1}, color},
    };
    m_verts.insert(m_verts.end(), v, v + 6);
}

void UI::Text(float x, float y, const std::string& text, XMFLOAT4 color, float scale) {
    if (m_currentSRV != m_fontSRV) { Flush(); m_currentSRV = m_fontSRV; }
    const float gw = 6.f, gh = 8.f, tw = 96.f, th = 48.f;
    float cx = x;
    for (char ch : text) {
        unsigned char c = (unsigned char)ch;
        if (c >= 'a' && c <= 'z') c = (unsigned char)(c - 32);
        if (c < 32 || c > 90) c = 32;
        int gi = c - 32;
        float u0 = ((gi % 16) * gw) / tw;
        float v0 = ((gi / 16) * gh) / th;
        float u1 = u0 + 5.f / tw;
        float v1 = v0 + 7.f / th;
        float w = 6.f * scale, h = 8.f * scale;
        UIVertex v[6] = {
            {{cx, y}, {u0, v0}, color}, {{cx + w, y}, {u1, v0}, color}, {{cx + w, y + h}, {u1, v1}, color},
            {{cx, y}, {u0, v0}, color}, {{cx + w, y + h}, {u1, v1}, color}, {{cx, y + h}, {u0, v1}, color},
        };
        m_verts.insert(m_verts.end(), v, v + 6);
        cx += w;
    }
}

void UI::End() {
    XMMATRIX proj = XMMatrixTranspose(XMMatrixOrthographicOffCenterLH(0.f, (float)m_width, (float)m_height, 0.f, 0.f, 1.f));
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    m_context->Map(m_cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
    memcpy(mapped.pData, &proj, sizeof(proj));
    m_context->Unmap(m_cb, 0);

    ID3D11RenderTargetView* rtv = nullptr;
    // backbuffer is already the current target after tonemap; re-bind via OMGet? safer to leave as-is
    Flush();
    m_context->OMSetBlendState(nullptr, nullptr, 0xffffffff);
    (void)rtv;
}
