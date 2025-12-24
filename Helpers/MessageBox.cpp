#include "MessageBox.h"

#include "XPLMDisplay.h"
#include "XPLMGraphics.h"
#include "XPLMUtilities.h"

#include <algorithm>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

namespace vr_image_client
{
namespace
{
constexpr int kWindowWidth = 420;
constexpr int kWindowHeight = 200;
constexpr int kPadding = 20;
constexpr int kButtonWidth = 100;
constexpr int kButtonHeight = 28;
constexpr int kLineSpacing = 16;

struct MessageBoxWindow
{
    std::string title;
    std::string message;
    XPLMWindowID window{nullptr};
    int button_left{0};
    int button_right{0};
    int button_top{0};
    int button_bottom{0};
    bool button_pressed{false};
};

std::mutex g_windows_mutex;
std::vector<std::unique_ptr<MessageBoxWindow>> g_windows;

void DestroyWindow(MessageBoxWindow *instance)
{
    if (instance == nullptr)
    {
        return;
    }
    if (instance->window != nullptr)
    {
        XPLMDestroyWindow(instance->window);
        instance->window = nullptr;
    }
    std::lock_guard<std::mutex> lock(g_windows_mutex);
    auto it = std::find_if(g_windows.begin(), g_windows.end(), [instance](const auto &ptr) {
        return ptr.get() == instance;
    });
    if (it != g_windows.end())
    {
        g_windows.erase(it);
    }
}

int GetLineHeight()
{
    return kLineSpacing;
}

void DrawButton(const MessageBoxWindow &instance)
{
    XPLMDrawTranslucentDarkBox(
        instance.button_left,
        instance.button_top,
        instance.button_right,
        instance.button_bottom);

    const std::string label = "OK";
    const int label_width = 12; // approximate width for centering
    const int label_height = 10;
    float text_color[3] = {1.0f, 1.0f, 1.0f};
    const int text_x = instance.button_left + ((instance.button_right - instance.button_left) - label_width) / 2;
    const int text_y =
        instance.button_bottom + ((instance.button_top - instance.button_bottom) - label_height) / 2 + label_height;
    XPLMDrawString(text_color, text_x, text_y, const_cast<char *>(label.c_str()), nullptr, xplmFont_Proportional);
}

void DrawTextBlock(const std::string &text, int left, int top)
{
    float color[3] = {1.0f, 1.0f, 1.0f};
    std::istringstream stream(text);
    std::string line;
    int y = top;
    while (std::getline(stream, line))
    {
        std::string text_to_draw = line.empty() ? std::string(" ") : line;
        XPLMDrawString(color, left, y, const_cast<char *>(text_to_draw.c_str()), nullptr, xplmFont_Proportional);
        y -= GetLineHeight();
    }
}

void DrawWindowCallback(XPLMWindowID window_id, void *refcon)
{
    auto *instance = static_cast<MessageBoxWindow *>(refcon);
    if (instance == nullptr)
    {
        return;
    }

    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    XPLMGetWindowGeometry(window_id, &left, &top, &right, &bottom);
    XPLMDrawTranslucentDarkBox(left, top, right, bottom);

    float color_title[3] = {1.0f, 1.0f, 0.0f};
    const int title_x = left + kPadding;
    const int title_y = top - kPadding;
    std::string title_text = instance->title.empty() ? std::string("Message") : instance->title;
    XPLMDrawString(
        color_title,
        title_x,
        title_y,
        const_cast<char *>(title_text.c_str()),
        nullptr,
        xplmFont_Proportional);

    const int message_top = title_y - kLineSpacing;
    DrawTextBlock(instance->message, title_x, message_top);

    DrawButton(*instance);
}

int HandleMouseClickCallback(XPLMWindowID /*window_id*/, int x, int y, XPLMMouseStatus status, void *refcon)
{
    auto *instance = static_cast<MessageBoxWindow *>(refcon);
    if (instance == nullptr)
    {
        return 0;
    }
    const bool inside_button =
        (x >= instance->button_left && x <= instance->button_right && y >= instance->button_bottom &&
         y <= instance->button_top);

    if (status == xplm_MouseDown)
    {
        instance->button_pressed = inside_button;
        return instance->button_pressed ? 1 : 0;
    }
    if (status == xplm_MouseUp)
    {
        if (instance->button_pressed && inside_button)
        {
            DestroyWindow(instance);
        }
        instance->button_pressed = false;
        return inside_button ? 1 : 0;
    }
    return 0;
}

int HandleCursorCallback(XPLMWindowID /*window_id*/, int x, int y, void *refcon)
{
    auto *instance = static_cast<MessageBoxWindow *>(refcon);
    if (instance == nullptr)
    {
        return xplm_CursorDefault;
    }
    const bool inside_button =
        (x >= instance->button_left && x <= instance->button_right && y >= instance->button_bottom &&
         y <= instance->button_top);
    return inside_button ? xplm_CursorDefault : xplm_CursorDefault;
}

int HandleMouseWheelCallback(XPLMWindowID, int, int, int, int, void *)
{
    return 0;
}

void HandleKeyCallback(XPLMWindowID, char, XPLMKeyFlags, char, void *, int)
{
}

MessageBoxWindow *CreateWindowInstance(const std::string &title, const std::string &message)
{
    auto instance = std::make_unique<MessageBoxWindow>();
    instance->title = title;
    instance->message = message;

    int screen_width = 0;
    int screen_height = 0;
    XPLMGetScreenSize(&screen_width, &screen_height);
    const int left = (screen_width - kWindowWidth) / 2;
    const int right = left + kWindowWidth;
    const int bottom = (screen_height - kWindowHeight) / 2;
    const int top = bottom + kWindowHeight;

    instance->button_left = left + (kWindowWidth - kButtonWidth) / 2;
    instance->button_right = instance->button_left + kButtonWidth;
    instance->button_bottom = bottom + kPadding;
    instance->button_top = instance->button_bottom + kButtonHeight;

    XPLMCreateWindow_t params{};
    params.structSize = sizeof(params);
    params.visible = 1;
    params.drawWindowFunc = DrawWindowCallback;
    params.handleMouseClickFunc = HandleMouseClickCallback;
    params.handleKeyFunc = HandleKeyCallback;
    params.handleCursorFunc = HandleCursorCallback;
    params.handleMouseWheelFunc = HandleMouseWheelCallback;
    params.refcon = instance.get();
    params.left = left;
    params.right = right;
    params.top = top;
    params.bottom = bottom;
#if defined(XPLM300)
    params.layer = xplm_WindowLayerFloatingWindows;
#endif
#if defined(XPLM302)
    params.decorateAsFloatingWindow = 1;
#endif

    instance->window = XPLMCreateWindowEx(&params);
    if (instance->window == nullptr)
    {
        return nullptr;
    }
    XPLMSetWindowTitle(instance->window, title.c_str());

    MessageBoxWindow *raw_ptr = instance.get();
    std::lock_guard<std::mutex> lock(g_windows_mutex);
    g_windows.push_back(std::move(instance));
    return raw_ptr;
}

} // namespace

void MessageBox::ShowMessageBox(const std::string &title, const std::string &message)
{
    if (CreateWindowInstance(title, message) == nullptr)
    {
        XPLMDebugString("[VR_for_Mac] Failed to create message box window.\n");
    }
}

} // namespace vr_image_client
