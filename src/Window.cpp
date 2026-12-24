#include "../include/Engine.h"
#include "../include/resource.h"
#include "../vendor/imgui/imgui.h"
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

static HICON LoadKrakenIcon(HINSTANCE inst, int size) {
    HICON icon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_KRAKEN), IMAGE_ICON, size, size, 0);
    if (icon) return icon;
    return (HICON)LoadImageW(nullptr, L"assets\\editor\\branding\\kraken.ico", IMAGE_ICON, size, size, LR_LOADFROMFILE);
}

Window::Window(const std::wstring& title, int width, int height)
    : m_width(width), m_height(height), m_className(L"EngineWndClass")
{
    m_hInst = GetModuleHandle(nullptr);

    WNDCLASSEXW wc = {};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = m_hInst;
    wc.hCursor       = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon         = LoadKrakenIcon(m_hInst, 32);
    wc.hIconSm       = LoadKrakenIcon(m_hInst, 16);
    wc.lpszClassName = m_className.c_str();
    RegisterClassExW(&wc);

    RECT rc = { 0, 0, width, height };
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);

    m_hwnd = CreateWindowExW(
        0, m_className.c_str(), title.c_str(),
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT,
        rc.right - rc.left, rc.bottom - rc.top,
        nullptr, nullptr, m_hInst, this
    );

    if (!m_hwnd)
        throw std::runtime_error("Failed to create window");

    SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

    RECT client = {};
    GetClientRect(m_hwnd, &client);
    m_width = client.right - client.left;
    m_height = client.bottom - client.top;

    HICON big = LoadKrakenIcon(m_hInst, 32);
    HICON smallIcon = LoadKrakenIcon(m_hInst, 16);
    if (big) SendMessageW(m_hwnd, WM_SETICON, ICON_BIG, (LPARAM)big);
    if (smallIcon) SendMessageW(m_hwnd, WM_SETICON, ICON_SMALL, (LPARAM)smallIcon);

    ShowWindow(m_hwnd, SW_SHOWDEFAULT);
    UpdateWindow(m_hwnd);
}

void Window::SetTitle(const std::wstring& title) {
    if (m_hwnd)
        SetWindowTextW(m_hwnd, title.c_str());
}

Window::~Window() {
    if (m_hwnd) DestroyWindow(m_hwnd);
    UnregisterClassW(m_className.c_str(), m_hInst);
}

bool Window::ProcessMessages() {
    MSG msg = {};
    while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) return false;
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return true;
}

bool Window::ConsumeResize() {
    bool resized = m_resized;
    m_resized = false;
    return resized;
}

bool Window::ConsumeCloseRequest() {
    bool requested = m_closeRequested;
    return requested;
}

void Window::RequestQuit() {
    m_closeRequested = false;
    PostQuitMessage(0);
}

void Window::HandleResize(int width, int height, bool minimized) {
    m_minimized = minimized || width <= 0 || height <= 0;
    if (m_minimized) return;
    if (width == m_width && height == m_height) return;
    m_width = width;
    m_height = height;
    m_resized = true;
}

LRESULT CALLBACK Window::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    Window* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<Window*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    else {
        self = reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (ImGui::GetCurrentContext() != nullptr) {
        if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp))
            return true;
    }

    if (msg == WM_CLOSE && self) {
        self->m_closeRequested = true;
        return 0;
    }
    if (msg == WM_DESTROY) { PostQuitMessage(0); return 0; }
    if (msg == WM_KEYDOWN && wp == VK_ESCAPE) {
        if (ImGui::GetCurrentContext() == nullptr || !ImGui::GetIO().WantCaptureKeyboard)
            PostQuitMessage(0);
        return 0;
    }
    if (msg == WM_SIZE && self) {
        int width = LOWORD(lp);
        int height = HIWORD(lp);
        self->HandleResize(width, height, wp == SIZE_MINIMIZED);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
