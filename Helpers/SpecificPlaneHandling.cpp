#include "SpecificPlaneHandling.h"

#include <fstream>

#include "XPLMPlanes.h"

namespace vr_image_client
{

namespace
{
constexpr std::array<float, 3> kZeroArray{0.0f, 0.0f, 0.0f};
}

void SpecificPlaneHandling::ResetState()
{
    pilot_seat_preset_ = {};
    pilot_seat_preset_valid_ = false;
    vrconfig_path_.clear();
    vrconfig_file_exists_ = false;
}

bool SpecificPlaneHandling::RefreshForCurrentAircraft()
{
    return RefreshForAircraftIndex(XPLM_USER_AIRCRAFT);
}

bool SpecificPlaneHandling::RefreshForAircraftIndex(int aircraft_index)
{
    ResetState();

    char aircraft_name[512] = {};
    char aircraft_path[1024] = {};
    XPLMGetNthAircraftModel(aircraft_index, aircraft_name, aircraft_path);
    std::string acf_path(aircraft_path);
    if (acf_path.empty())
    {
        return false;
    }

    acf_path = NormalizePath(acf_path);
    vrconfig_path_ = DeriveVrConfigPath(acf_path);

    std::ifstream file(vrconfig_path_);
    if (!file.is_open())
    {
        return false;
    }
    vrconfig_file_exists_ = true;

    return ParsePresetFromVrConfig(file);
}

bool SpecificPlaneHandling::ParsePresetFromVrConfig(std::istream &stream)
{
    std::string line;
    bool in_hotspot = false;
    bool matching_hotspot = false;
    while (std::getline(stream, line))
    {
        const std::string lower = ToLowerCopy(line);
        if (in_hotspot)
        {
            if (lower.find("end_teleport_hotspot") != std::string::npos)
            {
                in_hotspot = false;
                matching_hotspot = false;
                continue;
            }
            if (!matching_hotspot)
            {
                continue;
            }
            if (lower.find("preset_xyz") != std::string::npos)
            {
                const std::vector<float> floats = ExtractFloats(line);
                if (floats.size() >= 3)
                {
                    pilot_seat_preset_.x = floats[0];
                    pilot_seat_preset_.y = floats[1];
                    pilot_seat_preset_.z = floats[2];
                    pilot_seat_preset_valid_ = true;
                    return true;
                }
            }
            continue;
        }

        if (lower.find("begin_teleport_hotspot") != std::string::npos)
        {
            in_hotspot = true;
            matching_hotspot =
                (lower.find("pilot") != std::string::npos && lower.find("sitting") != std::string::npos);
        }
    }
    return false;
}

std::array<float, 3> SpecificPlaneHandling::GetPilotSeatPresetArray() const
{
    if (!pilot_seat_preset_valid_)
    {
        return kZeroArray;
    }
    return {pilot_seat_preset_.x, pilot_seat_preset_.y, pilot_seat_preset_.z};
}

} // namespace vr_image_client
