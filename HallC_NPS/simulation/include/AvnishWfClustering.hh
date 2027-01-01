#pragma once

#include "ReplayReconstruction.hh"

#include <stdexcept>
#include <vector>

namespace AvnishWf {

struct Cluster {
    double energyGeV = 0.;
    double xCm = 0., yCm = 0.;
    double showerPathCm = 0.;
    std::vector<int> blocks; // Geant IDs, seed first
};

// Spatial specialization of pi0_calibration/wf_clustering.h (PulseCA).
// Each crystal has one integrated deposit at t=0, so both relative time
// tests always pass. Work in WF row-major order for deterministic ties.
inline std::vector<Cluster> Reconstruct(const std::vector<double>& scaledMeV)
{
    constexpr int cols = 30, rows = 36, count = cols * rows;
    if (scaledMeV.size() != count) throw std::runtime_error("Invalid WF crystal count");
    const auto geantId = [](int b) { return rows * (cols - 1 - b % cols) + b / cols; };
    std::array<double, count> energy{};
    std::vector<int> active;
    for (int b = 0; b < count; ++b) {
        energy[b] = scaledMeV[geantId(b)] * 1.e-3;
        if (!std::isfinite(energy[b]) || energy[b] < 0.)
            throw std::runtime_error("Invalid WF block deposit");
        if (energy[b] > 0.) active.push_back(b);
    }

    const auto neighbors = [](int b, auto visit) {
        const int row = b / cols, col = b % cols;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
                if ((dx || dy) && col + dx >= 0 && col + dx < cols &&
                    row + dy >= 0 && row + dy < rows)
                    visit(b + dy * cols + dx, dx, dy);
    };

    std::array<int, count> owner;
    owner.fill(-1);
    std::vector<int> seeds;
    std::vector<Cluster> clusters;
    for (int b : active) {
        bool maximum = true;
        std::array<double, 9> e{};
        neighbors(b, [&](int j, int dx, int dy) {
            if (energy[j] > energy[b] || (energy[j] == energy[b] && j < b)) maximum = false;
            e[4 + 3 * dy + dx] = energy[j];
        });
        if (!maximum) continue;
        double sum = 0.;
        for (int x : {-1, 1}) for (int y : {-3, 3})
            sum = std::max(sum, energy[b] + e[4+x] + e[4+y] + e[4+x+y]);
        if (sum < kOffline2x2ThresholdGeV) continue;
        owner[b] = static_cast<int>(seeds.size());
        seeds.push_back(b);
        clusters.emplace_back();
        clusters.back().blocks.push_back(geantId(b));
    }
    if (seeds.empty()) return clusters;

    // Assign each round simultaneously. Equal-time claims prefer the larger
    // seed energy, then the earlier seed. Peripheral blocks need no 2x2 cut.
    std::vector<std::pair<int, int>> claims;
    for (int step = 0; ; ++step) {
        claims.clear();
        for (int b : active) {
            if (owner[b] >= 0) continue;
            int best = -1;
            neighbors(b, [&](int j, int, int) {
                const int k = owner[j];
                if (k < 0) return;
                if (best < 0 || energy[seeds[k]] > energy[seeds[best]] ||
                    (energy[seeds[k]] == energy[seeds[best]] && k < best)) best = k;
            });
            if (best >= 0) claims.emplace_back(b, best);
        }
        if (claims.empty()) break;
        if (step == 15) throw std::runtime_error("WF shower still growing after 15 CA rounds");
        for (const auto& [b, k] : claims) {
            owner[b] = k;
            clusters[k].blocks.push_back(geantId(b));
        }
    }

    for (auto& cluster : clusters) {
        for (int id : cluster.blocks) cluster.energyGeV += scaledMeV[id] * 1.e-3;
        const double w0 = AvnishWfCentroidW0(cluster.energyGeV);
        cluster.showerPathCm = AvnishWfShowerPathCm(cluster.energyGeV);
        double sum = 0.;
        for (int id : cluster.blocks) {
            const double weight = std::max(0., w0 + std::log(scaledMeV[id] * 1.e-3 / cluster.energyGeV));
            cluster.xCm += weight * (14.5 - id / rows) * kWaveformBlockPitchCm;
            cluster.yCm += weight * (id % rows - 17.5) * kWaveformBlockPitchCm;
            sum += weight;
        }
        if (!(sum > 0.)) throw std::runtime_error("Undefined WF logarithmic centroid");
        cluster.xCm /= sum;
        cluster.yCm /= sum;
    }
    std::stable_sort(clusters.begin(), clusters.end(), [](const Cluster& a, const Cluster& b) {
        return a.energyGeV > b.energyGeV;
    });
    return clusters;
}

} // namespace AvnishWf
