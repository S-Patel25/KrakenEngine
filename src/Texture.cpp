#include "../include/Engine.h"
#include <wincodec.h>
#include <cmath>
#include <vector>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

static float Hash21(int x, int y) {
    int n = x * 374761393 + y * 668265263;
    n = (n ^ (n >> 13)) * 1274126177;
    return (float)(n & 0x7fffffff) / 2147483647.f;
}

static float SmoothNoise(float x, float y) {
    int x0 = (int)std::floor(x);
    int y0 = (int)std::floor(y);
    float fx = x - (float)x0;
    float fy = y - (float)y0;
    fx = fx * fx * (3.f - 2.f * fx);
    fy = fy * fy * (3.f - 2.f * fy);
    float a = Hash21(x0, y0);
    float b = Hash21(x0 + 1, y0);
    float c = Hash21(x0, y0 + 1);
    float d = Hash21(x0 + 1, y0 + 1);
    float ab = a + (b - a) * fx;
    float cd = c + (d - c) * fx;
    return ab + (cd - ab) * fy;
}

static float FBM(float x, float y, int octaves = 5) {
    float sum = 0.f, amp = 0.5f, freq = 1.f, norm = 0.f;
    for (int i = 0; i < octaves; i++) {
        sum += SmoothNoise(x * freq, y * freq) * amp;
        norm += amp;
        amp *= 0.5f;
        freq *= 2.f;
    }
    return sum / norm;
}

static uint8_t ToByte(float v) {
    v = std::clamp(v, 0.f, 1.f);
    return (uint8_t)(v * 255.f + 0.5f);
}

static void Put(std::vector<uint8_t>& px, int size, int x, int y, float r, float g, float b) {
    int i = (y * size + x) * 4;
    px[i + 0] = ToByte(r);
    px[i + 1] = ToByte(g);
    px[i + 2] = ToByte(b);
    px[i + 3] = 255;
}

Texture::~Texture() { Reset(); }

Texture::Texture(Texture&& other) noexcept
    : m_tex(other.m_tex), m_srv(other.m_srv)
{
    other.m_tex = nullptr;
    other.m_srv = nullptr;
}

Texture& Texture::operator=(Texture&& other) noexcept {
    if (this != &other) {
        Reset();
        m_tex = other.m_tex;
        m_srv = other.m_srv;
        other.m_tex = nullptr;
        other.m_srv = nullptr;
    }
    return *this;
}

void Texture::Reset() {
    if (m_srv) { m_srv->Release(); m_srv = nullptr; }
    if (m_tex) { m_tex->Release(); m_tex = nullptr; }
}

Texture Texture::FromPixels(ID3D11Device* device, int width, int height, const uint8_t* rgba, bool mipmaps) {
    Texture out;

    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = (UINT)width;
    desc.Height = (UINT)height;
    desc.MipLevels = mipmaps ? 0 : 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | (mipmaps ? D3D11_BIND_RENDER_TARGET : 0);
    desc.MiscFlags = mipmaps ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0;

    if (mipmaps) {
        if (FAILED(device->CreateTexture2D(&desc, nullptr, &out.m_tex)))
            throw std::runtime_error("Texture::FromPixels CreateTexture2D failed");

        ID3D11DeviceContext* ctx = nullptr;
        device->GetImmediateContext(&ctx);
        ctx->UpdateSubresource(out.m_tex, 0, nullptr, rgba, width * 4, 0);

        D3D11_SHADER_RESOURCE_VIEW_DESC srv = {};
        srv.Format = desc.Format;
        srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srv.Texture2D.MipLevels = (UINT)-1;
        if (FAILED(device->CreateShaderResourceView(out.m_tex, &srv, &out.m_srv))) {
            ctx->Release();
            throw std::runtime_error("Texture::FromPixels CreateSRV failed");
        }
        ctx->GenerateMips(out.m_srv);
        ctx->Release();
    }
    else {
        D3D11_SUBRESOURCE_DATA data = {};
        data.pSysMem = rgba;
        data.SysMemPitch = width * 4;
        if (FAILED(device->CreateTexture2D(&desc, &data, &out.m_tex)))
            throw std::runtime_error("Texture::FromPixels CreateTexture2D failed");
        if (FAILED(device->CreateShaderResourceView(out.m_tex, nullptr, &out.m_srv)))
            throw std::runtime_error("Texture::FromPixels CreateSRV failed");
    }
    return out;
}

