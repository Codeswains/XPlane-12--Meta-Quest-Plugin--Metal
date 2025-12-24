#pragma once

#include <deque>
#include <mutex>
#include <string>

namespace vr_image_client
{

class LogBuffer
{
public:
    void Push(const std::string &message);
    void Flush();

private:
    std::mutex mutex_;
    std::deque<std::string> queue_;
};

void InitializePluginLog();
void WriteToPluginLog(const std::string &message);
void WriteToPluginLog(const char *message);

} // namespace vr_image_client
