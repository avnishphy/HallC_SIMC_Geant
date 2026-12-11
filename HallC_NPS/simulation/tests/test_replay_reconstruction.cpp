#include "ReplayReconstruction.hh"

#include <cassert>

int main()
{
    const auto wf = ParseReplayMode("wf");
    const auto pass2 = ParseReplayMode("pass2");
    assert(wf && ReplayCentroidW0(*wf) == 3.6);
    assert(pass2 && ReplayCentroidW0(*pass2) == 4.0);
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
}
