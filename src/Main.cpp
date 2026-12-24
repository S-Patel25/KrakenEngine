#include "../include/Engine.h"
#include "../include/TempleScene.h"
#include "../include/SceneSerializer.h"
#include "../include/AssetIds.h"
#include "../include/Editor.h"
#include "../include/EditorLog.h"
#include "../vendor/imgui/backends/imgui_impl_win32.h"
#include <string>
#include <cstdio>
#include <fstream>

static std::string ExeDir() {
    char buf[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, buf, MAX_PATH);
    std::string path(buf);
    size_t slash = path.find_last_of("\\/");
    return slash == std::string::npos ? "." : path.substr(0, slash);
}

static bool KeyPressed(int vk, bool& wasUp) {
    bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
    bool pressed = down && wasUp;
    wasUp = !down;
    return pressed;
}

static bool HasArg(LPSTR cmd, const char* flag) {
    return cmd && strstr(cmd, flag) != nullptr;
}

static void ApplyLoadedCamera(Scene& scene, Camera& camera) {
    auto entity = FindPrimaryCamera(scene);
    if (!scene.IsValid(entity)) return;
    const auto& transform = scene.Registry().get<TransformComponent>(entity);
    const auto& cam = scene.Registry().get<CameraComponent>(entity);
    camera.SetFlyMode(cam.flyMode);
    camera.SetPosition(XMVectorSet(transform.position.x, transform.position.y, transform.position.z, 0));
    camera.SetLook(cam.yaw, cam.pitch);
    camera.MoveSpeed = cam.moveSpeed;
    camera.LookSpeed = cam.lookSpeed;
}

static bool LoadTemple(Scene& scene, ResourceManager& resources) {
    std::string scenePath = resources.ResolvePath(AssetIds::TempleScene);
    SceneLoadResult loaded = SceneSerializer::LoadInto(scene, scenePath, resources);
    if (!loaded.ok) {
        EditorLogError("Failed to load Temple scene: " + loaded.error);
        return false;
    }
    EditorLogInfo("Loaded scene " + scenePath);
    return true;
}

