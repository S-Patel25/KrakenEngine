#pragma once
#include "Editor.h"

void EditorLogSetTarget(Editor* editor);
void EditorLogInfo(const std::string& text);
void EditorLogWarning(const std::string& text);
void EditorLogError(const std::string& text);
