#pragma once

#include <string>
#include <vector>

#include "LogBuffer.h"
#include "ScreenCapture.h"

namespace vr_image_client
{

struct EncodedImage
{
    std::vector<unsigned char> data;
    std::string content_type;
    int width{0};
    int height{0};
};

class ImageEncoding
{
public:
    static bool EncodeFrame(
        const RawFrame &frame,
        bool use_astc,
        int jpeg_quality,
        EncodedImage &out_image,
        LogBuffer &log_buffer);

private:
    static bool EncodeJpeg(const RawFrame &frame, int quality, std::vector<unsigned char> &out_data);
    static bool EncodeAstc(const RawFrame &frame, std::vector<unsigned char> &out_data);
};

} // namespace vr_image_client
