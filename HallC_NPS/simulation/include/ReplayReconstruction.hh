#ifndef ReplayReconstruction_h
#define ReplayReconstruction_h

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <stdexcept>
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

inline double LegacyReplayCentroidW0(ReplayMode mode)
{
    if (mode == ReplayMode::Waveform) return 3.6;
    if (mode == ReplayMode::Pass2) return 4.0;
    throw std::logic_error("Calibrated WF requires cluster energy to compute W0");
}

inline constexpr char kAvnishWfReconstructionVersion[] = "avnish_wf_calibrated_v3";
inline constexpr char kAvnishWfCentroidW0Formula[] = "3.74482 - ln(1 + 0.22360/E)";
inline constexpr char kAvnishWfShowerPathFormula[] = "0.8903 * (ln(E/0.00964) + 0.5) + 2.2844";

// E is the final reconstructed cluster energy in GeV.
inline double AvnishWfCentroidW0(double energyGeV)
{
    return 3.74482 - std::log1p(0.22360 / energyGeV);
}

inline double AvnishWfShowerPathCm(double energyGeV)
{
    return 0.8903 * (std::log(energyGeV / 0.00964) + 0.5) + 2.2844;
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
    return std::max(0., LegacyReplayCentroidW0(ReplayMode::Pass2)
                       + std::log(blockEnergy / clusterEnergy));
}

#endif
