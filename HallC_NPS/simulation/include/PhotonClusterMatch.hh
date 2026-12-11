#ifndef PHOTON_CLUSTER_MATCH_HH
#define PHOTON_CLUSTER_MATCH_HH

#include <array>

struct PhotonClusterMatch {
    int cluster = -1;
    double deposit = 0.0;
};

inline void ConsiderPhotonCluster(int cluster, const std::array<double, 2>& deposit,
                                  std::array<PhotonClusterMatch, 2>& matches)
{
    // Never assign an empty or tied cluster. A mixed cluster can match only
    // the dominant slot. Of several clusters for that slot, keep the largest
    // absolute deposit (first cluster in the existing order on an exact tie).
    for (int slot = 0; slot < 2; ++slot) {
        if (deposit[slot] > deposit[1 - slot] && deposit[slot] > matches[slot].deposit) {
            matches[slot] = {cluster, deposit[slot]};
        }
    }
}

#endif
