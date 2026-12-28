#ifndef ReplayReconstruction_h
#define ReplayReconstruction_h

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string_view>

enum class ReplayMode { Waveform, Pass2, AvnishWfCalibrated };

inline std::optional<ReplayMode> ParseReplayMode(std::string_view value)
{
    if (value == "wf") return ReplayMode::Waveform;
    if (value == "pass2") return ReplayMode::Pass2;
    if (value == "avnish_wf_calibrated") return ReplayMode::AvnishWfCalibrated;
    return std::nullopt;
}

inline const char* ReplayModeName(ReplayMode mode)
{
    if (mode == ReplayMode::AvnishWfCalibrated) return "avnish_wf_calibrated";
    return mode == ReplayMode::Waveform ? "wf" : "pass2";
}

inline double ReplayCentroidW0(ReplayMode mode)
{
    return mode == ReplayMode::Pass2 ? 4.0 : 3.6;
}

inline constexpr double kOffline2x2ThresholdGeV = 0.2;

inline constexpr double ReplayEnergyScale(ReplayMode mode)
{
    return mode == ReplayMode::AvnishWfCalibrated ? 1.022 : 1.04;
}
inline constexpr double kWaveformBlockPitchCm = 2.15;

inline std::array<double, 2> Pass2BlockCenterCm(int blockId)
{
    // Geant ID = 36*(29 - HCANA column) + HCANA row, with zero-based
    // indices. Use the HCANA centered grid from nps_geom.param.
    constexpr double pitchCm = 2.16;
    return {(14.5 - blockId / 36) * pitchCm,
            (blockId % 36 - 17.5) * pitchCm};
}

inline double Pass2CentroidWeight(double blockEnergy, double clusterEnergy)
{
    if (blockEnergy <= 0. || clusterEnergy <= 0.) return 0.;
    return std::max(0., ReplayCentroidW0(ReplayMode::Pass2)
                       + std::log(blockEnergy / clusterEnergy));
}

#endif
