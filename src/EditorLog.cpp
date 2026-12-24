#include "../include/EditorLog.h"

static Editor* g_editor = nullptr;

void EditorLogSetTarget(Editor* editor) { g_editor = editor; }

void EditorLogInfo(const std::string& text) {
    if (g_editor) g_editor->Log(EditorLogLevel::Info, text);
    OutputDebugStringA((text + "\n").c_str());
}

void EditorLogWarning(const std::string& text) {
    if (g_editor) g_editor->Log(EditorLogLevel::Warning, text);
    OutputDebugStringA((text + "\n").c_str());
}

void EditorLogError(const std::string& text) {
    if (g_editor) g_editor->Log(EditorLogLevel::Error, text);
    OutputDebugStringA((text + "\n").c_str());
}
