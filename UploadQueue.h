#pragma once

#include <cstddef>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#include "LogBuffer.h"
#include "Helpers/ImageEncoding.h"

namespace vr_image_client
{

class UploadQueue
{
public:
    explicit UploadQueue(std::size_t max_size);
    ~UploadQueue();

    void Start();
    void Stop();

    void Enqueue(EncodedImage payload, LogBuffer &logs);
    void SetUploader(std::function<void(const EncodedImage &)> uploader);
    void SetDropCallback(std::function<void()> drop_callback);

private:
    void WorkerLoop();

    std::mutex mutex_;
    std::condition_variable cond_;
    std::deque<EncodedImage> queue_;
    std::function<void(const EncodedImage &)> uploader_;
    std::function<void()> drop_callback_;
    std::thread worker_;
    bool stop_requested_{false};
    std::size_t max_size_{0};
};

} // namespace vr_image_client
