#pragma once
#include <RmlUi/Core.h>
#include <GLFW/glfw3.h>

namespace multiplayer {
inline int modifiers(int mods) {
    return ((mods & GLFW_MOD_SHIFT) ? Rml::Input::KM_SHIFT : 0) |
           ((mods & GLFW_MOD_CONTROL) ? Rml::Input::KM_CTRL : 0) |
           ((mods & GLFW_MOD_ALT) ? Rml::Input::KM_ALT : 0) |
           ((mods & GLFW_MOD_SUPER) ? Rml::Input::KM_META : 0);
}
inline Rml::Input::KeyIdentifier inputKey(int code) {
    using namespace Rml::Input;
    if (code >= GLFW_KEY_A && code <= GLFW_KEY_Z) return KeyIdentifier(KI_A + code - GLFW_KEY_A);
    if (code >= GLFW_KEY_0 && code <= GLFW_KEY_9) return KeyIdentifier(KI_0 + code - GLFW_KEY_0);
    switch (code) {
    case GLFW_KEY_BACKSPACE: return KI_BACK;
    case GLFW_KEY_DELETE: return KI_DELETE;
    case GLFW_KEY_LEFT: return KI_LEFT;
    case GLFW_KEY_RIGHT: return KI_RIGHT;
    case GLFW_KEY_HOME: return KI_HOME;
    case GLFW_KEY_END: return KI_END;
    case GLFW_KEY_SPACE: return KI_SPACE;
    case GLFW_KEY_TAB: return KI_TAB;
    case GLFW_KEY_ENTER: return KI_RETURN;
    case GLFW_KEY_KP_ENTER: return KI_NUMPADENTER;
    case GLFW_KEY_ESCAPE: return KI_ESCAPE;
    case GLFW_KEY_UP: return KI_UP;
    case GLFW_KEY_DOWN: return KI_DOWN;
    default: return KI_UNKNOWN;
    }
}
} // namespace multiplayer
