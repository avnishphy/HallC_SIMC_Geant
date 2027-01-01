#include "ReplayReconstruction.hh"
#include "AvnishWfClustering.hh"

#include <cassert>

int main()
{
    const auto wf = ParseReplayMode("wf");
    const auto pass2 = ParseReplayMode("pass2");
    assert(wf && LegacyReplayCentroidW0(*wf) == 3.6);
    assert(pass2 && LegacyReplayCentroidW0(*pass2) == 4.0);
    const auto avnish = ParseReplayMode("avnish_wf_calibrated");
    assert(avnish && *avnish == ReplayMode::AvnishWfCalibrated);
    bool rejectedFixedW0 = false;
    try { LegacyReplayCentroidW0(*avnish); } catch (const std::logic_error&) { rejectedFixedW0 = true; }
    assert(rejectedFixedW0);
    assert(ReplayEnergyScale(*avnish) == 1.022);
    assert(ReplayEnergyScale(*wf) == 1.04 && ReplayEnergyScale(*pass2) == 1.04);
    assert(ParseReplayMode(ReplayModeName(*avnish)) == avnish);
    assert(!ParseReplayMode(""));
    assert(!ParseReplayMode("analysis-mode"));

    const auto close = [](double a, double b) { return std::abs(a - b) < 1e-12; };
    // Independently express HCANA layout in row-major ID order, and verify
    // correspondence for every block, including opposite edges.
    for (int id = 0; id < 1080; ++id) {
        const int hcanaColumn = id % 30;
        const int hcanaRow = id / 30;
        const int geantId = 36 * (29 - hcanaColumn) + hcanaRow;
        const auto center = Pass2BlockCenterCm(geantId);
        assert(close(center[0], -31.32 + 2.16 * hcanaColumn));
        assert(close(center[1], -37.80 + 2.16 * hcanaRow));
    }

    assert(Pass2CentroidWeight(1., 1.) == 4.);
    assert(close(Pass2CentroidWeight(1., 2.), 4. - std::log(2.)));
    assert(Pass2CentroidWeight(0.01, 1.) == 0.);
    assert(Pass2CentroidWeight(0., 0.) == 0.);

    const auto id = [](int col, int row) { return 36 * (29 - col) + row; };
    std::vector<double> mev(1080);
    assert(AvnishWf::Reconstruct(mev).empty());
    for (int b = 0; b < 1080; ++b) {
        const int col = b % 30, row = b / 30;
        mev[id(col, row)] = 200.;
        const auto one = AvnishWf::Reconstruct(mev);
        assert(one.size() == 1 && one[0].blocks.front() == id(col, row));
        assert(close(one[0].xCm, (col - 14.5) * 2.15));
        assert(close(one[0].yCm, (row - 17.5) * 2.15));
        mev[id(col, row)] = 0.;
    }
    // Raw 195 MeV would pass with the old 1.04 or double scaling.
    mev[0] = 195. * ReplayEnergyScale(*avnish);
    assert(AvnishWf::Reconstruct(mev).empty());
    mev[0] = 196. * ReplayEnergyScale(*avnish);
    const auto scaled = AvnishWf::Reconstruct(mev);
    assert(scaled.size() == 1 && close(scaled[0].energyGeV, .200312));
    mev[0] = 0.;

    // No wrap at row edges. Two subthreshold blocks can qualify a seed
    // together, and growth retains the low-energy tail beyond the square.
    mev[id(29, 0)] = 150.;
    mev[id(0, 1)] = 100.;
    assert(AvnishWf::Reconstruct(mev).empty());
    mev[id(28, 0)] = 60.;
    mev[id(27, 0)] = 10.;
    const auto tail = AvnishWf::Reconstruct(mev);
    assert(tail.size() == 1 && tail[0].blocks.size() == 3);
    assert(close(tail[0].energyGeV, .22));
    assert(close(tail[0].xCm, 30.323623886981835));

    // Two copies of the same asymmetric energy fractions at distinct E.
    // The 10 MeV relative tail has zero weight only in the lower-energy
    // shower; the final tiny block has zero weight in both but adds energy.
    mev.assign(1080, 0.);
    for (const int offset : {10, 24}) {
        const double scale = ReplayEnergyScale(*avnish) * (offset == 10 ? 1. : 10.);
        mev[id(offset, offset)] = 150. * scale;
        mev[id(offset + 1, offset + 1)] = 60. * scale;
        mev[id(offset + 2, offset + 1)] = 10. * scale;
        mev[id(offset + 3, offset + 1)] = .001 * scale;
    }
    const auto asymmetric = AvnishWf::Reconstruct(mev);
    assert(asymmetric.size() == 2);
    const auto& high = asymmetric[0];
    const auto& low = asymmetric[1];
    assert(high.blocks.size() == 4 && high.blocks.back() == id(27, 25));
    assert(low.blocks.size() == 4 && low.blocks.back() == id(13, 11));
    assert(close(high.energyGeV, 2.24841022) && close(low.energyGeV, .224841022));
    assert(close(AvnishWfCentroidW0(high.energyGeV), 3.6500117236988925));
    assert(close(AvnishWfCentroidW0(low.energyGeV), 3.054436411283608));
    assert(close(high.xCm, 21.632376219022603) && close(high.yCm, 14.987810607868001));
    assert(close(low.xCm, -8.822521821897892) && close(low.yCm, -15.27252182189789));
    assert(close(high.showerPathCm, 7.583516852745602));
    assert(close(low.showerPathCm, 5.533525344453002));

    // A simultaneous claim favors the stronger seed, then WF order.
    mev.assign(1080, 0.);
    mev[id(0, 0)] = mev[id(2, 0)] = 250.;
    mev[id(1, 0)] = 5.;
    auto pair = AvnishWf::Reconstruct(mev);
    assert(pair.size() == 2 && pair[0].blocks == std::vector<int>({id(0, 0), id(1, 0)}));
    mev[id(2, 0)] = 300.;
    pair = AvnishWf::Reconstruct(mev);
    assert(pair.size() == 2 && pair[0].blocks == std::vector<int>({id(2, 0), id(1, 0)}));

    mev.assign(1080, 0.);
    for (int i = 0; i <= 15; ++i) mev[id(i, 0)] = 300. - i;
    assert(AvnishWf::Reconstruct(mev).front().blocks.size() == 16);
    mev[id(16, 0)] = 280.;
    bool overflow = false;
    try { AvnishWf::Reconstruct(mev); } catch (const std::runtime_error&) { overflow = true; }
    assert(overflow);
}
