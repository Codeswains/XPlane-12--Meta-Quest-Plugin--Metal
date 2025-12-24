#include "UI_Menu.h"

#include "XPLMGraphics.h"
#include "XPLMUtilities.h"

#include "SettingsUI.h"

#include <array>
#include <cstdint>

namespace vr_image_client
{

namespace
{
constexpr int kHelpWindowWidth = 440;
constexpr int kHelpWindowHeight = 220;

constexpr std::array<const char *, 8> kHelpLines = {
    "F5 – Stop remote camera syncing and reset to default view",
    "F6 – Start remote camera syncing",
    "F7 – Log diagnostics (aircraft, pilot, and target details)",
    "F9 – Rotate aircraft heading clockwise by 90 degrees",
    " ",
    "Source: https://github.com/lovecode1/Meta-Quest-3-with-X-Plane-12",
    " ",
    "Click anywhere in this window or press Esc to close."};

constexpr XPLMFontID kHelpFont = static_cast<XPLMFontID>(1);
} // namespace

UiMenu::~UiMenu()
{
    Shutdown();
}

void UiMenu::Initialize()
{
    if (initialized_)
    {
        return;
    }
    parent_menu_ = XPLMFindPluginsMenu();
    if (parent_menu_ == nullptr)
    {
        return;
    }

    menu_item_index_ = XPLMAppendMenuItem(parent_menu_, "VR for Mac", nullptr, 0);
    menu_id_ = XPLMCreateMenu("VR for Mac", parent_menu_, menu_item_index_, &UiMenu::MenuDispatch, this);
    if (menu_id_ == nullptr)
    {
        XPLMRemoveMenuItem(parent_menu_, menu_item_index_);
        parent_menu_ = nullptr;
        menu_item_index_ = -1;
        return;
    }
    XPLMAppendMenuItem(
        menu_id_,
        "Settings",
        reinterpret_cast<void *>(static_cast<intptr_t>(MenuItem::Settings)),
        0);
    XPLMAppendMenuItem(
        menu_id_,
        "Help",
        reinterpret_cast<void *>(static_cast<intptr_t>(MenuItem::Help)),
        0);
    initialized_ = true;
}

void UiMenu::Shutdown()
{
    DestroyHelpWindow();
    if (!initialized_)
    {
        return;
    }

    if (menu_id_ != nullptr)
    {
        XPLMDestroyMenu(menu_id_);
        menu_id_ = nullptr;
    }
    if (parent_menu_ != nullptr && menu_item_index_ >= 0)
    {
        XPLMRemoveMenuItem(parent_menu_, menu_item_index_);
    }
    parent_menu_ = nullptr;
    menu_item_index_ = -1;
    initialized_ = false;
}

void UiMenu::OnPluginDisable()
{
    HideHelpWindow();
    if (settings_ui_ != nullptr)
    {
        settings_ui_->OnPluginDisable();
    }
}

void UiMenu::MenuDispatch(void *menu_ref, void *item_ref)
{
    auto *self = static_cast<UiMenu *>(menu_ref);
    if (self == nullptr)
    {
        return;
    }
    const auto item = static_cast<MenuItem>(reinterpret_cast<intptr_t>(item_ref));
    switch (item)
    {
    case MenuItem::Settings:
        if (self->settings_ui_ != nullptr)
        {
            self->settings_ui_->Toggle();
        }
        break;
    case MenuItem::Help:
        self->ToggleHelpWindow();
        break;
    }
}

void UiMenu::ToggleHelpWindow()
{
    if (help_visible_)
    {
        HideHelpWindow();
    }
    else
    {
        ShowHelpWindow();
    }
}

void UiMenu::ShowHelpWindow()
{
    EnsureHelpWindow();
    if (help_window_id_ == nullptr)
    {
        return;
    }
    help_visible_ = true;
    XPLMSetWindowIsVisible(help_window_id_, 1);
    XPLMBringWindowToFront(help_window_id_);
}

void UiMenu::HideHelpWindow()
{
    if (help_window_id_ == nullptr)
    {
        return;
    }
    help_visible_ = false;
    XPLMSetWindowIsVisible(help_window_id_, 0);
}

void UiMenu::EnsureHelpWindow()
{
    if (help_window_id_ != nullptr)
    {
        return;
    }

    XPLMCreateWindow_t params{};
    params.structSize = sizeof(params);
    params.visible = 0;
    params.left = 150;
    params.top = 650;
    params.right = params.left + kHelpWindowWidth;
    params.bottom = params.top - kHelpWindowHeight;
    params.drawWindowFunc = &UiMenu::DrawHelpDispatch;
    params.handleMouseClickFunc = &UiMenu::MouseHelpDispatch;
    params.handleKeyFunc = &UiMenu::KeyHelpDispatch;
    params.handleCursorFunc = &UiMenu::CursorHelpDispatch;
    params.handleMouseWheelFunc = &UiMenu::MouseWheelHelpDispatch;
    params.refcon = this;
#if defined(XPLM301)
    params.decorateAsFloatingWindow = xplm_WindowDecorationRoundRectangle;
#endif
#if defined(XPLM300)
    params.layer = xplm_WindowLayerFloatingWindows;
    params.handleRightClickFunc = &UiMenu::RightMouseHelpDispatch;
#endif

    help_window_id_ = XPLMCreateWindowEx(&params);
    if (help_window_id_ == nullptr)
    {
        return;
    }

    XPLMSetWindowTitle(help_window_id_, "VR for Mac Help");
    XPLMSetWindowPositioningMode(help_window_id_, xplm_WindowPositionFree, -1);
    XPLMSetWindowResizingLimits(help_window_id_, kHelpWindowWidth, kHelpWindowHeight, kHelpWindowWidth, kHelpWindowHeight);
    int screen_left = 0;
    int screen_top = 0;
    int screen_right = 0;
    int screen_bottom = 0;
    XPLMGetScreenBoundsGlobal(&screen_left, &screen_top, &screen_right, &screen_bottom);

    const int window_left = screen_left + (screen_right - screen_left - kHelpWindowWidth) / 2;
    const int window_right = window_left + kHelpWindowWidth;
    const int window_bottom = screen_bottom + (screen_top - screen_bottom - kHelpWindowHeight) / 2;
    const int window_top = window_bottom + kHelpWindowHeight;
    XPLMSetWindowGeometry(help_window_id_, window_left, window_top, window_right, window_bottom);
}

void UiMenu::DestroyHelpWindow()
{
    if (help_window_id_ == nullptr)
    {
        return;
    }
    XPLMDestroyWindow(help_window_id_);
    help_window_id_ = nullptr;
    help_visible_ = false;
}

void UiMenu::DrawHelpDispatch(XPLMWindowID window_id, void *refcon)
{
    auto *self = static_cast<UiMenu *>(refcon);
    if (self != nullptr && window_id == self->help_window_id_)
    {
        self->DrawHelpWindow();
    }
}

int UiMenu::MouseHelpDispatch(XPLMWindowID window_id, int /*x*/, int /*y*/, XPLMMouseStatus status, void *refcon)
{
    auto *self = static_cast<UiMenu *>(refcon);
    if (self == nullptr || window_id != self->help_window_id_)
    {
        return 0;
    }
    self->HandleHelpMouse(status);
    return 1;
}

int UiMenu::RightMouseHelpDispatch(XPLMWindowID window_id, int x, int y, XPLMMouseStatus status, void *refcon)
{
    return MouseHelpDispatch(window_id, x, y, status, refcon);
}

int UiMenu::MouseWheelHelpDispatch(XPLMWindowID /*window_id*/, int /*x*/, int /*y*/, int /*wheel*/, int /*clicks*/, void * /*refcon*/)
{
    return 0;
}

void UiMenu::KeyHelpDispatch(
    XPLMWindowID window_id,
    char /*inKey*/,
    XPLMKeyFlags /*inFlags*/,
    char inVirtualKey,
    void *refcon,
    int losingFocus)
{
    auto *self = static_cast<UiMenu *>(refcon);
    if (self == nullptr || window_id != self->help_window_id_)
    {
        return;
    }
    self->HandleHelpKey(inVirtualKey, losingFocus);
}

XPLMCursorStatus UiMenu::CursorHelpDispatch(XPLMWindowID window_id, int /*x*/, int /*y*/, void *refcon)
{
    auto *self = static_cast<UiMenu *>(refcon);
    if (self == nullptr || window_id != self->help_window_id_)
    {
        return xplm_CursorDefault;
    }
    return xplm_CursorDefault;
}

void UiMenu::DrawHelpWindow()
{
    if (help_window_id_ == nullptr)
    {
        return;
    }

    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    XPLMGetWindowGeometry(help_window_id_, &left, &top, &right, &bottom);

    XPLMDrawTranslucentDarkBox(left, bottom, right, top);

    float color[3] = {0.95f, 0.95f, 0.95f};
    int char_width = 0;
    int char_height = 0;
    XPLMGetFontDimensions(kHelpFont, &char_width, &char_height, nullptr);

    int text_x = left + 20;
    int text_y = top - 50;

    for (const char *line : kHelpLines)
    {
        XPLMDrawString(color, text_x, text_y, const_cast<char *>(line), nullptr, kHelpFont);
        text_y -= char_height + 10;
    }
}

void UiMenu::HandleHelpMouse(XPLMMouseStatus status)
{
    if (status == xplm_MouseDown)
    {
        HideHelpWindow();
    }
}

void UiMenu::HandleHelpKey(char inVirtualKey, int losing_focus)
{
    if (losing_focus != 0)
    {
        return;
    }
    if (inVirtualKey == XPLM_VK_ESCAPE)
    {
        HideHelpWindow();
    }
}

} // namespace vr_image_client