Texture Texture::Load(ID3D11Device* device, const std::wstring& path) {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool uninit = SUCCEEDED(hr);

    IWICImagingFactory* factory = nullptr;
    hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&factory));
    if (FAILED(hr)) {
        if (uninit) CoUninitialize();
        throw std::runtime_error("WIC factory creation failed");
    }

    IWICBitmapDecoder* decoder = nullptr;
    hr = factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
        WICDecodeMetadataCacheOnLoad, &decoder);
    if (FAILED(hr)) {
        factory->Release();
        if (uninit) CoUninitialize();
        throw std::runtime_error("Could not open texture file");
    }

    IWICBitmapFrameDecode* frame = nullptr;
    decoder->GetFrame(0, &frame);

    IWICFormatConverter* converter = nullptr;
    factory->CreateFormatConverter(&converter);
    converter->Initialize(frame, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
        nullptr, 0.f, WICBitmapPaletteTypeCustom);

    UINT w = 0, h = 0;
    converter->GetSize(&w, &h);
    std::vector<uint8_t> pixels((size_t)w * h * 4);
    converter->CopyPixels(nullptr, w * 4, (UINT)pixels.size(), pixels.data());

    converter->Release();
    frame->Release();
    decoder->Release();
    factory->Release();
    if (uninit) CoUninitialize();

    return FromPixels(device, (int)w, (int)h, pixels.data(), true);
}

Texture Texture::White(ID3D11Device* device) {
    uint8_t px[4] = { 255, 255, 255, 255 };
    return FromPixels(device, 1, 1, px, false);
}

Texture Texture::Checker(ID3D11Device* device, int size) {
    std::vector<uint8_t> px((size_t)size * size * 4);
    int cell = size / 8;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            bool on = ((x / cell) + (y / cell)) & 1;
            float v = on ? 0.85f : 0.25f;
            Put(px, size, x, y, v, v, v);
        }
    }
    return FromPixels(device, size, size, px.data(), true);
}

Texture Texture::Grass(ID3D11Device* device, int size) {
    std::vector<uint8_t> px((size_t)size * size * 4);
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            float n = FBM(x * 0.035f, y * 0.035f, 5);
            float n2 = FBM(x * 0.12f + 20.f, y * 0.12f, 3);
            float blade = FBM(x * 0.4f, y * 0.08f, 2);
            float r = 0.16f + n * 0.10f + n2 * 0.04f;
            float g = 0.32f + n * 0.22f + blade * 0.08f;
            float b = 0.10f + n * 0.06f;
            if (n2 > 0.62f) { r += 0.08f; g += 0.04f; }
            Put(px, size, x, y, r, g, b);
        }
    }
    return FromPixels(device, size, size, px.data(), true);
}

Texture Texture::Stone(ID3D11Device* device, int size) {
    std::vector<uint8_t> px((size_t)size * size * 4);
    int tile = size / 4;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            int tx = x % tile;
            int ty = y % tile;
            float mortar = (tx < 3 || ty < 3) ? 0.55f : 1.f;
            float n = FBM(x * 0.05f, y * 0.05f, 4);
            float crack = FBM(x * 0.2f, y * 0.2f, 2);
            float v = (0.42f + n * 0.18f) * mortar;
            if (crack > 0.72f) v *= 0.75f;
            Put(px, size, x, y, v * 0.95f, v * 0.93f, v * 0.88f);
        }
    }
    return FromPixels(device, size, size, px.data(), true);
}

Texture Texture::Brick(ID3D11Device* device, int size) {
    std::vector<uint8_t> px((size_t)size * size * 4);
    int bw = size / 4;
    int bh = size / 8;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            int row = y / bh;
            int ox = (row & 1) ? bw / 2 : 0;
            int lx = (x + ox) % bw;
            int ly = y % bh;
            bool mortar = lx < 3 || ly < 3;
            float n = FBM((x + row * 13) * 0.08f, y * 0.08f, 3);
            if (mortar) {
                Put(px, size, x, y, 0.55f, 0.52f, 0.48f);
            }
            else {
                float r = 0.48f + n * 0.16f;
                float g = 0.22f + n * 0.08f;
                float b = 0.16f + n * 0.05f;
                Put(px, size, x, y, r, g, b);
            }
        }
    }
    return FromPixels(device, size, size, px.data(), true);
}

