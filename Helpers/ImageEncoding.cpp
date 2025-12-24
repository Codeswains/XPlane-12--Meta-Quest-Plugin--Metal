#include "ImageEncoding.h"

#include <atomic>
#include <utility>
#include <cstring>

#include <turbojpeg.h>

namespace vr_image_client
{

namespace
{
constexpr const char *kMimeJpeg = "image/jpeg";
constexpr const char *kMimeAstc = "image/astc";
std::atomic<bool> gAstcWarningLogged{false};
}

bool ImageEncoding::EncodeFrame(
    const RawFrame &frame,
    bool use_astc,
    int jpeg_quality,
    EncodedImage &out_image,
    LogBuffer &log_buffer)
{
    out_image.data.clear();
    out_image.content_type.clear();
    out_image.width = 0;
    out_image.height = 0;

    if (use_astc)
    {
        if (EncodeAstc(frame, out_image.data))
        {
            out_image.content_type = kMimeAstc;
            out_image.width = frame.width;
            out_image.height = frame.height;
            return true;
        }
        if (!gAstcWarningLogged.exchange(true, std::memory_order_relaxed))
        {
            log_buffer.Push("[VR_for_Mac] ASTC encode unavailable; falling back to JPEG encoding.\n");
        }
        out_image.data.clear();
        out_image.content_type.clear();
    }

    if (EncodeJpeg(frame, jpeg_quality, out_image.data))
    {
        out_image.content_type = kMimeJpeg;
        out_image.width = frame.width;
        out_image.height = frame.height;
        return true;
    }

    return false;
}

bool ImageEncoding::EncodeJpeg(const RawFrame &frame, int quality, std::vector<unsigned char> &out_data)
{
    if (frame.width <= 0 || frame.height <= 0 || frame.rgb.empty())
    {
        return false;
    }

    out_data.clear();

    tjhandle compressor = tjInitCompress();
    if (compressor == nullptr)
    {
        return false;
    }

    const int pitch = frame.width * ScreenCapture::kBytesPerPixel;
    unsigned char *jpeg_buffer = nullptr;
    unsigned long jpeg_size = 0;

    const int result = tjCompress2(
        compressor,
        frame.rgb.data(),
        frame.width,
        pitch,
        frame.height,
        TJPF_RGB,
        &jpeg_buffer,
        &jpeg_size,
        TJSAMP_444,
        quality,
        TJFLAG_FASTDCT | TJFLAG_FASTUPSAMPLE);

    tjDestroy(compressor);

    if (result != 0 || jpeg_buffer == nullptr || jpeg_size == 0)
    {
        if (jpeg_buffer != nullptr)
        {
            tjFree(jpeg_buffer);
        }
        return false;
    }

    out_data.resize(static_cast<std::size_t>(jpeg_size));
    std::memcpy(out_data.data(), jpeg_buffer, jpeg_size);
    tjFree(jpeg_buffer);
    return !out_data.empty();
}

bool ImageEncoding::EncodeAstc(const RawFrame &frame, std::vector<unsigned char> &out_data)
{
    (void)frame;
    out_data.clear();
    return false;
}

} // namespace vr_image_client
