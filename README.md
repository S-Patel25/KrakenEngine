# Kraken Engine

A custom C++17 game engine powered by DirectX 11.

The demo is **Temple of the Blade**: a courtyard with columns, brick walls, torches, and a sword on a stepped dais. The engine launches into a dockable editor with an embedded scene viewport, hierarchy, inspector, rendering settings, console, and statistics.

## What's included

| File | Purpose |
|---|---|
| `include/Engine.h` | Class declarations |
| `src/Window.cpp` | Win32 window, icons, and message pump |
| `src/Renderer.cpp` | Device, lighting, shadows, HDR, bloom, screenshots |
| `src/Editor.cpp` | Dear ImGui editor, docking, inspector, and branding |
| `src/UI.cpp` | Immediate-mode overlay, panels, and bitmap text |
| `src/Texture.cpp` | Image loading and procedural textures |
| `src/Timer.cpp` | High-resolution delta time |
| `src/Camera.cpp` | Walk mode and photo/fly mode |
| `src/Physics.cpp` | AABB bodies, gravity, collisions |
| `src/ObjLoader.cpp` | OBJ meshes with UVs and normals |
| `src/Main.cpp` | Initialization, editor/runtime loops, shutdown |
| `src/Scene.cpp` | EnTT scene, stable entity IDs, lookup |
| `src/SceneSystems.cpp` | Render, camera, light, and physics gathering |
| `src/TempleScene.cpp` | Temporary Temple builder and P1-C validation |
| `src/ResourceManager.cpp` | Mesh, texture, and material cache |
| `src/SceneSerializer.cpp` | Versioned JSON scene save/load |
| `assets/` | Models, materials, editor fonts, and branding |
| `scenes/temple.json` | Canonical Temple of the Blade scene |
| `vendor/entt` | EnTT 3.16.0 single-header ECS library |
| `vendor/nlohmann` | nlohmann/json 3.11.3 |
| `vendor/imgui` | Dear ImGui 1.91.9 docking |

## Build

1. Open `engine.vcxproj` in Visual Studio
2. Select **Debug | x64**
3. Press **F5**

```
msbuild engine.vcxproj /p:Configuration=Debug /p:Platform=x64
```

The engine finds `assets/` and `scenes/` by walking up from the executable, so launching from Visual Studio or `bin/Debug/engine.exe` both work.

Default launch opens the editor. Use `-runtime` for the standalone Temple runtime, and `-validate` to run the Debug validation suite.

## Editor controls

- **Right mouse + WASD / QE** — editor camera
- **Shift** — faster editor camera
- **Mouse wheel** — camera speed while hovering the viewport
- **Ctrl+S** — save the current scene
- **Ctrl+Shift+S** — save the current scene as
- **Ctrl+N / Ctrl+O** — new or open a scene
- **W / E / R / Q** — translate, rotate, scale, or disable the gizmo
- **F** — frame the selected entity
- **Ctrl+Z / Ctrl+Y / Ctrl+Shift+Z** — undo or redo
- **Ctrl+D / Delete** — duplicate or delete the selected entity
- **Play / Stop** — clone the authored scene into a runtime session
- **F12** — save a clean viewport PNG
- **Shift+F12** — save a full editor-window PNG
- **View → Reset Layout** — restore the default dock layout

## Runtime controls

- **WASD** — move
- **Right mouse** — look
- **Shift** — sprint
- **Space** — jump in walk mode
- **Q / E** — down / up in fly mode
- **Tab** — toggle photo/fly and walk
- **1 / 2 / 3 / 4 / 5** — shadows, fog, bloom, wireframe, normal maps
- **H** — hide HUD
- **F1** — hide help
- **F12** — save a clean PNG to `bin/Debug/screenshots`
- **Shift+F12** — save a PNG that includes the HUD
- **Escape** — quit

## Rendering

- UV materials and procedural grass, stone, brick, wood, and metal
- Tangent-space normal maps generated from the same procedural height fields
- Per-vertex tangents with handedness for mirrored UVs
- Directional light, hemisphere ambient, Blinn-Phong specular
- Up to 8 point lights
- 2048 shadow map with 3×3 PCF
- Gradient sky with a bright sun
- Distance fog
- HDR scene target, bloom, and ACES tonemapping
- Debug HUD with FPS and frame time from the same 0.5s sampling window
- D3D11 debug layer in Debug builds, with live-object reporting at shutdown

## Architecture

```
Window
  ├─ Renderer  — shadows, HDR scene, bloom, tonemap
  ├─ Editor    — docking, inspector, editor camera, branding
  ├─ UI        — overlay panels and text
  ├─ Camera    — walk or fly
  ├─ Physics
  ├─ Scene     — EnTT registry, stable IDs, components
  ├─ ResourceManager — cached meshes, textures, materials
  ├─ SceneSerializer — JSON save/load
  ├─ Texture / ObjLoader
  └─ Timer
Main           — editor by default, or -runtime for the standalone Temple loop
```
