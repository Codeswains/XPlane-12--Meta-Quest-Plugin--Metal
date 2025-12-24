#pragma once

#include <map>
#include <string>

namespace vr_image_client
{

class Analytics
{
public:
    static void Initialize();
    static void Log(const std::string &event_name);
    static void Log(const std::string &event_name, const std::map<std::string, std::string> &properties);
};

} // namespace vr_image_client

