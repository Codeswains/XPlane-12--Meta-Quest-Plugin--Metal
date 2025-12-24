#pragma once

#include "XPLMMenus.h"
#include "XPLMDisplay.h"

namespace vr_image_client
{

class SettingsUI;

class UiMenu
{
public:
    UiMenu() = default;
    ~UiMenu();

    void Initialize();
    void Shutdown();
    void OnPluginDisable();
    void SetSettingsUi(SettingsUI *settings_ui) { settings_ui_ = settings_ui; }

private:
    enum class MenuItem : int
    {
        Settings = 1,
        Help = 2
    };

    void EnsureHelpWindow();
    void DestroyHelpWindow();
    void ShowHelpWindow();
    void HideHelpWindow();
    void ToggleHelpWindow();

    static void MenuDispatch(void *menu_ref, void *item_ref);
    static void DrawHelpDispatch(XPLMWindowID window_id, void *refcon);
    static int MouseHelpDispatch(XPLMWindowID window_id, int x, int y, XPLMMouseStatus status, void *refcon);
    static int RightMouseHelpDispatch(XPLMWindowID window_id, int x, int y, XPLMMouseStatus status, void *refcon);
    static int MouseWheelHelpDispatch(XPLMWindowID window_id, int x, int y, int wheel, int clicks, void *refcon);
    static void KeyHelpDispatch(
        XPLMWindowID window_id,
        char inKey,
        XPLMKeyFlags inFlags,
        char inVirtualKey,
        void *refcon,
        int losingFocus);
    static XPLMCursorStatus CursorHelpDispatch(XPLMWindowID window_id, int x, int y, void *refcon);

    void DrawHelpWindow();
    void HandleHelpMouse(XPLMMouseStatus status);
    void HandleHelpKey(char inVirtualKey, int losing_focus);

    bool initialized_{false};
    XPLMMenuID parent_menu_{nullptr};
    XPLMMenuID menu_id_{nullptr};
    int menu_item_index_{-1};

    XPLMWindowID help_window_id_{nullptr};
    bool help_visible_{false};
    SettingsUI *settings_ui_{nullptr};
};

} // namespace vr_image_client
