#include "Analytics.h"

#include <fstream>
#include <iomanip>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <cstdio>
#include <sys/sysctl.h>
#include <uuid/uuid.h>

#include <curl/curl.h>

#include "LogBuffer.h"
#include "Utils.h"
#include "XPLMPlugin.h"

namespace vr_image_client
{
namespace
{
} // namespace
void Analytics::Initialize()
{
}


void Analytics::Log(const std::string &event_name)
{
    Log(event_name, {});
}

void Analytics::Log(const std::string &event_name, const std::map<std::string, std::string> &properties)
{
    WriteToPluginLog("[Analytics] \n");
}

} // namespace vr_image_client
