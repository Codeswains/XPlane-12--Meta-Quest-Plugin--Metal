#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <vector>

#include "CameraControl.h"

namespace vr_image_client
{

struct Quaternionf
{
    float w{1.0f};
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};
};

struct Vector3f
{
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};
};

extern const char *const kSettingsFilePath;
extern const char *const kDefaultIpAddress;
extern const int kServerPort;

std::string BuildServerBaseUrl(const std::string &ip_address);
std::string ComposeUrl(const char *endpoint);

Quaternionf Multiply(const Quaternionf &a, const Quaternionf &b);
Quaternionf Normalize(const Quaternionf &q);
Quaternionf AxisAngle(float axisX, float axisY, float axisZ, float angleRadians);
Quaternionf EulerToQuaternion(float pitchDeg, float headingDeg, float rollDeg);
Vector3f RotateVector(const Quaternionf &q, const Vector3f &v);
Vector3f RotateAircraftVector(const CameraPose &pose, const Vector3f &local);
Vector3f RotateWorldToAircraft(const CameraPose &pose, const Vector3f &world);

std::string ToLowerCopy(std::string value);
std::vector<float> ExtractFloats(const std::string &line);
std::string NormalizePath(const std::string &path);
std::string DeriveVrConfigPath(const std::string &acf_path);

std::size_t CurlWriteToString(void *contents, std::size_t size, std::size_t nmemb, void *userp);
std::size_t CurlDiscard(void *contents, std::size_t size, std::size_t nmemb, void *userp);

bool ParseVector3(const std::string &payload, const std::string &key, std::array<float, 3> &out_vector);
bool ParseCameraPayload(const std::string &payload, CameraTarget &out_target, bool &out_go_closer);
void TrimWhitespaceInPlace(std::string &value);
bool ParseJsonStringValue(const std::string &payload, const std::string &key, std::string &out_value);
bool ParseJsonIntValue(const std::string &payload, const std::string &key, int &out_value);
bool EnsureSettingsFileExists();
std::string LoadIpAddressFromSettings();
void InitializeServerBaseUrl();

extern std::string gServerIpAddress;
extern std::string gServerBaseUrl;

} // namespace vr_image_client
