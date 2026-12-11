#include "PhotonIdentity.hh"

#include "G4DynamicParticle.hh"
#include "G4PrimaryParticle.hh"
#include "G4Track.hh"
#include "G4TrackingManager.hh"
#include "G4VUserPrimaryParticleInformation.hh"
#include "G4VUserTrackInformation.hh"

namespace {
class PrimaryPhotonInfo final : public G4VUserPrimaryParticleInformation {
public:
    explicit PrimaryPhotonInfo(PhotonSlot value) : slot(value) {}
    void Print() const override {}
    const PhotonSlot slot;
};

class PhotonTrackInfo final : public G4VUserTrackInformation {
public:
    explicit PhotonTrackInfo(PhotonSlot value) : slot(value) {}
    const PhotonSlot slot;
};
}

void SetPrimaryPhotonSlot(G4PrimaryParticle& primary, PhotonSlot slot)
{
    primary.SetUserInformation(new PrimaryPhotonInfo(slot));
}

PhotonSlot GetPhotonSlot(const G4Track& track)
{
    const auto* info = dynamic_cast<const PhotonTrackInfo*>(track.GetUserInformation());
    return info ? info->slot : PhotonSlot::Unknown;
}

void PhotonTrackingAction::PreUserTrackingAction(const G4Track* track)
{
    if (track->GetParentID() != 0 || track->GetUserInformation()) return;
    const auto* primary = track->GetDynamicParticle()->GetPrimaryParticle();
    const auto* info = primary
        ? dynamic_cast<const PrimaryPhotonInfo*>(primary->GetUserInformation())
        : nullptr;
    if (info) track->SetUserInformation(new PhotonTrackInfo(info->slot));
}

void PhotonTrackingAction::PostUserTrackingAction(const G4Track* track)
{
    const PhotonSlot slot = GetPhotonSlot(*track);
    if (slot == PhotonSlot::Unknown) return;
    // Geant4 has produced these tracks but has not stacked them yet. Propagate
    // the slot here even if the parent never entered a sensitive detector.
    if (auto* secondaries = fpTrackingManager->GimmeSecondaries()) {
        for (auto* secondary : *secondaries) {
            if (secondary && !secondary->GetUserInformation()) {
                secondary->SetUserInformation(new PhotonTrackInfo(slot));
            }
        }
    }
}
