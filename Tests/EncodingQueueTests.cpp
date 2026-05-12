#include "EncodingQueue.h"

#include <catch2/catch_test_macros.hpp>

#include <condition_variable>
#include <mutex>
#include <vector>

namespace vr_image_client
{
namespace
{

RawFrame MakeFrame(unsigned char marker)
{
    RawFrame frame;
    frame.width = 1;
    frame.height = 1;
    frame.rgb = {marker, static_cast<unsigned char>(marker + 1), static_cast<unsigned char>(marker + 2)};
    return frame;
}

class ReceivedFrames
{
public:
    void Add(RawFrame &&frame)
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            frames_.push_back(std::move(frame));
        }
        cond_.notify_all();
    }

    bool WaitForCount(std::size_t count)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        return cond_.wait_for(lock, std::chrono::seconds(1), [&] {
            return frames_.size() >= count;
        });
    }

    std::vector<RawFrame> Snapshot() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return frames_;
    }

private:
    mutable std::mutex mutex_;
    std::condition_variable cond_;
    std::vector<RawFrame> frames_;
};

} // namespace

TEST_CASE("EncodingQueue processes frames in FIFO order with one worker", "[encoding-queue]")
{
    LogBuffer logs;
    ReceivedFrames received;
    EncodingQueue queue(3, 1);
    queue.SetEncoder([&](RawFrame &&frame) {
        received.Add(std::move(frame));
    });

    queue.Start();
    queue.Enqueue(MakeFrame(10), logs);
    queue.Enqueue(MakeFrame(20), logs);
    queue.Enqueue(MakeFrame(30), logs);

    REQUIRE(received.WaitForCount(3));
    queue.Stop();

    const std::vector<RawFrame> frames = received.Snapshot();
    REQUIRE(frames.size() == 3);
    CHECK(frames[0].rgb == std::vector<unsigned char>{10, 11, 12});
    CHECK(frames[1].rgb == std::vector<unsigned char>{20, 21, 22});
    CHECK(frames[2].rgb == std::vector<unsigned char>{30, 31, 32});
}

TEST_CASE("EncodingQueue preserves frame dimensions and pixel payload", "[encoding-queue]")
{
    LogBuffer logs;
    ReceivedFrames received;
    EncodingQueue queue(1, 1);
    queue.SetEncoder([&](RawFrame &&frame) {
        received.Add(std::move(frame));
    });

    RawFrame frame;
    frame.width = 2;
    frame.height = 1;
    frame.rgb = {1, 2, 3, 4, 5, 6};

    queue.Start();
    queue.Enqueue(frame, logs);

    REQUIRE(received.WaitForCount(1));
    queue.Stop();

    const std::vector<RawFrame> frames = received.Snapshot();
    REQUIRE(frames.size() == 1);
    CHECK(frames[0].width == 2);
    CHECK(frames[0].height == 1);
    CHECK(frames[0].rgb == std::vector<unsigned char>{1, 2, 3, 4, 5, 6});
}

TEST_CASE("EncodingQueue drops frames over its maximum queued size", "[encoding-queue]")
{
    LogBuffer logs;
    ReceivedFrames received;
    EncodingQueue queue(1, 1);
    queue.SetEncoder([&](RawFrame &&frame) {
        received.Add(std::move(frame));
    });

    queue.Enqueue(MakeFrame(1), logs);
    queue.Enqueue(MakeFrame(9), logs);
    queue.Start();

    REQUIRE(received.WaitForCount(1));
    queue.Stop();

    const std::vector<RawFrame> frames = received.Snapshot();
    REQUIRE(frames.size() == 1);
    CHECK(frames[0].rgb == std::vector<unsigned char>{1, 2, 3});
}

} // namespace vr_image_client
