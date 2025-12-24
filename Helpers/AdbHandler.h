#pragma once

#include <functional>
#include <string>

namespace vr_image_client
{

constexpr bool kUseAdbToTalkToVr = true;

class AdbHandler
{
public:
    using LogFn = std::function<void(const std::string &)>;

    static void EnsureAdbReady(const LogFn &log_fn);
};

} // namespace vr_image_client

