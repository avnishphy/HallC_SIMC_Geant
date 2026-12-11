// B5HadCalorimeterSD.cc
#include "B5HadCalorimeterSD.hh"
#include "G4Box.hh"
#include "B5HadCalorimeterHit.hh"
#include "PhotonIdentity.hh"
#include "G4GeometryTolerance.hh"
#include "G4SystemOfUnits.hh"

#include "G4HCofThisEvent.hh"
#include "G4TouchableHistory.hh"
#include "G4Track.hh"
#include "G4Step.hh"
#include "G4SDManager.hh"
#include "G4ios.hh"

#include "G4Gamma.hh"
#include "G4StepPoint.hh"
#include "G4SystemOfUnits.hh"

#include "G4OpticalPhoton.hh"
#include "G4VProcess.hh"

#include <vector>

// Static member definitions (class members)
G4bool B5HadCalorimeterSD::fPhot1HitFlag = false;
G4bool B5HadCalorimeterSD::fPhot2HitFlag = false;
std::array<G4bool, 2> B5HadCalorimeterSD::fFront{};
G4ThreeVector B5HadCalorimeterSD::fPhot1Pos = G4ThreeVector(0,0,0);
G4ThreeVector B5HadCalorimeterSD::fPhot2Pos = G4ThreeVector(0,0,0);
G4double B5HadCalorimeterSD::fPhot1Edep = 0.0;
G4double B5HadCalorimeterSD::fPhot2Edep = 0.0;
G4int B5HadCalorimeterSD::fPhot1Col = -1;
G4int B5HadCalorimeterSD::fPhot1Row = -1;
G4int B5HadCalorimeterSD::fPhot2Col = -1;
G4int B5HadCalorimeterSD::fPhot2Row = -1;

// Hit IDs are the same block IDs passed to TCaloEvent in EventAction.
static std::array<std::array<G4double, 2>, 1080> sPhotonBlockEdep;
static std::array<NpsDepthMoments, 1080> sBlockDepth;
static NpsDepthProfiles sDepthProfiles;
static bool sValidDepth = true;

const NpsDepthMoments& B5HadCalorimeterSD::BlockDepth(G4int block)
{
    static const NpsDepthMoments empty;
    return block >= 0 && block < static_cast<G4int>(sBlockDepth.size()) ? sBlockDepth[block] : empty;
}

const NpsDepthProfiles& B5HadCalorimeterSD::DepthProfiles() { return sDepthProfiles; }
G4bool B5HadCalorimeterSD::ValidDepth() { return sValidDepth; }

std::array<G4double, 2> B5HadCalorimeterSD::PhotonBlockEdep(G4int block)
{
    if (block < 0 || block >= static_cast<G4int>(sPhotonBlockEdep.size())) return {};
    return sPhotonBlockEdep[block];
}

// Constructor
B5HadCalorimeterSD::B5HadCalorimeterSD(const G4String& name)
: G4VSensitiveDetector(name), fHitsCollection(0), fHCID(-1)
{
    collectionName.insert("HadCalorimeterColl");
}

// Destructor
B5HadCalorimeterSD::~B5HadCalorimeterSD() {}

// Reset per-event photon bookkeeping
void B5HadCalorimeterSD::ResetPhotonInfo()
{
    fPhot1HitFlag = false;
    fPhot2HitFlag = false;
    fPhot1Pos = G4ThreeVector(0,0,0);
    fPhot2Pos = G4ThreeVector(0,0,0);
    fPhot1Edep = 0.0;
    fPhot2Edep = 0.0;
    fPhot1Col = -1;
    fPhot1Row = -1;
    fPhot2Col = -1;
    fPhot2Row = -1;

    sPhotonBlockEdep.fill({});
    fFront.fill(false);
    sBlockDepth.fill({});
    sDepthProfiles = {};
    sValidDepth = true;
}

void B5HadCalorimeterSD::Initialize(G4HCofThisEvent* hce)
{
    // Create hits collection
    fHitsCollection = new B5HadCalorimeterHitsCollection(SensitiveDetectorName, collectionName[0]);
    if (fHCID < 0) {
        fHCID = G4SDManager::GetSDMpointer()->GetCollectionID(fHitsCollection);
    }
    hce->AddHitsCollection(fHCID, fHitsCollection);

    // Initialize all hits to zero energy deposition
    for (G4int iColumn=0; iColumn<36; ++iColumn) {
        for (G4int iRow=0; iRow<30; ++iRow) {
            B5HadCalorimeterHit* hit = new B5HadCalorimeterHit();
            fHitsCollection->insert(hit);
        }
    }

    // Reset per-event photon info.
    ResetPhotonInfo();
}

