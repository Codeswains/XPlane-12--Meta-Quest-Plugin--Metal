#pragma once

#include <array>
#include <iosfwd>
#include <string>

#include "Utils.h"

namespace vr_image_client
{

class SpecificPlaneHandling
{
public:
    SpecificPlaneHandling() = default;

    bool RefreshForCurrentAircraft();
    bool RefreshForAircraftIndex(int aircraft_index);

    bool HasPilotSeatPreset() const { return pilot_seat_preset_valid_; }
    Vector3f GetPilotSeatPreset() const { return pilot_seat_preset_; }
    std::array<float, 3> GetPilotSeatPresetArray() const;

    bool HasVrConfigFile() const { return vrconfig_file_exists_; }
    const std::string &GetVrConfigPath() const { return vrconfig_path_; }

private:
    void ResetState();
    bool ParsePresetFromVrConfig(std::istream &stream);

    Vector3f pilot_seat_preset_{};
    bool pilot_seat_preset_valid_{false};
    std::string vrconfig_path_{};
    bool vrconfig_file_exists_{false};
};

} // namespace vr_image_client
