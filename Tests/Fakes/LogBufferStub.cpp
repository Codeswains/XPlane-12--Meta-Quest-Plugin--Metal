#include "LogBuffer.h"

namespace vr_image_client
{

void LogBuffer::Push(const std::string &message)
{
    std::lock_guard<std::mutex> lock(mutex_);
    queue_.push_back(message);
}

void LogBuffer::Flush()
{
    std::lock_guard<std::mutex> lock(mutex_);
    queue_.clear();
}

void InitializePluginLog()
{
}

void WriteToPluginLog(const std::string &message)
{
    (void)message;
}

void WriteToPluginLog(const char *message)
{
    (void)message;
}

} // namespace vr_image_client
