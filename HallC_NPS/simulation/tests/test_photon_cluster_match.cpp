#include "../include/PhotonClusterMatch.hh"

#include <cassert>

int main()
{
    std::array<PhotonClusterMatch, 2> matches{};
    ConsiderPhotonCluster(0, {0.0, 0.0}, matches);
    ConsiderPhotonCluster(1, {5.0, 5.0}, matches);
    assert(matches[0].cluster == -1 && matches[1].cluster == -1);

    ConsiderPhotonCluster(2, {0.0, 8.0}, matches);  // slot 2 only
    assert(matches[0].cluster == -1 && matches[1].cluster == 2);
    ConsiderPhotonCluster(3, {5.0, 6.0}, matches); // mixed but smaller deposit
    assert(matches[0].cluster == -1 && matches[1].cluster == 2);
    ConsiderPhotonCluster(4, {5.0, 9.0}, matches); // mixed and dominant slot 2
    assert(matches[0].cluster == -1 && matches[1].cluster == 4);
    ConsiderPhotonCluster(5, {8.0, 0.0}, matches); // separate slot 1 cluster
    ConsiderPhotonCluster(6, {8.0, 1.0}, matches); // tie keeps existing order
    assert(matches[0].cluster == 5 && matches[1].cluster == 4);
    ConsiderPhotonCluster(7, {10.0, 1.0}, matches);
    assert(matches[0].cluster == 7 && matches[1].cluster == 4);
}