Texture Texture::Wood(ID3D11Device* device, int size) {
    std::vector<uint8_t> px((size_t)size * size * 4);
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            float grain = FBM(x * 0.015f, y * 0.18f, 4);
            float ring = 0.5f + 0.5f * std::sin((y * 0.12f) + grain * 8.f);
            float r = 0.38f + grain * 0.16f + ring * 0.08f;
            float g = 0.24f + grain * 0.10f + ring * 0.04f;
            float b = 0.12f + grain * 0.05f;
            Put(px, size, x, y, r, g, b);
        }
    }
    return FromPixels(device, size, size, px.data(), true);
}

Texture Texture::Metal(ID3D11Device* device, int size) {
    std::vector<uint8_t> px((size_t)size * size * 4);
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            float brush = FBM(x * 0.01f, y * 0.35f, 3);
            float scratch = Hash21(x, y / 3);
            float v = 0.62f + brush * 0.18f;
            if (scratch > 0.97f) v += 0.12f;
            Put(px, size, x, y, v * 0.92f, v * 0.94f, v);
        }
    }
    return FromPixels(device, size, size, px.data(), true);
}

static Texture NormalFromHeight(ID3D11Device* device, int size, const std::vector<float>& height, float strength) {
    std::vector<uint8_t> px((size_t)size * size * 4);
    auto sample = [&](int x, int y) {
        x = (x + size) % size;
        y = (y + size) % size;
        return height[(size_t)y * size + x];
    };
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            float dx = sample(x + 1, y) - sample(x - 1, y);
            float dy = sample(x, y + 1) - sample(x, y - 1);
            float nx = -dx * strength;
            float ny = -dy * strength;
            float nz = 1.f;
            float len = std::sqrt(nx * nx + ny * ny + nz * nz);
            Put(px, size, x, y, nx / len * 0.5f + 0.5f, ny / len * 0.5f + 0.5f, nz / len * 0.5f + 0.5f);
        }
    }
    return Texture::FromPixels(device, size, size, px.data(), true);
}

Texture Texture::FlatNormal(ID3D11Device* device) {
    uint8_t px[4] = { 128, 128, 255, 255 };
    return FromPixels(device, 1, 1, px, false);
}

Texture Texture::GrassNormal(ID3D11Device* device, int size) {
    std::vector<float> h((size_t)size * size);
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++)
            h[(size_t)y * size + x] = FBM(x * 0.08f, y * 0.08f, 4) * 0.6f + FBM(x * 0.35f, y * 0.12f, 2) * 0.4f;
    return NormalFromHeight(device, size, h, 4.5f);
}

Texture Texture::StoneNormal(ID3D11Device* device, int size) {
    std::vector<float> h((size_t)size * size);
    int tile = size / 4;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            int tx = x % tile, ty = y % tile;
            float mortar = (tx < 3 || ty < 3) ? 0.15f : 0.75f;
            float n = FBM(x * 0.06f, y * 0.06f, 4);
            float crack = FBM(x * 0.22f, y * 0.22f, 2);
            h[(size_t)y * size + x] = mortar + n * 0.2f - (crack > 0.72f ? 0.18f : 0.f);
        }
    }
    return NormalFromHeight(device, size, h, 8.f);
}

Texture Texture::BrickNormal(ID3D11Device* device, int size) {
    std::vector<float> h((size_t)size * size);
    int bw = size / 4, bh = size / 8;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            int row = y / bh;
            int ox = (row & 1) ? bw / 2 : 0;
            int lx = (x + ox) % bw;
            int ly = y % bh;
            bool mortar = lx < 3 || ly < 3;
            float n = FBM((x + row * 13) * 0.08f, y * 0.08f, 3);
            h[(size_t)y * size + x] = mortar ? 0.12f : (0.7f + n * 0.2f);
        }
    }
    return NormalFromHeight(device, size, h, 10.f);
}

Texture Texture::WoodNormal(ID3D11Device* device, int size) {
    std::vector<float> h((size_t)size * size);
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            float grain = FBM(x * 0.015f, y * 0.18f, 4);
            float ring = 0.5f + 0.5f * std::sin((y * 0.12f) + grain * 8.f);
            h[(size_t)y * size + x] = grain * 0.55f + ring * 0.45f;
        }
    }
    return NormalFromHeight(device, size, h, 5.5f);
}

Texture Texture::MetalNormal(ID3D11Device* device, int size) {
    std::vector<float> h((size_t)size * size);
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            float brush = FBM(x * 0.01f, y * 0.4f, 3);
            float scratch = Hash21(x, y / 3) > 0.97f ? 0.25f : 0.f;
            h[(size_t)y * size + x] = brush * 0.35f + scratch;
        }
    }
    return NormalFromHeight(device, size, h, 3.5f);
}
