#include "SettingsUI.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>

#if defined(__APPLE__)
#include <OpenGL/gl.h>
#else
#include <GL/gl.h>
#endif

namespace vr_image_client
{

namespace
{
template <typename T>
T ClampValue(T value, T min_value, T max_value)
{
    if (value < min_value)
    {
        return min_value;
    }
    if (value > max_value)
    {
        return max_value;
    }
    return value;
}

constexpr int kWindowWidth = 360;
void MarkWindowDirty(XPLMWindowID window_id)
{
    (void)window_id;
}

constexpr int kWindowHeight = 220;
constexpr int kMargin = 20;
constexpr int kSliderHeight = 8;
constexpr int kInputWidth = 60;
constexpr int kInputHeight = 24;
constexpr int kButtonWidth = 80;
constexpr int kButtonHeight = 26;
constexpr int kButtonSpacing = 10;

void DrawFilledRect(const SettingsUI::UiRect &rect, float r, float g, float b, float a)
{
    XPLMSetGraphicsState(0, 0, 0, 1, 1, 0, 0);
    glColor4f(r, g, b, a);
    glBegin(GL_QUADS);
    glVertex2i(rect.left, rect.top);
    glVertex2i(rect.right, rect.top);
    glVertex2i(rect.right, rect.bottom);
    glVertex2i(rect.left, rect.bottom);
    glEnd();
}
} // namespace

SettingsUI::SettingsUI(
    LogCallback log_callback,
    QualityCallback quality_callback,
    QueryCallback query_callback)
    : log_callback_(std::move(log_callback)),
      quality_callback_(std::move(quality_callback)),
      query_callback_(std::move(query_callback))
{
    const int initial_quality =
        query_callback_ ? query_callback_() : kMinQuality;
    pending_quality_ =
        ClampValue(initial_quality, kMinQuality, kMaxQuality);
    UpdateInputText();
}

SettingsUI::~SettingsUI()
{
    DestroyWindow();
}

void SettingsUI::Toggle()
{
    if (visible_)
    {
        Hide();
    }
    else
    {
        ShowWindow();
    }
}

void SettingsUI::Hide()
{
    if (!visible_)
    {
        return;
    }
    visible_ = false;
    ResetInteractionState();
    if (window_id_ != nullptr)
    {
        XPLMSetWindowIsVisible(window_id_, 0);
    }
    XPLMTakeKeyboardFocus(0);
}

void SettingsUI::OnPluginDisable()
{
    Hide();
}

void SettingsUI::SyncQuality(int quality)
{
    const int clamped = ClampValue(quality, kMinQuality, kMaxQuality);
    pending_quality_ = clamped;
    UpdateInputText();
    MarkWindowDirty(window_id_);
}

void SettingsUI::EnsureWindow()
{
    if (window_id_ != nullptr)
    {
        return;
    }

    XPLMCreateWindow_t params{};
    params.structSize = sizeof(params);
    params.left = 180;
    params.top = 620;
    params.right = params.left + kWindowWidth;
    params.bottom = params.top - kWindowHeight;
    params.visible = 0;
    params.drawWindowFunc = &SettingsUI::DrawDispatch;
    params.handleMouseClickFunc = &SettingsUI::MouseDispatch;
    params.handleKeyFunc = &SettingsUI::KeyDispatch;
    params.handleCursorFunc = &SettingsUI::CursorDispatch;
    params.handleMouseWheelFunc = &SettingsUI::MouseWheelDispatch;
    params.refcon = this;
#if defined(XPLM301)
    params.decorateAsFloatingWindow = xplm_WindowDecorationRoundRectangle;
#endif
#if defined(XPLM300)
    params.layer = xplm_WindowLayerFloatingWindows;
    params.handleRightClickFunc = &SettingsUI::MouseDispatch;
#endif

    window_id_ = XPLMCreateWindowEx(&params);
    if (window_id_ == nullptr)
    {
        if (log_callback_)
        {
            log_callback_("[VR_for_Mac] Unable to create settings window.");
        }
        return;
    }

    XPLMSetWindowTitle(window_id_, "VR for Mac Settings");
    XPLMSetWindowPositioningMode(window_id_, xplm_WindowPositionFree, -1);
    XPLMSetWindowResizingLimits(
        window_id_,
        kWindowWidth,
        kWindowHeight,
        kWindowWidth,
        kWindowHeight);
    int screen_left = 0;
    int screen_top = 0;
    int screen_right = 0;
    int screen_bottom = 0;
    XPLMGetScreenBoundsGlobal(&screen_left, &screen_top, &screen_right, &screen_bottom);

    const int window_left = screen_left + 160;
    const int window_right = window_left + kWindowWidth;
    int window_top = screen_top - 180;
    int window_bottom = window_top - kWindowHeight;
    if (window_bottom < screen_bottom + 40)
    {
        window_bottom = screen_bottom + 40;
        window_top = window_bottom + kWindowHeight;
    }
    XPLMSetWindowGeometry(window_id_, window_left, window_top, window_right, window_bottom);
}

void SettingsUI::DestroyWindow()
{
    if (window_id_ == nullptr)
    {
        return;
    }
    XPLMDestroyWindow(window_id_);
    window_id_ = nullptr;
}

void SettingsUI::ShowWindow()
{
    EnsureWindow();
    if (window_id_ == nullptr)
    {
        return;
    }
    if (query_callback_)
    {
        pending_quality_ =
            ClampValue(query_callback_(), kMinQuality, kMaxQuality);
        UpdateInputText();
    }
    visible_ = true;
    ResetInteractionState();
    XPLMSetWindowIsVisible(window_id_, 1);
    XPLMBringWindowToFront(window_id_);
}

void SettingsUI::DrawDispatch(XPLMWindowID window_id, void *refcon)
{
    auto *self = static_cast<SettingsUI *>(refcon);
    if (self != nullptr && window_id == self->window_id_)
    {
        self->DrawWindow();
    }
}

int SettingsUI::MouseDispatch(
    XPLMWindowID window_id,
    int x,
    int y,
    XPLMMouseStatus status,
    void *refcon)
{
    auto *self = static_cast<SettingsUI *>(refcon);
    if (self == nullptr || window_id != self->window_id_)
    {
        return 0;
    }
    return self->HandleMouse(x, y, status) ? 1 : 0;
}

void SettingsUI::KeyDispatch(
    XPLMWindowID window_id,
    char in_key,
    XPLMKeyFlags in_flags,
    char in_virtual_key,
    void *refcon,
    int losing_focus)
{
    auto *self = static_cast<SettingsUI *>(refcon);
    if (self == nullptr || window_id != self->window_id_)
    {
        return;
    }
    self->HandleKey(in_key, in_flags, in_virtual_key, losing_focus);
}

XPLMCursorStatus SettingsUI::CursorDispatch(XPLMWindowID, int, int, void *)
{
    return xplm_CursorDefault;
}

int SettingsUI::MouseWheelDispatch(
    XPLMWindowID,
    int,
    int,
    int,
    int,
    void *)
{
    return 0;
}

void SettingsUI::UpdateLayout(int left, int top, int right, int bottom)
{
    slider_track_.left = left + kMargin;
    slider_track_.right = right - kMargin - kInputWidth - 20;
    slider_track_.top = top - kMargin - 60 + (kSliderHeight / 2);
    slider_track_.bottom = slider_track_.top - kSliderHeight;

    const int slider_width =
        std::max(1, slider_track_.right - slider_track_.left);
    const double ratio =
        static_cast<double>(pending_quality_ - kMinQuality) /
        static_cast<double>(kMaxQuality - kMinQuality);
    const int knob_center =
        slider_track_.left + static_cast<int>(std::round(ratio * slider_width));
    slider_knob_.left = knob_center - 6;
    slider_knob_.right = knob_center + 6;
    slider_knob_.top = slider_track_.top + 6;
    slider_knob_.bottom = slider_track_.bottom - 6;

    input_rect_.left = slider_track_.right + 10;
    input_rect_.right = input_rect_.left + kInputWidth;
    input_rect_.top = slider_track_.top + 8;
    input_rect_.bottom = input_rect_.top - kInputHeight;

    const int button_top = bottom + kMargin + kButtonHeight;
    const int first_button_left = left + kMargin;
    button_close_.left = first_button_left;
    button_close_.right = button_close_.left + kButtonWidth;
    button_close_.bottom = button_top - kButtonHeight;
    button_close_.top = button_top;

    button_save_ = button_close_;
    button_save_.left = button_close_.right + kButtonSpacing;
    button_save_.right = button_save_.left + kButtonWidth;

    button_apply_ = button_save_;
    button_apply_.left = button_save_.right + kButtonSpacing;
    button_apply_.right = button_apply_.left + kButtonWidth;
}

void SettingsUI::DrawWindow()
{
    if (!visible_ || window_id_ == nullptr)
    {
        return;
    }
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    XPLMGetWindowGeometry(window_id_, &left, &top, &right, &bottom);
    XPLMDrawTranslucentDarkBox(left, bottom, right, top);
    UpdateLayout(left, top, right, bottom);

    float title_color[3] = {1.0f, 1.0f, 1.0f};
    XPLMDrawString(
        title_color,
        left + kMargin,
        top - kMargin - 10,
        const_cast<char *>("Settings"),
        nullptr,
        xplmFont_Basic);
    XPLMDrawString(
        title_color,
        left + kMargin,
        slider_track_.top + 18,
        const_cast<char *>("JPEG Quality"),
        nullptr,
        xplmFont_Basic);

    DrawFilledRect(slider_track_, 0.25f, 0.25f, 0.3f, 0.85f);
    DrawFilledRect(slider_knob_, 0.9f, 0.6f, 0.2f, 0.95f);

    const bool input_highlight = input_active_;
    const float input_r = input_highlight ? 0.35f : 0.25f;
    const float input_g = input_highlight ? 0.35f : 0.25f;
    const float input_b = input_highlight ? 0.4f : 0.3f;
    DrawFilledRect(input_rect_, input_r, input_g, input_b, 0.9f);

    float field_color[3] = {0.95f, 0.95f, 0.95f};
    XPLMDrawString(
        field_color,
        input_rect_.left + 6,
        input_rect_.bottom + 6,
        const_cast<char *>(input_text_.c_str()),
        nullptr,
        xplmFont_Basic);

    auto draw_button = [&](const UiRect &rect, const char *label, bool highlighted) {
        const float base_r = highlighted ? 0.45f : 0.3f;
        const float base_g = highlighted ? 0.45f : 0.3f;
        const float base_b = highlighted ? 0.5f : 0.35f;
        DrawFilledRect(rect, base_r, base_g, base_b, 0.95f);
        XPLMDrawString(
            field_color,
            rect.left + 8,
            rect.bottom + 6,
            const_cast<char *>(label),
            nullptr,
            xplmFont_Basic);
    };

    draw_button(button_close_, "Close", hot_button_ == Button::Close);
    draw_button(button_save_, "Save", hot_button_ == Button::Save);
    draw_button(button_apply_, "Apply", hot_button_ == Button::Apply);
}

bool SettingsUI::HandleMouse(int x, int y, XPLMMouseStatus status)
{
    if (window_id_ == nullptr)
    {
        return false;
    }
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    XPLMGetWindowGeometry(window_id_, &left, &top, &right, &bottom);
    UpdateLayout(left, top, right, bottom);

    if (status == xplm_MouseDown)
    {
        if (PointInRect(x, y, slider_track_))
        {
            dragging_slider_ = true;
            UpdateQualityFromSlider(x);
            return true;
        }
        if (PointInRect(x, y, input_rect_))
        {
            input_active_ = true;
            XPLMTakeKeyboardFocus(window_id_);
            return true;
        }
        input_active_ = false;
        XPLMTakeKeyboardFocus(0);
        if (PointInRect(x, y, button_close_))
        {
            hot_button_ = Button::Close;
            return true;
        }
        if (PointInRect(x, y, button_save_))
        {
            hot_button_ = Button::Save;
            return true;
        }
        if (PointInRect(x, y, button_apply_))
        {
            hot_button_ = Button::Apply;
            return true;
        }
        hot_button_ = Button::None;
        return true;
    }
    if (status == xplm_MouseDrag)
    {
        if (dragging_slider_)
        {
            UpdateQualityFromSlider(x);
        }
        return true;
    }
    if (status == xplm_MouseUp)
    {
        if (dragging_slider_)
        {
            dragging_slider_ = false;
        }
        if (hot_button_ != Button::None)
        {
            const Button pressed = hot_button_;
            hot_button_ = Button::None;
            bool inside = false;
            if (pressed == Button::Close)
            {
                inside = PointInRect(x, y, button_close_);
            }
            else if (pressed == Button::Save)
            {
                inside = PointInRect(x, y, button_save_);
            }
            else if (pressed == Button::Apply)
            {
                inside = PointInRect(x, y, button_apply_);
            }
            if (inside)
            {
                if (pressed == Button::Close)
                {
                    Hide();
                }
                else if (pressed == Button::Save)
                {
                    ApplyPending(Action::Save);
                }
                else if (pressed == Button::Apply)
                {
                    ApplyPending(Action::Apply);
                }
            }
        }
        return true;
    }
    return true;
}

void SettingsUI::HandleKey(char in_key, XPLMKeyFlags in_flags, char in_virtual_key, int losing_focus)
{
    if (!visible_ || !input_active_ || (in_flags & xplm_DownFlag) == 0)
    {
        return;
    }
    if (losing_focus != 0)
    {
        input_active_ = false;
        UpdateInputText();
        XPLMTakeKeyboardFocus(0);
        return;
    }
    if (in_virtual_key == XPLM_VK_ESCAPE)
    {
        input_active_ = false;
        UpdateInputText();
        XPLMTakeKeyboardFocus(0);
        return;
    }
    if (in_virtual_key == XPLM_VK_RETURN || in_virtual_key == XPLM_VK_NUMPAD_ENT)
    {
        HandleTextCommit();
        input_active_ = false;
        XPLMTakeKeyboardFocus(0);
        return;
    }
    if (in_virtual_key == XPLM_VK_BACK || in_virtual_key == XPLM_VK_DELETE || in_key == 8)
    {
        if (!input_text_.empty())
        {
            input_text_.pop_back();
            MarkWindowDirty(window_id_);
        }
        return;
    }
    if (in_virtual_key == XPLM_VK_TAB)
    {
        HandleTextCommit();
        input_active_ = false;
        XPLMTakeKeyboardFocus(0);
        return;
    }
    if (std::isdigit(static_cast<unsigned char>(in_key)) && input_text_.size() < 3)
    {
        input_text_.push_back(in_key);
        MarkWindowDirty(window_id_);
    }
}

void SettingsUI::HandleTextCommit()
{
    if (input_text_.empty())
    {
        UpdateInputText();
        return;
    }
    int parsed = pending_quality_;
    try
    {
        parsed = std::stoi(input_text_);
    }
    catch (...)
    {
        parsed = pending_quality_;
    }
    pending_quality_ = ClampValue(parsed, kMinQuality, kMaxQuality);
    UpdateInputText();
}

void SettingsUI::ApplyPending(Action action)
{
    if (input_active_)
    {
        HandleTextCommit();
        input_active_ = false;
        XPLMTakeKeyboardFocus(0);
    }
    if (quality_callback_)
    {
        quality_callback_(pending_quality_, action);
    }
    if (action == Action::Save)
    {
        Hide();
    }
}

void SettingsUI::UpdateInputText()
{
    input_text_ = std::to_string(pending_quality_);
    MarkWindowDirty(window_id_);
}

void SettingsUI::UpdateQualityFromSlider(int x)
{
    const int span = slider_track_.right - slider_track_.left;
    if (span <= 0)
    {
        return;
    }
    const double ratio =
        ClampValue(
            static_cast<double>(x - slider_track_.left) / static_cast<double>(span),
            0.0,
            1.0);
    const int value = kMinQuality +
        static_cast<int>(std::round(ratio * (kMaxQuality - kMinQuality)));
    if (value != pending_quality_)
    {
        pending_quality_ = ClampValue(value, kMinQuality, kMaxQuality);
        UpdateInputText();
    }
}

void SettingsUI::ResetInteractionState()
{
    dragging_slider_ = false;
    input_active_ = false;
    hot_button_ = Button::None;
    XPLMTakeKeyboardFocus(0);
}

bool SettingsUI::PointInRect(int x, int y, const UiRect &rect)
{
    return x >= rect.left && x <= rect.right && y <= rect.top && y >= rect.bottom;
}

} // namespace vr_image_client
