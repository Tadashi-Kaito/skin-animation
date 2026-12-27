#pragma once

#include <cstdint>
#include "SkinAnimMenu.h"

namespace damz::ui {

bool InitializeOverlay(SkinAnimMenuState* state, const SkinAnimMenuCallbacks* callbacks);
void SetOverlayGameSessionActive(bool active);
void RenderOverlayFrame(int viewportWidth, int viewportHeight);
bool HandleOverlayTouch(int action, float x, float y);
void ShutdownOverlay();

} // namespace damz::ui
