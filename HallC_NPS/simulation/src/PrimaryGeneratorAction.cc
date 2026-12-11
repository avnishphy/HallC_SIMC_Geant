// PrimaryGeneratorAction.cc
#include "PrimaryGeneratorAction.hh"
#include "EventAction.hh"
#include "PhotonIdentity.hh"
#include "SimcInput.hh"

#include "G4Event.hh"
#include "G4ParticleTable.hh"
#include "G4ParticleDefinition.hh"
#include "G4PrimaryParticle.hh"
#include "G4PrimaryVertex.hh"
#include "G4SystemOfUnits.hh"
#include "G4Exception.hh"
#include "G4UnitsTable.hh"
#include "G4ThreeVector.hh"

#include "TVector3.h"
#include "TLorentzVector.h"

#include <cmath>
#include <exception>

// =====================
// Unit conversion
// =====================
constexpr double MeV_to_GeV = 1.0e-3;

PrimaryGeneratorAction::PrimaryGeneratorAction(EventAction* action, SimcInput& input)
    : fEventAction(action), fInput(input)
{}

void PrimaryGeneratorAction::GeneratePrimaries(G4Event* event)
{
    if (fNextEntry >= fInput.Entries()) {
        // Further interactive BeamOn commands at EOF must not write dummy rows.
        G4cerr << "PrimaryGeneratorAction: reached end of SIMC entries ("
               << fNextEntry << " >= " << fInput.Entries() << ")" << G4endl;
        event->SetEventAborted();
        return;
    }
    SimcInput::Primaries input;
    try {
        input = fInput.Read(fNextEntry);
    } catch (const std::exception& e) {
        event->SetEventAborted();
        fEventAction->FailRun(e.what());
        return;
    }
    const auto thisEntry = fNextEntry++;
    const auto& [Pgamma1x, Pgamma1y, Pgamma1z, Egamma1] = input.first;
    const auto& [Pgamma2x, Pgamma2y, Pgamma2z, Egamma2] = input.second;
    const auto& [vtx_x, vtx_y, vtx_z] = input.vertex;

    // ---- Momentum vectors (SIMC frame, SIMC provides MeV) ----
    // Convert MeV -> GeV for TLorentzVector storage.
    // TVector3 p1_nps_mev(Pgamma1x, Pgamma1y, Pgamma1z);
    // TVector3 p2_nps_mev(Pgamma2x, Pgamma2y, Pgamma2z);

    TVector3 p1_nps_mev(Pgamma1y, -Pgamma1x, Pgamma1z);
    TVector3 p2_nps_mev(Pgamma2y, -Pgamma2x, Pgamma2z);

    TVector3 p1_nps = p1_nps_mev * MeV_to_GeV; // now in GeV
    TVector3 p2_nps = p2_nps_mev * MeV_to_GeV; // now in GeV

    // The existing SIMC export is already in the required convention after
    // the component mapping above. No extra NPS-angle rotation is applied.
    const TVector3& p1_hall = p1_nps;
    const TVector3& p2_hall = p2_nps;
    const double E1_GeV = Egamma1 * MeV_to_GeV;
    const double E2_GeV = Egamma2 * MeV_to_GeV;
    TLorentzVector L_phot1_final, L_phot2_final;

    // ---- Store TLorentzVectors (GeV) ----
    L_phot1_final.SetPxPyPzE(
        p1_hall.X(),
        p1_hall.Y(),
        p1_hall.Z(),
        E1_GeV
    );

    L_phot2_final.SetPxPyPzE(
        p2_hall.X(),
        p2_hall.Y(),
        p2_hall.Z(),
        E2_GeV
    );

    // ---- Vertex (SIMC vertex is in cm) -> convert to internal units (CLHEP::cm)
    // main%target%x = beam right looking along beam direction
    // main%target%y = up, towards hall ceiling
    // main%target%z = along beam direction
    const double vx = -1*vtx_x * CLHEP::cm; // SIMC target coordinates left handed
    const double vy = vtx_y * CLHEP::cm;
    const double vz = vtx_z * CLHEP::cm;

    // ---- Inform EventAction (TLorentzVectors are in GeV; vertex in CLHEP units (mm)) ----
    if (fEventAction) {
        fEventAction->DefinePrimaries(
            L_phot1_final,
            L_phot2_final,
            vx, vy, vz,
            thisEntry
        );
    }

    // ---- Geant4 primary vertex (Geant4 expects momenta in internal units) ----
    auto* vertex = new G4PrimaryVertex(G4ThreeVector(vx, vy, vz), 0.0);

    auto* gamma = G4ParticleTable::GetParticleTable()->FindParticle("gamma");
    if (!gamma) {
        G4Exception("PrimaryGeneratorAction",
                    "NO_GAMMA",
                    FatalException,
                    "Gamma particle not found in G4ParticleTable.");
        delete vertex;
        return;
    }

    // Convert momenta from GeV -> internal units using CLHEP::GeV when constructing G4PrimaryParticle.
    const double g1_px = L_phot1_final.Px() * CLHEP::GeV;
    const double g1_py = L_phot1_final.Py() * CLHEP::GeV;
    const double g1_pz = L_phot1_final.Pz() * CLHEP::GeV;

    const double g2_px = L_phot2_final.Px() * CLHEP::GeV;
    const double g2_py = L_phot2_final.Py() * CLHEP::GeV;
    const double g2_pz = L_phot2_final.Pz() * CLHEP::GeV;

    auto* g1 = new G4PrimaryParticle(gamma, g1_px, g1_py, g1_pz);
    auto* g2 = new G4PrimaryParticle(gamma, g2_px, g2_py, g2_pz);
    SetPrimaryPhotonSlot(*g1, PhotonSlot::First);
    SetPrimaryPhotonSlot(*g2, PhotonSlot::Second);

    vertex->SetPrimary(g1);
    vertex->SetPrimary(g2);

    event->AddPrimaryVertex(vertex);

}
