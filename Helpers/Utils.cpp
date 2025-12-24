#include "Utils.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <sstream>
#include <cstdlib>

#include "LogBuffer.h"

namespace vr_image_client
{

const char *const kSettingsFilePath = "Resources/plugins/Mac_VR_Plugin/settings.json";
const char *const kDefaultIpAddress = "127.0.0.1";
const int kServerPort = 4598;

namespace
{
constexpr float kDegreesToRadians = 0.01745329251994329576f;
}

std::string gServerIpAddress = kDefaultIpAddress;
std::string gServerBaseUrl = BuildServerBaseUrl(gServerIpAddress);

Quaternionf Multiply(const Quaternionf &a, const Quaternionf &b)
{
    return {
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w};
}

Quaternionf Normalize(const Quaternionf &q)
{
    const float magnitude = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    if (magnitude <= 0.0f)
    {
        return {};
    }
    const float inv = 1.0f / magnitude;
    return {q.w * inv, q.x * inv, q.y * inv, q.z * inv};
}

Quaternionf AxisAngle(float axisX, float axisY, float axisZ, float angleRadians)
{
    const float halfAngle = angleRadians * 0.5f;
    const float sinHalf = std::sin(halfAngle);
    return Normalize({
        std::cos(halfAngle),
        axisX * sinHalf,
        axisY * sinHalf,
        axisZ * sinHalf});
}

Quaternionf EulerToQuaternion(float pitchDeg, float headingDeg, float rollDeg)
{
    const Quaternionf headingQuat = AxisAngle(0.0f, 1.0f, 0.0f, headingDeg * kDegreesToRadians);
    const Quaternionf pitchQuat = AxisAngle(1.0f, 0.0f, 0.0f, pitchDeg * kDegreesToRadians);
    const Quaternionf rollQuat = AxisAngle(0.0f, 0.0f, 1.0f, rollDeg * kDegreesToRadians);
    return Multiply(headingQuat, Multiply(pitchQuat, rollQuat));
}

Vector3f RotateVector(const Quaternionf &q, const Vector3f &v)
{
    const Quaternionf vec{0.0f, v.x, v.y, v.z};
    const Quaternionf qConjugate{q.w, -q.x, -q.y, -q.z};
    const Quaternionf rotated = Multiply(Multiply(q, vec), qConjugate);
    return {rotated.x, rotated.y, rotated.z};
}

Vector3f RotateAircraftVector(const CameraPose &pose, const Vector3f &local)
{
    const Quaternionf orientation = EulerToQuaternion(pose.pitch, pose.heading, pose.roll);
    return RotateVector(orientation, local);
}

Vector3f RotateWorldToAircraft(const CameraPose &pose, const Vector3f &world)
{
    const Quaternionf orientation = EulerToQuaternion(pose.pitch, pose.heading, pose.roll);
    const Quaternionf vec{0.0f, world.x, world.y, world.z};
    const Quaternionf orientation_conjugate{orientation.w, -orientation.x, -orientation.y, -orientation.z};
    const Quaternionf rotated = Multiply(Multiply(orientation_conjugate, vec), orientation);
    return {rotated.x, rotated.y, rotated.z};
}

std::string ToLowerCopy(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

std::vector<float> ExtractFloats(const std::string &line)
{
    std::vector<float> values;
    std::stringstream stream(line);
    std::string token;
    while (stream >> token)
    {
        try
        {
            const float value = std::stof(token);
            values.push_back(value);
        }
        catch (...)
        {
        }
    }
    return values;
}

std::string NormalizePath(const std::string &path)
{
#if defined(__APPLE__)
    if (path.find(':') != std::string::npos && path.find('/') == std::string::npos)
    {
        const std::size_t first_colon = path.find(':');
        if (first_colon != std::string::npos)
        {
            std::string converted = path.substr(first_colon + 1);
            std::replace(converted.begin(), converted.end(), ':', '/');
            if (!converted.empty() && converted.front() != '/')
            {
                converted.insert(converted.begin(), '/');
            }
            return converted;
        }
    }
#endif
    return path;
}

std::string DeriveVrConfigPath(const std::string &acf_path)
{
    const auto last_slash = acf_path.find_last_of("/\\");
    const auto last_dot = acf_path.find_last_of('.');
    const std::size_t base_length =
        (last_dot != std::string::npos && (last_slash == std::string::npos || last_dot > last_slash))
            ? last_dot
            : acf_path.size();
    std::string base = acf_path.substr(0, base_length);
    base.append("_vrconfig.txt");
    return base;
}

std::string BuildServerBaseUrl(const std::string &ip_address)
{
    std::ostringstream stream;
    stream << "http://" << ip_address << ":" << kServerPort;
    return stream.str();
}

std::string ComposeUrl(const char *endpoint)
{
    std::string base(gServerBaseUrl);
    base.append(endpoint);
    return base;
}

std::size_t CurlWriteToString(void *contents, std::size_t size, std::size_t nmemb, void *userp)
{
    const std::size_t total = size * nmemb;
    auto *buffer = static_cast<std::string *>(userp);
    buffer->append(static_cast<const char *>(contents), total);
    return total;
}

std::size_t CurlDiscard(void *contents, std::size_t size, std::size_t nmemb, void *userp)
{
    (void)contents;
    (void)userp;
    return size * nmemb;
}

bool ParseVector3(const std::string &payload, const std::string &key, std::array<float, 3> &out_vector)
{
    const std::string needle = "\"" + key + "\"";
    const auto key_pos = payload.find(needle);
    if (key_pos == std::string::npos)
    {
        return false;
    }
    const auto start_bracket = payload.find('[', key_pos);
    if (start_bracket == std::string::npos)
    {
        return false;
    }
    const auto end_bracket = payload.find(']', start_bracket);
    if (end_bracket == std::string::npos || end_bracket <= start_bracket)
    {
        return false;
    }
    const std::string view = payload.substr(start_bracket + 1, end_bracket - start_bracket - 1);
    std::stringstream stream(view);
    std::string token;
    int index = 0;
    while (std::getline(stream, token, ',') && index < 3)
    {
        try
        {
            out_vector[static_cast<std::size_t>(index)] = static_cast<float>(std::stod(token));
        }
        catch (...)
        {
            return false;
        }
        ++index;
    }
    return index == 3;
}

bool ParseCameraPayload(const std::string &payload, CameraTarget &out_target, bool &out_go_closer)
{
    if (!ParseVector3(payload, "position", out_target.position))
    {
        return false;
    }
    if (!ParseVector3(payload, "orientation_deg", out_target.orientation))
    {
        return false;
    }
    int closer_flag = 0;
    if (ParseJsonIntValue(payload, "go_closer", closer_flag))
    {
        out_go_closer = (closer_flag != 0);
    }
    else
    {
        out_go_closer = false;
    }
    return true;
}

void TrimWhitespaceInPlace(std::string &value)
{
    const auto start = value.find_first_not_of(" \t\n\r");
    if (start == std::string::npos)
    {
        value.clear();
        return;
    }
    const auto end = value.find_last_not_of(" \t\n\r");
    value = value.substr(start, end - start + 1);
}

bool ParseJsonStringValue(const std::string &payload, const std::string &key, std::string &out_value)
{
    const std::string needle = "\"" + key + "\"";
    const auto key_pos = payload.find(needle);
    if (key_pos == std::string::npos)
    {
        return false;
    }
    const auto colon_pos = payload.find(':', key_pos + needle.size());
    if (colon_pos == std::string::npos)
    {
        return false;
    }
    const auto first_quote = payload.find('"', colon_pos);
    if (first_quote == std::string::npos)
    {
        return false;
    }
    const auto second_quote = payload.find('"', first_quote + 1);
    if (second_quote == std::string::npos)
    {
        return false;
    }
    out_value = payload.substr(first_quote + 1, second_quote - first_quote - 1);
    return true;
}

bool ParseJsonIntValue(const std::string &payload, const std::string &key, int &out_value)
{
    const std::string needle = "\"" + key + "\"";
    const auto key_pos = payload.find(needle);
    if (key_pos == std::string::npos)
    {
        return false;
    }
    const auto colon_pos = payload.find(':', key_pos + needle.size());
    if (colon_pos == std::string::npos)
    {
        return false;
    }
    const auto value_start = payload.find_first_not_of(" \t\n\r", colon_pos + 1);
    if (value_start == std::string::npos)
    {
        return false;
    }

    const char *start_ptr = payload.c_str() + value_start;
    char *end_ptr = nullptr;
    const long parsed_value = std::strtol(start_ptr, &end_ptr, 10);
    if (start_ptr == end_ptr)
    {
        return false;
    }
    out_value = static_cast<int>(parsed_value);
    return true;
}

bool EnsureSettingsFileExists()
{
    std::ifstream existing(kSettingsFilePath, std::ios::binary);
    if (existing.good())
    {
        return true;
    }

    std::ofstream create(kSettingsFilePath, std::ios::binary | std::ios::trunc);
    if (!create)
    {
        WriteToPluginLog("[VR_for_Mac] Failed to create settings.json; using default IP.\n");
        return false;
    }
    create << "{\n\t\"ip_address\": \"" << kDefaultIpAddress << "\"\n}\n";
    if (!create.good())
    {
        WriteToPluginLog("[VR_for_Mac] Failed to write default settings.json; using default IP.\n");
        return false;
    }
    return true;
}

std::string LoadIpAddressFromSettings()
{
    {
        std::string message("[VR_for_Mac] Loading settings.json from: ");
        message.append(kSettingsFilePath);
        message.push_back('\n');
        WriteToPluginLog(message);
    }
    std::ifstream file(kSettingsFilePath, std::ios::binary);
    if (!file)
    {
        WriteToPluginLog("[VR_for_Mac] Unable to open settings.json; using default IP.\n");
        return kDefaultIpAddress;
    }
    std::stringstream buffer;
    buffer << file.rdbuf();
    std::string contents = buffer.str();

    std::string ip_address;
    if (ParseJsonStringValue(contents, "ip_address", ip_address))
    {
        TrimWhitespaceInPlace(ip_address);
        if (!ip_address.empty())
        {
            std::string message("[VR_for_Mac] Loaded IP address from settings.json: ");
            message.append(ip_address);
            message.push_back('\n');
            WriteToPluginLog(message);
            return ip_address;
        }
    }
    WriteToPluginLog("[VR_for_Mac] ip_address missing in settings.json; using default IP.\n");
    return kDefaultIpAddress;
}

void InitializeServerBaseUrl()
{
    if (!EnsureSettingsFileExists())
    {
        gServerIpAddress = kDefaultIpAddress;
        gServerBaseUrl = BuildServerBaseUrl(gServerIpAddress);
        std::string message("[VR_for_Mac] Server IP defaulting to ");
        message.append(gServerIpAddress);
        message.append(" (");
        message.append(gServerBaseUrl);
        message.append(")\n");
        WriteToPluginLog(message);
        return;
    }
    const std::string ip_address = LoadIpAddressFromSettings();
    gServerIpAddress = ip_address;
    gServerBaseUrl = BuildServerBaseUrl(gServerIpAddress);

    std::string message("[VR_for_Mac] Server IP set to ");
    message.append(gServerIpAddress);
    message.append(" (");
    message.append(gServerBaseUrl);
    message.append(")\n");
    WriteToPluginLog(message);
}

} // namespace vr_image_client