static int RunRuntime(LPSTR cmd) {
    const int W = 1600, H = 900;
    Window   window(L"Kraken Engine Project: Temple of the Blade", W, H);
    Renderer renderer(window.GetHandle(), W, H);
    ResourceManager resources;
    resources.Init(renderer);
    UI       ui;
    ui.Init(renderer.GetDevice(), renderer.GetContext(), W, H);
    Timer    timer;
    Camera   camera(W, H);
    Physics  physics;
    Scene    scene;

    if (HasArg(cmd, "-validate")) {
        if (!RunSceneSelfTest() || !RunColliderDestroyTest())
            throw std::runtime_error("Scene self-test failed");
        std::string report;
        if (!RunP1CValidation(renderer, resources, report))
            throw std::runtime_error(report);
    }

    if (!LoadTemple(scene, resources))
        throw std::runtime_error("Failed to load Temple scene");

    ApplySceneEnvironment(scene, renderer);
    BuildPhysicsFromScene(scene, physics);
    ApplyLoadedCamera(scene, camera);
    SyncCameraToScene(scene, camera);

    bool tabUp = true, hUp = true, f1Up = true, f12Up = true;
    bool k1 = true, k2 = true, k3 = true, k4 = true, k5 = true;
    bool showHud = true, showHelp = true;
    int shotIndex = 1;
    float fpsDisplay = 60.f, msDisplay = 16.67f, sampleTime = 0.f;
    int sampleFrames = 0;
    bool pendingShot = false, pendingShotHud = false;

    auto saveShot = [&](bool withHud) {
        wchar_t name[80];
        swprintf_s(name, withHud ? L"screenshot_%02d_hud.png" : L"screenshot_%02d.png", shotIndex++);
        std::string exeDir = ExeDir();
        std::wstring dir(exeDir.begin(), exeDir.end());
        dir += L"\\screenshots";
        CreateDirectoryW(dir.c_str(), nullptr);
        renderer.SaveScreenshot(dir + L"\\" + name);
    };

    while (window.ProcessMessages()) {
        if (window.ConsumeCloseRequest())
            window.RequestQuit();
        if (window.ConsumeResize()) {
            int rw = window.GetWidth(), rh = window.GetHeight();
            if (!renderer.Resize(rw, rh))
                throw std::runtime_error("Renderer resize failed");
            camera.Resize(rw, rh);
            ui.Resize(rw, rh);
        }
        if (window.IsMinimized() || renderer.IsMinimized()) {
            Sleep(16);
            continue;
        }

        timer.Tick();
        float dt = timer.DeltaTime();
        sampleTime += dt;
        sampleFrames++;
        if (sampleTime >= 0.5f && sampleFrames > 0) {
            fpsDisplay = sampleFrames / sampleTime;
            msDisplay = (sampleTime / sampleFrames) * 1000.f;
            sampleTime = 0.f;
            sampleFrames = 0;
        }

        int playerBody = -1;
        auto playerEntity = FindPlayer(scene);
        if (scene.IsValid(playerEntity) && scene.Registry().all_of<ColliderComponent>(playerEntity))
            playerBody = scene.Registry().get<ColliderComponent>(playerEntity).bodyIndex;

        if (KeyPressed(VK_TAB, tabUp)) {
            bool fly = !camera.FlyMode();
            camera.SetFlyMode(fly);
            if (!fly && playerBody >= 0 && playerBody < physics.BodyCount()) {
                XMFLOAT3 p;
                XMStoreFloat3(&p, camera.GetPosition());
                physics.GetBody(playerBody).position = { p.x, std::max(1.0f, p.y - 1.7f), p.z };
                physics.GetBody(playerBody).velocity = { 0, 0, 0 };
            }
        }
        if (KeyPressed('H', hUp)) showHud = !showHud;
        if (KeyPressed(VK_F1, f1Up)) showHelp = !showHelp;
        if (KeyPressed('1', k1)) renderer.SetShadowsEnabled(!renderer.ShadowsEnabled());
        if (KeyPressed('2', k2)) renderer.SetFogEnabled(!renderer.FogEnabled());
        if (KeyPressed('3', k3)) renderer.SetBloomEnabled(!renderer.BloomEnabled());
        if (KeyPressed('4', k4)) renderer.SetWireframe(!renderer.Wireframe());
        if (KeyPressed('5', k5)) renderer.SetNormalMapsEnabled(!renderer.NormalMapsEnabled());
        if (KeyPressed(VK_F12, f12Up)) {
            pendingShot = true;
            pendingShotHud = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
        }

        if (!camera.FlyMode()) {
            physics.Step(dt);
            SyncPhysicsToScene(scene, physics);
        }
        camera.Update(dt, window.GetHandle(), camera.FlyMode() ? nullptr : &physics, playerBody);
        SyncCameraToScene(scene, camera);

        if (!ApplyPrimaryCamera(scene, renderer, window.GetWidth(), window.GetHeight())) {
            renderer.BeginFrame();
            renderer.DrawSky();
            renderer.EndScene();
        }
        else {
            ApplySceneLights(scene, renderer, timer.TotalTime());
            RenderScene(scene, renderer, resources);
        }

        renderer.BindBackbuffer();

        if (pendingShot && !pendingShotHud) {
            saveShot(false);
            pendingShot = false;
        }

        if (showHud) {
            ui.Begin();
            ui.Rect(18, 18, 318, 188, { 0.04f, 0.05f, 0.07f, 0.72f });
            ui.Rect(18, 18, 318, 28, { 0.78f, 0.58f, 0.22f, 0.90f });
            ui.Text(28, 24, "KRAKEN ENGINE", { 0.08f, 0.07f, 0.05f, 1 }, 2.f);
            char line[128];
            sprintf_s(line, "FPS  %.0f    %.2f MS", fpsDisplay, msDisplay);
            ui.Text(30, 56, line, { 0.92f, 0.93f, 0.90f, 1 }, 2.f);
            sprintf_s(line, "DRAWS %d    TRIS %d", renderer.DrawCalls(), renderer.Triangles());
            ui.Text(30, 78, line, { 0.78f, 0.82f, 0.86f, 1 }, 2.f);
            sprintf_s(line, "MODE %s", camera.FlyMode() ? "PHOTO / FLY" : "WALK");
            ui.Text(30, 100, line, { 0.95f, 0.82f, 0.40f, 1 }, 2.f);
            if (showHelp) {
                float hudH = (float)window.GetHeight();
                ui.Rect(18, hudH - 88, 430, 68, { 0.04f, 0.05f, 0.07f, 0.70f });
                ui.Text(30, hudH - 78, "RUNTIME  TAB WALK  F12 SHOT", { 0.86f, 0.88f, 0.90f, 1 }, 1.7f);
            }
            ui.End();
        }

        if (pendingShot && pendingShotHud) {
            saveShot(true);
            pendingShot = false;
        }

        renderer.ReportDebugMessages();
        renderer.EndFrame();
    }

    scene.Clear();
    physics.Clear();
    resources.Shutdown();
    ui.Shutdown();
    return 0;
}

