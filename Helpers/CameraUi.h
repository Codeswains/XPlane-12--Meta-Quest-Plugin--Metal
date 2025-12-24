#pragma once

#include "XPLMDisplay.h"

#include "CameraControl.h"

#include <array>
#include <functional>
#include <string>

namespace vr_image_client
{

class CameraUi
{
public:
    static constexpr int kFieldCount = 6;

    enum class ApplySource
    {
        CameraValues,
        ServerValues
    };

    using ApplyCallback = std::function<bool(const CameraTarget &, ApplySource)>;
    using LogCallback = std::function<void(const std::string &)>;

    CameraUi(LogCallback logger, ApplyCallback apply_callback);
    ~CameraUi();

    void Initialize();
    void Shutdown();

    void Toggle();
    void Hide();
    void OnPluginDisable();

    void SyncCameraTarget(const CameraTarget &target, bool force_strings = false);
    void SyncServerTarget(const CameraTarget &target, bool force_strings = false);

private:
    void EnsureWindow();
    void DestroyWindow();
    void ShowWindow();
    void UpdateLayout(int left, int top, int right, int bottom);
    void DrawWindow(XPLMWindowID window);

    bool HandleMouseClick(int x, int y, XPLMMouseStatus status);
    void HandleKey(char inKey, XPLMKeyFlags inFlags, char inVirtualKey, int losing_focus);
    int HandleMouseWheel(int x, int y, int wheel, int clicks);

    void SetActiveField(int combined_index);
    void ResetActiveField();
    void ReparseField(int category, int local_index);
    bool CollectValues(
        const std::array<std::string, 6> &strings,
        std::array<float, 6> &values,
        std::array<bool, 6> &validity);

    void ApplyCameraValues();
    void ApplyServerValues();

    void UpdateCameraStrings(const CameraTarget &target, bool force_strings);
    void UpdateServerStrings(const CameraTarget &target, bool force_strings);

    static constexpr int kTotalFields = kFieldCount * 2;
    static constexpr int kWindowWidth = 460;
    static constexpr int kWindowHeight = 260;
    static constexpr int kFieldHeight = 22;
    static constexpr int kFieldLabelWidth = 60;
    static constexpr int kFieldInputWidth = 140;
    static constexpr int kColumnSpacing = 40;
    static constexpr int kMargin = 12;
    static constexpr int kButtonHeight = 24;
    static constexpr int kButtonWidth = 120;

    static constexpr int CombineFieldIndex(int category, int index)
    {
        return category * kFieldCount + index;
    }

    static constexpr int FieldCategoryFromIndex(int combined_index)
    {
        return combined_index >= 0 ? combined_index / kFieldCount : -1;
    }

    static constexpr int FieldLocalIndexFromIndex(int combined_index)
    {
        return combined_index >= 0 ? combined_index % kFieldCount : -1;
    }

    static std::string FormatFloat(float value);
    static bool TryParseFloat(const std::string &text, float &out_value);
    static void TargetToValues(const CameraTarget &target, std::array<float, kFieldCount> &out_values);
    static CameraTarget ValuesToTarget(const std::array<float, kFieldCount> &values);

    static void DrawLabel(int x, int y, const char *text);
    struct UiRect
    {
        int left{0};
        int top{0};
        int right{0};
        int bottom{0};
    };
    static void DrawField(const UiRect &rect, const std::string &value, bool active, bool valid);
    static void DrawButton(const UiRect &rect, const char *text);
    static bool IsPointInRect(int x, int y, const UiRect &rect);

    static void DrawDispatch(XPLMWindowID window_id, void *refcon);
    static int MouseDispatch(XPLMWindowID window_id, int x, int y, XPLMMouseStatus status, void *refcon);
    static int RightMouseDispatch(XPLMWindowID window_id, int x, int y, XPLMMouseStatus status, void *refcon);
    static void KeyDispatch(
        XPLMWindowID window_id,
        char inKey,
        XPLMKeyFlags inFlags,
        char inVirtualKey,
        void *refcon,
        int losingFocus);
    static XPLMCursorStatus CursorDispatch(XPLMWindowID window_id, int x, int y, void *refcon);
    static int MouseWheelDispatch(XPLMWindowID window_id, int x, int y, int wheel, int clicks, void *refcon);

    LogCallback logger_;
    ApplyCallback apply_callback_;

    XPLMWindowID window_id_{nullptr};
    bool visible_{false};

    CameraTarget camera_target_{};
    CameraTarget server_target_{};
    bool has_camera_target_{false};
    bool has_server_target_{false};

    std::array<std::string, kFieldCount> camera_field_text_{};
    std::array<std::string, kFieldCount> server_field_text_{};
    std::array<float, kFieldCount> camera_field_values_{};
    std::array<float, kFieldCount> server_field_values_{};
    std::array<bool, kFieldCount> camera_field_valid_{};
    std::array<bool, kFieldCount> server_field_valid_{};

    std::array<UiRect, kTotalFields> field_rects_{};
    std::array<int, kFieldCount> baseline_y_{};
    UiRect button_camera_{};
    UiRect button_server_{};
    UiRect button_close_{};
    int camera_label_x_{0};
    int server_label_x_{0};
    int header_y_{0};

    int active_field_{-1};
};

} // namespace vr_image_client
