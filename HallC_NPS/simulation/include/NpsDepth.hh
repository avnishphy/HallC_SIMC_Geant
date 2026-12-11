#ifndef NpsDepth_h
#define NpsDepth_h

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

inline constexpr std::size_t kNpsDepthBins = 40;
inline constexpr double kUndefinedDepthCm = -999.;

// Additive raw-MeV moments of physical depth in cm.
struct NpsDepthMoments {
    double energy = 0., first = 0., second = 0.;
    void Add(double edep, double depth)
    {
        energy += edep;
        first += edep * depth;
        second += edep * depth * depth;
    }
    void Merge(const NpsDepthMoments& other)
    {
        energy += other.energy;
        first += other.first;
        second += other.second;
    }
    double Mean() const { return energy > 0. ? first / energy : kUndefinedDepthCm; }
    double Rms() const
    {
        if (!(energy > 0.)) return kUndefinedDepthCm;
        const double mean = Mean();
        return std::sqrt(std::max(0., second / energy - mean * mean));
    }
};

struct NpsDepthProfile {
    NpsDepthMoments moments;
    std::array<double, kNpsDepthBins> bins{};
    // The caller validates/bounds both endpoints to the actual placed crystal.
    bool Add(double edep, double depth, double activeLength)
    {
        if (!(std::isfinite(edep) && edep > 0. && std::isfinite(activeLength) &&
              activeLength > 0. && depth >= 0. && depth <= activeLength))
            return false;
        moments.Add(edep, depth);
        const auto bin = static_cast<std::size_t>(depth / activeLength * kNpsDepthBins);
        bins[std::min(bin, kNpsDepthBins - 1)] += edep;
        return true;
    }
};

// Index 0 is the event total, 1 and 2 are the original SIMC photon slots.
using NpsDepthProfiles = std::array<NpsDepthProfile, 3>;

#endif
