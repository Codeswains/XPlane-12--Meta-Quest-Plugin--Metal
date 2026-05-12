#include "Helpers/ImageEncoding.h"

#include <catch2/catch_test_macros.hpp>

namespace vr_image_client
{
namespace
{

RawFrame MakeTwoByTwoRgbFrame()
{
    RawFrame frame;
    frame.width = 2;
    frame.height = 2;
    frame.rgb = {
        255, 0, 0,
        0, 255, 0,
        0, 0, 255,
        255, 255, 255,
    };
    return frame;
}

} // namespace

TEST_CASE("ImageEncoding encodes a valid RGB frame as JPEG", "[image-encoding]")
{
    LogBuffer logs;
    EncodedImage image;
    const RawFrame frame = MakeTwoByTwoRgbFrame();

    const bool encoded = ImageEncoding::EncodeFrame(frame, false, 85, image, logs);

    REQUIRE(encoded);
    CHECK(image.content_type == "image/jpeg");
    CHECK(image.width == frame.width);
    CHECK(image.height == frame.height);
    REQUIRE(image.data.size() >= 2);
    CHECK(image.data[0] == 0xFF);
    CHECK(image.data[1] == 0xD8);
}

TEST_CASE("ImageEncoding rejects an empty frame", "[image-encoding]")
{
    LogBuffer logs;
    EncodedImage image;
    RawFrame frame;

    const bool encoded = ImageEncoding::EncodeFrame(frame, false, 85, image, logs);

    CHECK_FALSE(encoded);
    CHECK(image.data.empty());
    CHECK(image.content_type.empty());
    CHECK(image.width == 0);
    CHECK(image.height == 0);
}

TEST_CASE("ImageEncoding falls back to JPEG when ASTC is requested", "[image-encoding]")
{
    LogBuffer logs;
    EncodedImage image;
    const RawFrame frame = MakeTwoByTwoRgbFrame();

    const bool encoded = ImageEncoding::EncodeFrame(frame, true, 85, image, logs);

    REQUIRE(encoded);
    CHECK(image.content_type == "image/jpeg");
    CHECK(image.width == frame.width);
    CHECK(image.height == frame.height);
    REQUIRE(image.data.size() >= 2);
    CHECK(image.data[0] == 0xFF);
    CHECK(image.data[1] == 0xD8);
}

TEST_CASE("ImageEncoding rejects frames with invalid dimensions", "[image-encoding]")
{
    LogBuffer logs;
    EncodedImage image;
    RawFrame frame = MakeTwoByTwoRgbFrame();
    frame.width = 0;

    const bool encoded = ImageEncoding::EncodeFrame(frame, false, 85, image, logs);

    CHECK_FALSE(encoded);
    CHECK(image.data.empty());
    CHECK(image.content_type.empty());
    CHECK(image.width == 0);
    CHECK(image.height == 0);
}

} // namespace vr_image_client
