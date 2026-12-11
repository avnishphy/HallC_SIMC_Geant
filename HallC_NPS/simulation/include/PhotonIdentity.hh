#ifndef PHOTON_IDENTITY_HH
#define PHOTON_IDENTITY_HH

#include "G4UserTrackingAction.hh"

class G4PrimaryParticle;
class G4Track;

enum class PhotonSlot { Unknown, First, Second };

void SetPrimaryPhotonSlot(G4PrimaryParticle& primary, PhotonSlot slot);
PhotonSlot GetPhotonSlot(const G4Track& track);

class PhotonTrackingAction final : public G4UserTrackingAction {
public:
    void PreUserTrackingAction(const G4Track* track) override;
    void PostUserTrackingAction(const G4Track* track) override;
};

#endif