G4bool B5HadCalorimeterSD::ProcessHits(G4Step* step, G4TouchableHistory*)
{
    G4double edep = step->GetTotalEnergyDeposit();
    G4StepPoint* prePoint = step->GetPreStepPoint();
    G4StepPoint* postPoint = step->GetPostStepPoint();

    if (!prePoint || !postPoint || !std::isfinite(edep)) {
        sValidDepth = false;
        return false;
    }

    G4TouchableHistory* touchable = (G4TouchableHistory*)(prePoint->GetTouchable());
    if (!touchable || !touchable->GetHistory()) {
        sValidDepth = false;
        return false;
    }

    G4int touchDepth = touchable->GetHistory()->GetDepth();
    if (touchDepth < 2) {
        sValidDepth = false;
        static G4int warnDepth = 0;
        if (warnDepth < 5) {
            G4cerr << "B5HadCalorimeterSD::ProcessHits: unexpected touchable depth="
                   << touchDepth << G4endl;
            ++warnDepth;
        }
        return false;
    }

    // Determine hit ID based on crystal's row and column
    G4VPhysicalVolume* cellPhysical = touchable->GetVolume(2);
    G4VPhysicalVolume* columnPhysical = touchable->GetVolume(1);
    if (!cellPhysical || !columnPhysical) {
        sValidDepth = false;
        static G4int warnNullVol = 0;
        if (warnNullVol < 5) {
            G4cerr << "B5HadCalorimeterSD::ProcessHits: null touchable volume while decoding crystal indices"
                   << G4endl;
            ++warnNullVol;
        }
        return false;
    }

    // Legacy geometries may store flattened crystal copy IDs (0..1079) at level 1.
    G4int rawRow = cellPhysical->GetCopyNo();
    G4int rawCol = columnPhysical->GetCopyNo();
    G4int rowNo = rawRow;
    G4int columnNo = rawCol;

    if (rowNo < 0 || rowNo >= 30 || columnNo < 0 || columnNo >= 36) {
        if (rawCol >= 0 && rawCol < 1080) {
            rowNo = rawCol / 36;
            columnNo = rawCol % 36;
        }
    }

    if (rowNo < 0 || rowNo >= 30 || columnNo < 0 || columnNo >= 36) {
        static G4int warnBadIndex = 0;
        sValidDepth = false;
        if (warnBadIndex < 10) {
            G4cerr << "B5HadCalorimeterSD::ProcessHits: cannot decode crystal index from rawRow="
                   << rawRow << " rawCol=" << rawCol << G4endl;
            ++warnBadIndex;
        }
        return false;
    }

    G4int hitID = columnNo + 36 * rowNo;            // 0 - 1079
    if (!fHitsCollection || hitID < 0 || hitID >= fHitsCollection->entries()) {
        sValidDepth = false;
        static G4int warnBadHitID = 0;
        if (warnBadHitID < 10) {
            G4cerr << "B5HadCalorimeterSD::ProcessHits: invalid hitID=" << hitID
                   << " entries=" << (fHitsCollection ? fHitsCollection->entries() : -1)
                   << G4endl;
            ++warnBadHitID;
        }
        return false;
    }

    B5HadCalorimeterHit* hit = (*fHitsCollection)[hitID];
    if (!hit) {
        sValidDepth = false;
        return false;
    }

    // Count optical photons from scintillation/cerenkov.
    G4int sc = 0;
    G4int ce = 0;

    G4Track* track = step->GetTrack();
    if (!track) return false;
    const PhotonSlot slot = GetPhotonSlot(*track);

    // secondaries recorded in this step (may be nullptr)
    const std::vector<const G4Track*>* secondaries = step->GetSecondaryInCurrentStep();
    if (secondaries) {
        for (size_t i = 0; i < secondaries->size(); ++i) {
            const G4Track* sec = secondaries->at(i);
            if (!sec) continue;
            G4int secParent = sec->GetParentID();

            // optical photon counting as before
            if (secParent > 0 &&
                sec->GetDynamicParticle()->GetParticleDefinition() == G4OpticalPhoton::OpticalPhotonDefinition()) {
                G4String creator = "Unknown";
                if (sec->GetCreatorProcess()) creator = sec->GetCreatorProcess()->GetProcessName();
                if (creator == "Scintillation") sc++;
                else if (creator == "Cerenkov") ce++;
            }
        }
    }

    G4int PID = track->GetDynamicParticle()->GetParticleDefinition()->GetPDGEncoding();

    // A converted photon's descendants can deposit energy but cannot set
    // the direct primary's crystal-entry flag or position.
    const bool firstEntry = (slot == PhotonSlot::First && !fPhot1HitFlag)
                         || (slot == PhotonSlot::Second && !fPhot2HitFlag);
    const bool directEntry = firstEntry && PID == 22 && track->GetParentID() == 0 &&
                             prePoint->GetStepStatus() == fGeomBoundary;
    const auto& transform = touchable->GetHistory()->GetTopTransform();
    const auto* crystal = touchable->GetVolume();
    const auto* box = crystal ? dynamic_cast<const G4Box*>(crystal->GetLogicalVolume()->GetSolid()) : nullptr;
    const double halfLength = box ? box->GetZHalfLength() : 0.;
    const double tolerance = 64. * G4GeometryTolerance::GetInstance()->GetSurfaceTolerance();
    if ((directEntry || edep > 0.) && !(halfLength > 0. && std::isfinite(2. * halfLength)))
        sValidDepth = false;
    if ((directEntry || edep > 0.) && sValidDepth) {
        const auto entryLocal = transform.TransformPoint(prePoint->GetPosition());
        double zFront = entryLocal.z() + halfLength;
        if (!std::isfinite(zFront) || zFront < -tolerance || zFront > 2. * halfLength + tolerance)
            sValidDepth = false;
        if (directEntry) {
            const auto slotIndex = slot == PhotonSlot::First ? 0 : 1;
            fFront[slotIndex] = std::abs(zFront) <= tolerance;
            zFront = fFront[slotIndex] ? 0. : std::clamp(zFront, 0., 2. * halfLength);

            if (slot == PhotonSlot::First) {
                fPhot1HitFlag  = true;
                fPhot1Pos = G4ThreeVector(entryLocal.x(), entryLocal.y(), zFront);
                fPhot1Col = hitID % 36;
                fPhot1Row = hitID / 36;
            } else {
                fPhot2HitFlag  = true;
                fPhot2Pos = G4ThreeVector(entryLocal.x(), entryLocal.y(), zFront);
                fPhot2Col = hitID % 36;
                fPhot2Row = hitID / 36;
            }
        }
        if (edep > 0. && sValidDepth) {
            // Both endpoints must use the pre-step crystal frame; the post
            // touchable can already refer to a neighbour. Assign the full
            // step deposit to the midpoint without changing transport steps.
            const double end = transform.TransformPoint(postPoint->GetPosition()).z() + halfLength;
            const double length = 2. * halfLength;
            if (!std::isfinite(edep) || !std::isfinite(end) ||
                end < -tolerance || end > length + tolerance) {
                sValidDepth = false;
            } else {
                const double depthCm = std::clamp(.5 * (zFront + end), 0., length) / CLHEP::cm;
                const double lengthCm = length / CLHEP::cm;
                if (sDepthProfiles[0].Add(edep, depthCm, lengthCm)) {
                    sBlockDepth[hitID].Add(edep, depthCm);
                    if (slot == PhotonSlot::First) sValidDepth = sDepthProfiles[1].Add(edep, depthCm, lengthCm);
                    else if (slot == PhotonSlot::Second) sValidDepth = sDepthProfiles[2].Add(edep, depthCm, lengthCm);
                } else {
                    sValidDepth = false;
                }
            }
        }
    }

    // Save transform/pos for rendering on first touch
    if (hit->GetColumnID() < 0) {
        hit->SetColumnID(columnNo);
        hit->SetRowID(rowNo);
        // The sensitive solid is the deepest (Crystal) touchable, not its
        // flattened Single or the shared temperature-box mother.
        const auto transform = touchable->GetHistory()->GetTopTransform().Inverse();
        hit->SetRot(transform.NetRotation());
        hit->SetPos(transform.NetTranslation());
        if (const auto* crystal = touchable->GetVolume()) {
            hit->SetCrystalSolid(dynamic_cast<const G4Box*>(crystal->GetLogicalVolume()->GetSolid()));
        }
    }

    // Add energy deposition to the per-cell hit record
    if (edep > 0.) {
        hit->AddEdep(edep);
        hit->SetPID(PID);
        hit->AddOPInt_sc(sc);
        hit->AddOPInt_ce(ce);
        if (slot == PhotonSlot::First) {
            fPhot1Edep += edep;
            sPhotonBlockEdep[hitID][0] += edep;
        } else if (slot == PhotonSlot::Second) {
            fPhot2Edep += edep;
            sPhotonBlockEdep[hitID][1] += edep;
        }
    }

    return true;
}
