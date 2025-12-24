#include "CameraUi.h"

#include "XPLMDisplay.h"
#include "XPLMGraphics.h"
#include "XPLMUtilities.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace vr_image_client
{

namespace
{
constexpr const char *kFieldLabels[CameraUi::kFieldCount] = {"X", "Y", "Z", "Roll", "Pitch", "Yaw"};
} // namespace

CameraUi::CameraUi(LogCallback logger, ApplyCallback apply_callback)
    : logger_(std::move(logger)),
      apply_callback_(std::move(apply_callback))
{
    Initialize();
}

CameraUi::~CameraUi()
{
    Shutdown();
}

void CameraUi::Initialize()
{
    const std::string default_text = FormatFloat(0.0f);
    for (int i = 0; i < kFieldCount; ++i)
    {
        const std::size_t idx = static_cast<std::size_t>(i);
        camera_field_text_[idx] = default_text;
        server_field_text_[idx] = default_text;
        camera_field_values_[idx] = 0.0f;
        server_field_values_[idx] = 0.0f;
        camera_field_valid_[idx] = true;
        server_field_valid_[idx] = true;
        baseline_y_[idx] = 0;
    }
    for (auto &rect : field_rects_)
    {
        rect.left = rect.right = rect.top = rect.bottom = 0;
    }
    button_camera_ = {};
    button_server_ = {};
    button_close_ = {};
    camera_label_x_ = 0;
    server_label_x_ = 0;
    header_y_ = 0;
    active_field_ = -1;
    has_camera_target_ = false;
    has_server_target_ = false;
    visible_ = false;
}

void CameraUi::Shutdown()
{
    Hide();
    DestroyWindow();
}

void CameraUi::Toggle()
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

void CameraUi::Hide()
{
    if (!visible_)
    {
        return;
    }
    visible_ = false;
    ResetActiveField();
    if (window_id_ != nullptr)
    {
        XPLMSetWindowIsVisible(window_id_, 0);
    }
}

void CameraUi::OnPluginDisable()
{
    Hide();
}

void CameraUi::SyncCameraTarget(const CameraTarget &target, bool force_strings)
{
    camera_target_ = target;
    has_camera_target_ = true;
    UpdateCameraStrings(target, force_strings);
}

void CameraUi::SyncServerTarget(const CameraTarget &target, bool force_strings)
{
    server_target_ = target;
    has_server_target_ = true;
    UpdateServerStrings(target, force_strings);
}

void CameraUi::EnsureWindow()
{
    if (window_id_ != nullptr)
    {
        return;
    }

    XPLMCreateWindow_t params{};
    params.structSize = sizeof(params);
    params.left = 120;
    params.top = 640;
    params.right = params.left + kWindowWidth;
    params.bottom = params.top - kWindowHeight;
    params.visible = 0;
    params.drawWindowFunc = &CameraUi::DrawDispatch;
    params.handleMouseClickFunc = &CameraUi::MouseDispatch;
    params.handleKeyFunc = &CameraUi::KeyDispatch;
    params.handleCursorFunc = &CameraUi::CursorDispatch;
    params.handleMouseWheelFunc = &CameraUi::MouseWheelDispatch;
    params.refcon = this;
#if defined(XPLM301)
    params.decorateAsFloatingWindow = xplm_WindowDecorationRoundRectangle;
#endif
#if defined(XPLM300)
    params.layer = xplm_WindowLayerFloatingWindows;
    params.handleRightClickFunc = &CameraUi::RightMouseDispatch;
#endif

    window_id_ = XPLMCreateWindowEx(&params);
    if (window_id_ == nullptr)
    {
        if (logger_)
        {
            logger_("[VR_for_Mac] Unable to create camera UI window.");
        }
        return;
    }

    XPLMSetWindowTitle(window_id_, "VR for Mac Camera");
    XPLMSetWindowPositioningMode(window_id_, xplm_WindowPositionFree, -1);
    XPLMSetWindowResizingLimits(window_id_, kWindowWidth, kWindowHeight, kWindowWidth, kWindowHeight);
    int screen_left = 0;
    int screen_top = 0;
    int screen_right = 0;
    int screen_bottom = 0;
    XPLMGetScreenBoundsGlobal(&screen_left, &screen_top, &screen_right, &screen_bottom);

    int window_top = screen_top - 200;
    int window_bottom = window_top - kWindowHeight;
    const int minimum_bottom = screen_bottom + 40;
    if (window_bottom < minimum_bottom)
    {
        window_bottom = minimum_bottom;
        window_top = window_bottom + kWindowHeight;
    }
    const int window_left = screen_left + 120;
    const int window_right = window_left + kWindowWidth;
    XPLMSetWindowGeometry(window_id_, window_left, window_top, window_right, window_bottom);
}

void CameraUi::DestroyWindow()
{
    if (window_id_ == nullptr)
    {
        return;
    }
    XPLMDestroyWindow(window_id_);
    window_id_ = nullptr;
}

void CameraUi::ShowWindow()
{
    EnsureWindow();
    if (window_id_ == nullptr)
    {
        return;
    }
    if (!visible_)
    {
        visible_ = true;
        if (has_camera_target_)
        {
            UpdateCameraStrings(camera_target_, true);
        }
        if (has_server_target_)
        {
            UpdateServerStrings(server_target_, true);
        }
    }
    XPLMSetWindowIsVisible(window_id_, 1);
}

void CameraUi::UpdateLayout(int left, int top, int right, int bottom)
{
    const int column1_label_left = left + kMargin;
    const int column1_field_left = column1_label_left + kFieldLabelWidth;
    const int column1_field_right = column1_field_left + kFieldInputWidth;
    const int column2_label_left = column1_field_right + kColumnSpacing;
    const int column2_field_left = column2_label_left + kFieldLabelWidth;
    const int column2_field_right = column2_field_left + kFieldInputWidth;

    camera_label_x_ = column1_label_left;
    server_label_x_ = column2_label_left;
    header_y_ = top - kMargin - 8;

    const int row_spacing = kFieldHeight + 6;
    int current_top = top - kMargin - 24;
    for (int i = 0; i < kFieldCount; ++i)
    {
        UiRect camera_rect{};
        camera_rect.left = column1_field_left;
        camera_rect.right = column1_field_right;
        camera_rect.top = current_top;
        camera_rect.bottom = current_top - kFieldHeight;
        field_rects_[CombineFieldIndex(0, i)] = camera_rect;

        UiRect server_rect{};
        server_rect.left = column2_field_left;
        server_rect.right = column2_field_right;
        server_rect.top = current_top;
        server_rect.bottom = current_top - kFieldHeight;
        field_rects_[CombineFieldIndex(1, i)] = server_rect;

        baseline_y_[static_cast<std::size_t>(i)] = camera_rect.bottom + 6;
        current_top -= row_spacing;
    }

    const int button_bottom = bottom + kMargin;
    const int button_top = button_bottom + kButtonHeight;
    button_camera_.left = column1_label_left;
    button_camera_.right = column1_label_left + kButtonWidth;
    button_camera_.bottom = button_bottom;
    button_camera_.top = button_top;

    button_server_.left = column2_label_left;
    button_server_.right = column2_label_left + kButtonWidth;
    button_server_.bottom = button_bottom;
    button_server_.top = button_top;

    button_close_.right = right - kMargin;
    button_close_.left = button_close_.right - 70;
    button_close_.top = top - kMargin / 2;
    button_close_.bottom = button_close_.top - kButtonHeight;
}

void CameraUi::DrawWindow(XPLMWindowID window)
{
    if (!visible_)
    {
        return;
    }
    int left = 0;
    int right = 0;
    int top = 0;
    int bottom = 0;
    XPLMGetWindowGeometry(window, &left, &top, &right, &bottom);
    XPLMDrawTranslucentDarkBox(left, bottom, right, top);
    UpdateLayout(left, top, right, bottom);

    float header_color[3] = {1.0f, 1.0f, 1.0f};
    XPLMDrawString(
        header_color,
        camera_label_x_,
        header_y_,
        const_cast<char *>("Camera (editable offsets)"),
        nullptr,
        xplmFont_Basic);
    XPLMDrawString(
        header_color,
        server_label_x_,
        header_y_,
        const_cast<char *>("Server (last received)"),
        nullptr,
        xplmFont_Basic);

    for (int i = 0; i < kFieldCount; ++i)
    {
        const int baseline = baseline_y_[static_cast<std::size_t>(i)];
        DrawLabel(camera_label_x_, baseline, kFieldLabels[i]);
        DrawLabel(server_label_x_, baseline, kFieldLabels[i]);

        const auto &camera_rect = field_rects_[CombineFieldIndex(0, i)];
        const auto &server_rect = field_rects_[CombineFieldIndex(1, i)];
        const bool camera_active =
            active_field_ >= 0 && FieldCategoryFromIndex(active_field_) == 0 &&
            FieldLocalIndexFromIndex(active_field_) == i;
        const bool server_active =
            active_field_ >= 0 && FieldCategoryFromIndex(active_field_) == 1 &&
            FieldLocalIndexFromIndex(active_field_) == i;

        DrawField(
            camera_rect,
            camera_field_text_[static_cast<std::size_t>(i)],
            camera_active,
            camera_field_valid_[static_cast<std::size_t>(i)]);
        DrawField(
            server_rect,
            server_field_text_[static_cast<std::size_t>(i)],
            server_active,
            server_field_valid_[static_cast<std::size_t>(i)]);
    }

    DrawButton(button_camera_, "Apply Camera");
    DrawButton(button_server_, "Apply Server");
    DrawButton(button_close_, "Close");
}

bool CameraUi::HandleMouseClick(int x, int y, XPLMMouseStatus status)
{
    if (window_id_ == nullptr)
    {
        return true;
    }

    int left = 0;
    int right = 0;
    int top = 0;
    int bottom = 0;
    XPLMGetWindowGeometry(window_id_, &left, &top, &right, &bottom);
    UpdateLayout(left, top, right, bottom);

    if (status == xplm_MouseDown)
    {
        for (int category = 0; category < 2; ++category)
        {
            for (int idx = 0; idx < kFieldCount; ++idx)
            {
                const auto &rect = field_rects_[CombineFieldIndex(category, idx)];
                if (IsPointInRect(x, y, rect))
                {
                    SetActiveField(CombineFieldIndex(category, idx));
                    return true;
                }
            }
        }
        if (IsPointInRect(x, y, button_camera_))
        {
            ApplyCameraValues();
            return true;
        }
        if (IsPointInRect(x, y, button_server_))
        {
            ApplyServerValues();
            return true;
        }
        if (IsPointInRect(x, y, button_close_))
        {
            Hide();
            return true;
        }
        ResetActiveField();
        return true;
    }
    if (status == xplm_MouseUp || status == xplm_MouseDrag)
    {
        return true;
    }
    return true;
}

void CameraUi::HandleKey(char inKey, XPLMKeyFlags inFlags, char inVirtualKey, int losing_focus)
{
    if ((inFlags & xplm_DownFlag) == 0)
    {
        return;
    }
    if (losing_focus != 0)
    {
        ResetActiveField();
        return;
    }
    if (active_field_ < 0)
    {
        return;
    }
    const int category = FieldCategoryFromIndex(active_field_);
    int local_index = FieldLocalIndexFromIndex(active_field_);
    auto &strings = (category == 0) ? camera_field_text_ : server_field_text_;

    if (inVirtualKey == XPLM_VK_ESCAPE)
    {
        ResetActiveField();
        return;
    }
    if (inVirtualKey == XPLM_VK_TAB)
    {
        ReparseField(category, local_index);
        const int next_index = (local_index + 1) % kFieldCount;
        SetActiveField(CombineFieldIndex(category, next_index));
        return;
    }
    if (inVirtualKey == XPLM_VK_RETURN || inVirtualKey == XPLM_VK_NUMPAD_ENT)
    {
        ReparseField(category, local_index);
        const int next_index = (local_index + 1) % kFieldCount;
        SetActiveField(CombineFieldIndex(category, next_index));
        return;
    }
    if (inVirtualKey == XPLM_VK_BACK || inKey == 8)
    {
        auto &text = strings[static_cast<std::size_t>(local_index)];
        if (!text.empty())
        {
            text.pop_back();
        }
        ReparseField(category, local_index);
        return;
    }
    if (inVirtualKey == XPLM_VK_DELETE)
    {
        strings[static_cast<std::size_t>(local_index)].clear();
        ReparseField(category, local_index);
        return;
    }
    if (inKey >= 32 && inKey <= 126)
    {
        const char ch = inKey;
        if ((ch >= '0' && ch <= '9') || ch == '.' || ch == '-' || ch == '+')
        {
            auto &text = strings[static_cast<std::size_t>(local_index)];
            if (static_cast<int>(text.size()) >= 24)
            {
                return;
            }
            if ((ch == '-' || ch == '+') && !text.empty())
            {
                return;
            }
            text.push_back(ch);
            ReparseField(category, local_index);
        }
    }
}

int CameraUi::HandleMouseWheel(int /*x*/, int /*y*/, int /*wheel*/, int /*clicks*/)
{
    return 1;
}

void CameraUi::SetActiveField(int combined_index)
{
    if (combined_index < 0)
    {
        ResetActiveField();
        return;
    }
    active_field_ = combined_index;
    if (window_id_ != nullptr)
    {
        XPLMTakeKeyboardFocus(window_id_);
    }
}

void CameraUi::ResetActiveField()
{
    active_field_ = -1;
    XPLMTakeKeyboardFocus(0);
}

void CameraUi::ReparseField(int category, int local_index)
{
    auto &strings = (category == 0) ? camera_field_text_ : server_field_text_;
    auto &values = (category == 0) ? camera_field_values_ : server_field_values_;
    auto &validity = (category == 0) ? camera_field_valid_ : server_field_valid_;
    float parsed = 0.0f;
    if (TryParseFloat(strings[static_cast<std::size_t>(local_index)], parsed))
    {
        values[static_cast<std::size_t>(local_index)] = parsed;
        validity[static_cast<std::size_t>(local_index)] = true;
    }
    else
    {
        validity[static_cast<std::size_t>(local_index)] = false;
    }
}

bool CameraUi::CollectValues(
    const std::array<std::string, kFieldCount> &strings,
    std::array<float, kFieldCount> &values,
    std::array<bool, kFieldCount> &validity)
{
    bool all_valid = true;
    for (int i = 0; i < kFieldCount; ++i)
    {
        const std::size_t idx = static_cast<std::size_t>(i);
        float parsed = 0.0f;
        if (TryParseFloat(strings[idx], parsed))
        {
            values[idx] = parsed;
            validity[idx] = true;
        }
        else
        {
            validity[idx] = false;
            all_valid = false;
        }
    }
    return all_valid;
}

void CameraUi::ApplyCameraValues()
{
    if (!apply_callback_)
    {
        return;
    }
    if (!CollectValues(camera_field_text_, camera_field_values_, camera_field_valid_))
    {
        if (logger_)
        {
            logger_("[VR_for_Mac] Camera values contain invalid input; update aborted.");
        }
        return;
    }
    const CameraTarget target = ValuesToTarget(camera_field_values_);
    if (apply_callback_(target, ApplySource::CameraValues))
    {
        camera_target_ = target;
        has_camera_target_ = true;
        UpdateCameraStrings(target, true);
    }
}

void CameraUi::ApplyServerValues()
{
    if (!apply_callback_)
    {
        return;
    }
    if (!CollectValues(server_field_text_, server_field_values_, server_field_valid_))
    {
        if (logger_)
        {
            logger_("[VR_for_Mac] Server values contain invalid input; update aborted.");
        }
        return;
    }
    const CameraTarget target = ValuesToTarget(server_field_values_);
    if (apply_callback_(target, ApplySource::ServerValues))
    {
        server_target_ = target;
        has_server_target_ = true;
        UpdateServerStrings(target, true);
    }
}

void CameraUi::UpdateCameraStrings(const CameraTarget &target, bool force_strings)
{
    std::array<float, kFieldCount> values{};
    TargetToValues(target, values);
    for (int i = 0; i < kFieldCount; ++i)
    {
        const std::size_t idx = static_cast<std::size_t>(i);
        camera_field_values_[idx] = values[idx];
        const bool is_active =
            active_field_ >= 0 && FieldCategoryFromIndex(active_field_) == 0 &&
            FieldLocalIndexFromIndex(active_field_) == i;
        if (force_strings || !is_active)
        {
            camera_field_text_[idx] = FormatFloat(values[idx]);
        }
        camera_field_valid_[idx] = true;
    }
}

void CameraUi::UpdateServerStrings(const CameraTarget &target, bool force_strings)
{
    std::array<float, kFieldCount> values{};
    TargetToValues(target, values);
    for (int i = 0; i < kFieldCount; ++i)
    {
        const std::size_t idx = static_cast<std::size_t>(i);
        server_field_values_[idx] = values[idx];
        const bool is_active =
            active_field_ >= 0 && FieldCategoryFromIndex(active_field_) == 1 &&
            FieldLocalIndexFromIndex(active_field_) == i;
        if (force_strings || !is_active)
        {
            server_field_text_[idx] = FormatFloat(values[idx]);
        }
        server_field_valid_[idx] = true;
    }
}

std::string CameraUi::FormatFloat(float value)
{
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.3f", static_cast<double>(value));
    return std::string(buffer);
}

bool CameraUi::TryParseFloat(const std::string &text, float &out_value)
{
    const auto first = text.find_first_not_of(" \t");
    if (first == std::string::npos)
    {
        return false;
    }
    const auto last = text.find_last_not_of(" \t");
    const std::string trimmed = text.substr(first, last - first + 1);
    try
    {
        std::size_t consumed = 0;
        const float parsed = static_cast<float>(std::stof(trimmed, &consumed));
        if (consumed != trimmed.size())
        {
            return false;
        }
        out_value = parsed;
        return true;
    }
    catch (...)
    {
        return false;
    }
}

void CameraUi::TargetToValues(const CameraTarget &target, std::array<float, kFieldCount> &out_values)
{
    out_values[0] = target.position[0];
    out_values[1] = target.position[1];
    out_values[2] = target.position[2];
    out_values[3] = target.orientation[2];
    out_values[4] = target.orientation[0];
    out_values[5] = target.orientation[1];
}

CameraTarget CameraUi::ValuesToTarget(const std::array<float, kFieldCount> &values)
{
    CameraTarget target;
    target.position[0] = values[0];
    target.position[1] = values[1];
    target.position[2] = values[2];
    target.orientation[0] = values[4];
    target.orientation[1] = values[5];
    target.orientation[2] = values[3];
    return target;
}

void CameraUi::DrawLabel(int x, int y, const char *text)
{
    float color[3] = {0.9f, 0.9f, 0.9f};
    XPLMDrawString(color, x, y, const_cast<char *>(text), nullptr, xplmFont_Basic);
}

void CameraUi::DrawField(const UiRect &rect, const std::string &value, bool active, bool valid)
{
    XPLMDrawTranslucentDarkBox(rect.left - 2, rect.bottom - 2, rect.right + 2, rect.top + 2);
    std::string display(value);
    if (active)
    {
        display.push_back('|');
    }
    float color[3] = {1.0f, 1.0f, 1.0f};
    if (!valid)
    {
        color[0] = 1.0f;
        color[1] = 0.4f;
        color[2] = 0.4f;
    }
    else if (active)
    {
        color[0] = 0.6f;
        color[1] = 0.9f;
        color[2] = 1.0f;
    }
    const int text_x = rect.left + 6;
    const int text_y = rect.bottom + 6;
    XPLMDrawString(color, text_x, text_y, const_cast<char *>(display.c_str()), nullptr, xplmFont_Basic);
}

void CameraUi::DrawButton(const UiRect &rect, const char *text)
{
    XPLMDrawTranslucentDarkBox(rect.left, rect.bottom, rect.right, rect.top);
    float color[3] = {0.85f, 0.93f, 1.0f};
    const int text_x = rect.left + 10;
    const int text_y = rect.bottom + 6;
    XPLMDrawString(color, text_x, text_y, const_cast<char *>(text), nullptr, xplmFont_Basic);
}

bool CameraUi::IsPointInRect(int x, int y, const UiRect &rect)
{
    return x >= rect.left && x <= rect.right && y >= rect.bottom && y <= rect.top;
}

void CameraUi::DrawDispatch(XPLMWindowID window_id, void *refcon)
{
    auto *self = static_cast<CameraUi *>(refcon);
    if (self != nullptr)
    {
        self->DrawWindow(window_id);
    }
}

int CameraUi::MouseDispatch(XPLMWindowID window_id, int x, int y, XPLMMouseStatus status, void *refcon)
{
    auto *self = static_cast<CameraUi *>(refcon);
    if (self == nullptr)
    {
        return 1;
    }
    (void)window_id;
    return self->HandleMouseClick(x, y, status) ? 1 : 0;
}

int CameraUi::RightMouseDispatch(XPLMWindowID window_id, int x, int y, XPLMMouseStatus status, void *refcon)
{
    return MouseDispatch(window_id, x, y, status, refcon);
}

void CameraUi::KeyDispatch(
    XPLMWindowID window_id,
    char inKey,
    XPLMKeyFlags inFlags,
    char inVirtualKey,
    void *refcon,
    int losingFocus)
{
    auto *self = static_cast<CameraUi *>(refcon);
    if (self == nullptr)
    {
        return;
    }
    (void)window_id;
    self->HandleKey(inKey, inFlags, inVirtualKey, losingFocus);
}

XPLMCursorStatus CameraUi::CursorDispatch(XPLMWindowID window_id, int /*x*/, int /*y*/, void *refcon)
{
    (void)window_id;
    (void)refcon;
    return xplm_CursorArrow;
}

int CameraUi::MouseWheelDispatch(XPLMWindowID window_id, int x, int y, int wheel, int clicks, void *refcon)
{
    auto *self = static_cast<CameraUi *>(refcon);
    if (self == nullptr)
    {
        return 1;
    }
    (void)window_id;
    return self->HandleMouseWheel(x, y, wheel, clicks);
}

} // namespace vr_image_client