static int RunEditor(LPSTR cmd) {
    const int W = 1600, H = 900;
    Window window(L"Kraken Engine Project: Temple of the Blade", W, H);
    Renderer renderer(window.GetHandle(), W, H);
    renderer.SetEditorViewportEnabled(true);
    renderer.ResizeViewport(1280, 720);

    ResourceManager resources;
    resources.Init(renderer);
    Timer timer;
    Scene scene;
    Scene runtimeScene;
    Physics physics;
    Camera playCamera(W, H);
    UI ui;
    ui.Init(renderer.GetDevice(), renderer.GetContext(), W, H);
    Editor editor;
    EditorLogSetTarget(&editor);
    if (!editor.Init(window.GetHandle(), renderer, resources))
        throw std::runtime_error("Editor initialization failed");

    if (HasArg(cmd, "-validate")) {
        if (!RunSceneSelfTest() || !RunColliderDestroyTest())
            throw std::runtime_error("Scene self-test failed");
        std::string report;
        if (!RunP1CValidation(renderer, resources, report))
            throw std::runtime_error(report);
        EditorLogInfo("P1-C validation passed");
    }

    EditorLogInfo("Resource manager ready");
    if (!LoadTemple(scene, resources))
        throw std::runtime_error("Failed to load Temple scene");
    ApplySceneEnvironment(scene, renderer);
    LogSceneInventory(scene);
    editor.SetSceneIdentity(AssetIds::TempleScene, scene.Name());
    EditorLogInfo("Temple of the Blade loaded into the editor");

    float fpsDisplay = 60.f, msDisplay = 16.67f, sampleTime = 0.f;
    int sampleFrames = 0;
    bool f12Up = true;
    bool tabUp = true;
    int shotIndex = 1;
    int lastCreates = renderer.SceneTargetCreateCount();
    bool playing = false;
    bool showHud = true;

    while (window.ProcessMessages()) {
        if (window.ConsumeCloseRequest() || editor.WantsClose()) {
            if (editor.ConfirmClose())
                window.RequestQuit();
            else
                window.CancelClose();
        }
        if (window.ConsumeResize()) {
            if (!renderer.Resize(window.GetWidth(), window.GetHeight()))
                throw std::runtime_error("Renderer resize failed");
        }
        if (window.IsMinimized() || renderer.IsMinimized()) {
            Sleep(16);
            continue;
        }

        timer.Tick();
        float dt = timer.DeltaTime();
        sampleTime += dt;
        sampleFrames++;
        if (sampleTime >= 0.5f && sampleFrames > 0) {
            fpsDisplay = sampleFrames / sampleTime;
            msDisplay = (sampleTime / sampleFrames) * 1000.f;
            sampleTime = 0.f;
            sampleFrames = 0;
        }

        // Resize before ImGui records the viewport SRV. Recreating the texture after
        // Draw() would leave ImGui holding a released shader resource view.
        if (editor.ViewportVisible()) {
            if (!renderer.ResizeViewport(editor.ViewportWidth(), editor.ViewportHeight()))
                throw std::runtime_error("Viewport resize failed");
            if (renderer.SceneTargetCreateCount() != lastCreates) {
                char buf[96];
                sprintf_s(buf, "Viewport targets resized to %d x %d", renderer.ViewportWidth(), renderer.ViewportHeight());
                EditorLogInfo(buf);
                lastCreates = renderer.SceneTargetCreateCount();
            }
        }

        if (editor.ConsumePlayRequest() && !playing) {
            runtimeScene.CopyFrom(scene);
            BuildPhysicsFromScene(runtimeScene, physics);
            ApplyLoadedCamera(runtimeScene, playCamera);
            playCamera.Resize(std::max(1, editor.ViewportWidth()), std::max(1, editor.ViewportHeight()));
            editor.EnterPlayMode();
            playing = true;
            EditorLogInfo("Entered Play mode");
        }
        if (editor.ConsumeStopRequest() && playing) {
            physics.Clear();
            runtimeScene.Clear();
            editor.LeavePlayMode();
            editor.SetGameplayCaptured(false);
            playing = false;
            ShowCursor(TRUE);
            EditorLogInfo("Stopped Play mode");
        }

        if (playing) {
            playCamera.Resize(std::max(1, editor.ViewportWidth()), std::max(1, editor.ViewportHeight()));
            bool gameplayFocus = editor.ViewportFocused() || editor.ViewportHovered() || editor.GameplayCaptured();
            if (gameplayFocus && GetForegroundWindow() == window.GetHandle()) {
                int playerBody = -1;
                auto playerEntity = FindPlayer(runtimeScene);
                if (runtimeScene.IsValid(playerEntity) && runtimeScene.Registry().all_of<ColliderComponent>(playerEntity))
                    playerBody = runtimeScene.Registry().get<ColliderComponent>(playerEntity).bodyIndex;
                if (KeyPressed(VK_TAB, tabUp)) {
                    bool fly = !playCamera.FlyMode();
                    playCamera.SetFlyMode(fly);
                    if (!fly && playerBody >= 0 && playerBody < physics.BodyCount()) {
                        XMFLOAT3 p;
                        XMStoreFloat3(&p, playCamera.GetPosition());
                        physics.GetBody(playerBody).position = { p.x, std::max(1.0f, p.y - 1.7f), p.z };
                        physics.GetBody(playerBody).velocity = { 0, 0, 0 };
                    }
                }
                if (!playCamera.FlyMode()) {
                    physics.Step(dt);
                    SyncPhysicsToScene(runtimeScene, physics);
                }
                playCamera.Update(dt, window.GetHandle(), playCamera.FlyMode() ? nullptr : &physics, playerBody);
                SyncCameraToScene(runtimeScene, playCamera);
            }
        }

        window.SetTitle(editor.WindowTitle());
        editor.BeginFrame();
        editor.Draw(scene, resources, renderer, fpsDisplay, msDisplay);

        if (!playing)
            editor.UpdateCamera(dt, window.GetHandle());

        Scene& renderScene = playing ? runtimeScene : scene;
        ApplySceneEnvironment(renderScene, renderer);
        if (playing) {
            if (!ApplyPrimaryCamera(runtimeScene, renderer, renderer.ViewportWidth(), renderer.ViewportHeight())) {
                XMVECTOR eye = playCamera.GetPosition();
                XMMATRIX rot = XMMatrixRotationRollPitchYaw(playCamera.GetPitch(), playCamera.GetYaw(), 0.f);
                XMVECTOR at = XMVectorAdd(eye, XMVector3TransformCoord(XMVectorSet(0, 0, 1, 0), rot));
                renderer.SetCamera(eye, at, XMVectorSet(0, 1, 0, 0));
                renderer.SetProjection(XMConvertToRadians(62.f), 0.1f, 200.f);
            }
        }
        else {
            editor.ApplyCamera(renderer);
        }
        ApplySceneLights(renderScene, renderer, timer.TotalTime());

        if (editor.ViewportVisible()) {
            RenderScene(renderScene, renderer, resources);
            if (playing && showHud) {
                ui.Resize(std::max(1, editor.ViewportWidth()), std::max(1, editor.ViewportHeight()));
                renderer.BindViewportTarget();
                ui.Begin();
                ui.Rect(18, 18, 318, 188, { 0.04f, 0.05f, 0.07f, 0.72f });
                ui.Rect(18, 18, 318, 28, { 0.78f, 0.58f, 0.22f, 0.90f });
                ui.Text(28, 24, "KRAKEN ENGINE", { 0.08f, 0.07f, 0.05f, 1 }, 2.f);
                char line[128];
                sprintf_s(line, "FPS  %.0f    %.2f MS", fpsDisplay, msDisplay);
                ui.Text(30, 56, line, { 0.92f, 0.93f, 0.90f, 1 }, 2.f);
                sprintf_s(line, "DRAWS %d    TRIS %d", renderer.DrawCalls(), renderer.Triangles());
                ui.Text(30, 78, line, { 0.78f, 0.82f, 0.86f, 1 }, 2.f);
                sprintf_s(line, "MODE %s", playCamera.FlyMode() ? "PHOTO / FLY" : "WALK");
                ui.Text(30, 100, line, { 0.95f, 0.82f, 0.40f, 1 }, 2.f);
                ui.Text(30, 122, "PLAY  TAB WALK  ESC RELEASE", { 0.86f, 0.88f, 0.90f, 1 }, 1.7f);
                ui.End();
            }
        }

        if (KeyPressed(VK_F12, f12Up)) {
            wchar_t name[80];
            bool full = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
            swprintf_s(name, full ? L"editor_%02d.png" : L"viewport_%02d.png", shotIndex++);
            std::string exeDir = ExeDir();
            std::wstring dir(exeDir.begin(), exeDir.end());
            dir += L"\\screenshots";
            CreateDirectoryW(dir.c_str(), nullptr);
            bool ok = full ? false : renderer.SaveViewportScreenshot(dir + L"\\" + name);
            if (full) {
                editor.EndFrame(renderer);
                ok = renderer.SaveScreenshot(dir + L"\\" + name);
                renderer.ReportDebugMessages();
                renderer.EndFrame();
                EditorLogInfo(ok ? "Saved full editor screenshot" : "Editor screenshot failed");
                continue;
            }
            EditorLogInfo(ok ? "Saved viewport screenshot" : "Viewport screenshot failed");
        }

        editor.EndFrame(renderer);
        renderer.ReportDebugMessages();
        renderer.EndFrame();
    }

    editor.Shutdown();
    EditorLogSetTarget(nullptr);
    runtimeScene.Clear();
    physics.Clear();
    scene.Clear();
    ui.Shutdown();
    resources.Shutdown();
    return 0;
}

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR cmd, int) {
    ImGui_ImplWin32_EnableDpiAwareness();
    try {
        if (HasArg(cmd, "-runtime"))
            return RunRuntime(cmd);
        return RunEditor(cmd);
    }
    catch (const std::exception& e) {
        MessageBoxA(nullptr, e.what(), "Engine Error", MB_OK | MB_ICONERROR);
        return 1;
    }
}
