#pragma once

#include "XPLMDisplay.h"
#include "XPLMGraphics.h"

#include <functional>
#include <string>

namespace vr_image_client
{

class SettingsUI
{
public:
    enum class Action
    {
        Apply,
        Save
    };

    using LogCallback = std::function<void(const std::string &)>;
    using QualityCallback = std::function<void(int, Action)>;
    using QueryCallback = std::function<int(void)>;

    static constexpr int kMinQuality = 30;
    static constexpr int kMaxQuality = 100;

    SettingsUI(LogCallback log_callback, QualityCallback quality_callback, QueryCallback query_callback);
    ~SettingsUI();

    void Toggle();
    void Hide();
    void OnPluginDisable();
    void SyncQuality(int quality);

    struct UiRect
    {
        int left{0};
        int right{0};
        int top{0};
        int bottom{0};
    };

private:

    enum class Button
    {
        None,
        Close,
        Save,
        Apply
    };

    void EnsureWindow();
    void DestroyWindow();
    void ShowWindow();
    void UpdateLayout(int left, int top, int right, int bottom);
    void DrawWindow();
    bool HandleMouse(int x, int y, XPLMMouseStatus status);
    void HandleKey(char in_key, XPLMKeyFlags in_flags, char in_virtual_key, int losing_focus);
    void HandleTextCommit();
    void ApplyPending(Action action);
    void UpdateInputText();
    void UpdateQualityFromSlider(int x);
    void ResetInteractionState();

    static void DrawDispatch(XPLMWindowID window_id, void *refcon);
    static int MouseDispatch(XPLMWindowID window_id, int x, int y, XPLMMouseStatus status, void *refcon);
    static void KeyDispatch(
        XPLMWindowID window_id,
        char in_key,
        XPLMKeyFlags in_flags,
        char in_virtual_key,
        void *refcon,
        int losing_focus);
    static XPLMCursorStatus CursorDispatch(XPLMWindowID window_id, int x, int y, void *refcon);
    static int MouseWheelDispatch(
        XPLMWindowID window_id,
        int x,
        int y,
        int wheel,
        int clicks,
        void *refcon);

    static bool PointInRect(int x, int y, const UiRect &rect);

    LogCallback log_callback_;
    QualityCallback quality_callback_;
    QueryCallback query_callback_;

    XPLMWindowID window_id_{nullptr};
    bool visible_{false};
    bool dragging_slider_{false};
    bool input_active_{false};

    UiRect slider_track_{};
    UiRect slider_knob_{};
    UiRect input_rect_{};
    UiRect button_close_{};
    UiRect button_save_{};
    UiRect button_apply_{};

    Button hot_button_{Button::None};
    int pending_quality_{kMinQuality};
    std::string input_text_;
};

} // namespace vr_image_client
