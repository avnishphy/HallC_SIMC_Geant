// EventAction.cc

#include "EventAction.hh"
#include "AvnishWfClustering.hh"
#include "DetectorConstruction.hh"
#include "NpsDetectorDisplay.hh"
#include "NpsSimulationReport.hh"

#include "RunAction.hh"
#include "HistoManager.hh"

#include "G4RunManager.hh"
#include "G4Event.hh"
#include "G4Run.hh"

#include "B5HadCalorimeterHit.hh"
#include "B5HadCalorimeterSD.hh"
#include "PhotonClusterMatch.hh"
#include "G4HCofThisEvent.hh"
#include "G4VHitsCollection.hh"
#include "G4SDManager.hh"
#include "G4ios.hh"

#include "CrystalCoverHit.hh"
#include "CrystalFrontCoverHit.hh"
#include "PMTcoverHit.hh"
#include "FluxHit.hh"

#include "dvcsGlobals.hh"

#include "TProcessID.h"

#include <TRandom2.h>
#include <cmath>
#include <iostream>
#include <algorithm>
#include <ctime>
#include <vector>

#include "G4SystemOfUnits.hh"                // Geant4 units (mm, cm, GeV, etc.)
#include "CLHEP/Units/SystemOfUnits.h"      // CLHEP::cm used elsewhere in code

time_t t_int = time(0); // initial time stamp

namespace {
// Historical NPS reconstruction compensation. Applied to block energies before
// trigger/clustering; SIMC truth and ancestry-tagged phot{1,2}_Ecal stay raw.
constexpr G4double kClusterTimeMinNs = -5.;
constexpr G4double kClusterTimeMaxNs = 5.;

std::array<double, 2> ClusterCentroidCm(TCaloCluster& cluster, ReplayMode mode)
{
    if (mode == ReplayMode::Waveform) {
        // Keep the NPS_SOFT waveform centroid with the Hall C waveform grid.
        Float_t usedW0 = 0.;
        cluster.Analyze(true, kClusterTimeMinNs, kClusterTimeMaxNs,
                        ReplayCentroidW0(mode), usedW0);
        return {cluster.GetX(), cluster.GetY()};
    }

    // Membership and energies are already fixed by TCaloEvent. Geant
    // populates identical zero-time pulses, so GetBlockEnergy() is the
    // same energy used by clustering and the waveform Analyze call.
    double energy = 0.;
    for (int i = 0; i < cluster.GetClusSize(); ++i)
        energy += cluster.GetBlock(i)->GetBlockEnergy();
    double weightSum = 0.;
    std::array<double, 2> centroid{};
    for (int i = 0; i < cluster.GetClusSize(); ++i) {
        auto* block = cluster.GetBlock(i);
        const double weight = Pass2CentroidWeight(block->GetBlockEnergy(), energy);
        const auto center = Pass2BlockCenterCm(block->GetBlockNumber());
        centroid[0] += weight * center[0];
        centroid[1] += weight * center[1];
        weightSum += weight;
    }
    if (weightSum <= 0.) return {-100., -100.}; // HCANA clX/clY convention
    return {centroid[0] / weightSum, centroid[1] / weightSum};
}
}

EventAction::EventAction(RunAction* run, HistoManager* histo,
                         const DetectorConstruction* detector, ReplayMode replayMode)
    : G4UserEventAction(),
      fRunAct(run),
      fHistoManager(histo),
      fDetector(detector),
      fReplayMode(replayMode),
      fEvtNb(-1),
      fHCHCID(-1),
      fHadCalEdep(),
      fPID(),
      fOP_sc(),
      fOP_ce(),
      fCrystCoverHCID(-1),
      fCrystCoverOP(),
      fCrystFrontCoverHCID(-1),
      fCrystFrontCoverOP(),
      fPMTcoverHCID(-1),
      fPMTcoverOP(),
      fFluxEne(),
      fFlxHCID(-1),
      fFluxEnergy(-999),
      fFluxPID(-999),
      fPos(-999),
      hit_HMS(0),
      M_targ(-999.),
      fSmeared_vertex_z(-999.),
      fVertex_z(-999.),
      fEnergyAbs(0.), fEnergyGap(0.),
      fTrackLAbs(0.), fTrackLGap(0.),
      fPrintModulo(0)
{
    fPrintModulo = 100;
    fHadCalEdep.resize(1080,0.0);
    fPID.resize(1080,0);
    fOP_sc.resize(1080,0);
    fOP_ce.resize(1080,0);
    fCrystCoverOP.resize(1080,0);
    fCrystFrontCoverOP.resize(1080,0);
    fPMTcoverOP.resize(1080,0);
    fFluxEne = 0.;

    G4int run_number = dvcsGlobals::run_number;
    // fillDB_blockpos.C populates the 30-by-36 waveform grid from run 1500.
    // TCaloEvent and its clusters share this geometry. Pass2 uses the same
    // neighbour tables, with its own positions for centroids.
    if (fReplayMode != ReplayMode::AvnishWfCalibrated) {
        TCaloBase(run_number).GetGeometry()->InitRegularGrid(30, 36, kWaveformBlockPitchCm);
        calo_evt = new TCaloEvent(run_number);
    }

    // initialize TLVs to zero
    L_calo_phot1.SetPxPyPzE(0,0,0,0);
    L_calo_phot2.SetPxPyPzE(0,0,0,0);

    G4int target_gen_proc_type = dvcsGlobals::target_gen_proc_type;
    if( target_gen_proc_type == 0 || target_gen_proc_type == 1 || target_gen_proc_type ==2){
        if(target_gen_proc_type == 0) {M_targ = 0.9383;}
        else if( target_gen_proc_type == 1 ) {M_targ = 0.939565378;}
        else if( target_gen_proc_type == 2 ) {M_targ = 1.875612859;}
    } else {
        G4cerr << "EventAction: wrong target mass type; exiting" << G4endl;
        exit(1);
    }

    // initialize arrays with sentinel values
    for (int i=0;i<6;++i) { fPx[i] = fPy[i] = fPz[i] = fE[i] = -999.; }
}

EventAction::~EventAction()
{
    if(calo_evt) { delete calo_evt; calo_evt = nullptr; }
}

void EventAction::BeginOfEventAction(const G4Event* evt)
{
    fEvtNb = evt->GetEventID();

    G4Run* run = static_cast<G4Run*>( G4RunManager::GetRunManager()->GetNonConstCurrentRun() );
    G4int nOfEvents = 0;
    if (run) nOfEvents = run->GetNumberOfEventToBeProcessed();

    // Print status safely (avoid fmod / division by zero)
    if (nOfEvents > 0) {
        // print every 10% or at least every event 1 when run < 10
        G4int step = std::max(1, nOfEvents / 10);
        if ((fEvtNb % step) == 0) {
            time_t t_now = time(0);
            time_t t_diff = t_now - t_int;
            // produce a friendly elapsed time format (hh:mm:ss)
            int hours = static_cast<int>(t_diff / 3600);
            int mins  = static_cast<int>((t_diff % 3600) / 60);
            int secs  = static_cast<int>(t_diff % 60);
            G4double status = 100.0 * (double(fEvtNb) / double(nOfEvents));
            std::cout << "=> Event " << fEvtNb << " starts ( " << status << "%, "
                      << hours << ":" << mins << ":" << secs << " passed )" << std::endl;
        }
    }

    if (fEvtNb % fPrintModulo == 0){
        fEnergyAbs = fEnergyGap = 0.;
        fTrackLAbs = fTrackLGap = 0.;
        fFluxEne = 0.;
    }
    if (fHCHCID==-1){
        G4SDManager* sdManager = G4SDManager::GetSDMpointer();
        fHCHCID = sdManager->GetCollectionID("HadCalorimeter/HadCalorimeterColl");
    }
    if (fCrystCoverHCID==-1){
        G4SDManager* sdManager = G4SDManager::GetSDMpointer();
        fCrystCoverHCID = sdManager->GetCollectionID("CrystalCover/CrystalCoverColl");
    }
    if (fCrystFrontCoverHCID==-1){
        G4SDManager* sdManager = G4SDManager::GetSDMpointer();
        fCrystFrontCoverHCID = sdManager->GetCollectionID("CrystalFrontCover/CrystalFrontCoverColl");
    }
    if (fPMTcoverHCID==-1){
        G4SDManager* sdManager = G4SDManager::GetSDMpointer();
        fPMTcoverHCID = sdManager->GetCollectionID("PMTcover/PMTcoverColl");
    }
    if (fFlxHCID==-1){
        G4SDManager* sdManager = G4SDManager::GetSDMpointer();
        fFlxHCID = sdManager->GetCollectionID("Flux/FluxColl");
    }

    if( dvcsGlobals::hit_HMS_CALO_flag ){
        for (int i=0;i<6;++i){ fPx[i]=0.; fPy[i]=0.; fPz[i]=0.; fE[i]=0.; }
    }
    fHistoManager->SetEvtNb(fEvtNb);
}

void EventAction::FailRun(const std::string& reason)
{
    fHistoManager->Fail(reason);
    G4RunManager::GetRunManager()->AbortRun(true);
}

void EventAction::EndOfEventAction(const G4Event* evt)
{
    // An invalid/exhausted SIMC entry must not replace the last visible event.
    if (evt->IsAborted() || fHistoManager->Failed()) return;

    // accumulate statistics
    if (fRunAct) fRunAct->fillPerEvent(fEnergyAbs, fEnergyGap, fTrackLAbs, fTrackLGap);

    G4HCofThisEvent* hce = evt->GetHCofThisEvent();
    if (!hce){
        FailRun("SIMC entry " + std::to_string(fSimcEntry) + ": No hits collection of this event found.");
        return;
    }

    const auto collection = [&](int id) {
        return id >= 0 && static_cast<std::size_t>(id) < hce->GetCapacity() ? hce->GetHC(id) : nullptr;
    };

    // Retrieve mandatory hit collections safely
    auto* hcHC = dynamic_cast<B5HadCalorimeterHitsCollection*>( collection(fHCHCID) );
    if (!hcHC){
        FailRun("SIMC entry " + std::to_string(fSimcEntry) + ": Had calorimeter hits collection not found.");
        return;
    }

    auto* CrystCoverHC = dynamic_cast<CrystalCoverHitsCollection*>( collection(fCrystCoverHCID) );
    if (!CrystCoverHC) {
        FailRun("SIMC entry " + std::to_string(fSimcEntry) + ": Crystal cover hits collection not found.");
        return;
    }

    auto* CrystFrontCoverHC = dynamic_cast<CrystalFrontCoverHitsCollection*>( collection(fCrystFrontCoverHCID) );
    if (!CrystFrontCoverHC) {
        FailRun("SIMC entry " + std::to_string(fSimcEntry) + ": Crystal front cover hits collection not found.");
        return;
    }

    auto* PMTcoverHC = dynamic_cast<PMTcoverHitsCollection*>( collection(fPMTcoverHCID) );
    if (!PMTcoverHC) {
        FailRun("SIMC entry " + std::to_string(fSimcEntry) + ": PMT cover hits collection not found.");
        return;
    }

    // --------------------------
    // 1) Fill per-crystal arrays & histograms (keeps existing behavior)
    // --------------------------
    const size_t nCrystalsSim = static_cast<size_t>(hcHC->entries());
    if (nCrystalsSim != 1080 || !B5HadCalorimeterSD::ValidDepth()) {
        FailRun("SIMC entry " + std::to_string(fSimcEntry) + ": incomplete crystal hits or invalid physical deposition depth");
        return;
    }
    const size_t toLoop = nCrystalsSim;
    const bool collectReport = fReport && fReport->Collecting();
    NpsDetectorDisplay::Deposits rawDeposits;
    for (size_t ii = 0; ii < toLoop; ++ii) {
        G4int i = static_cast<G4int>(ii);
        B5HadCalorimeterHit* hit = (*hcHC)[i];
        if (!hit) {
            FailRun("SIMC entry " + std::to_string(fSimcEntry) + ": missing crystal hit record " + std::to_string(i));
            return;
        }
        G4double eDep = hit->GetEdep();           // Geant4 energy units (MeV)
        G4int PID = hit->GetPID();
        fHadCalEdep[i] = eDep * kCaloEnergyScale; // corrected MeV written to edep[]
        fPID[i] = PID;

        CrystalCoverHit* CChit = nullptr;
        CrystalFrontCoverHit* CFChit = nullptr;
        PMTcoverHit* PMTChit = nullptr;
        if (static_cast<size_t>(CrystCoverHC->entries()) > ii) CChit = (*CrystCoverHC)[i];
        if (static_cast<size_t>(CrystFrontCoverHC->entries()) > ii) CFChit = (*CrystFrontCoverHC)[i];
        if (static_cast<size_t>(PMTcoverHC->entries()) > ii) PMTChit = (*PMTcoverHC)[i];

        G4double sc = hit->GetOPInt_sc();
        G4double ce = hit->GetOPInt_ce();
        fOP_sc[i] = sc;
        fOP_ce[i] = ce;

        fCrystCoverOP[i] = (CChit ? CChit->GetOPInt() : 0);
        fCrystFrontCoverOP[i] = (CFChit ? CFChit->GetOPInt() : 0);
        fPMTcoverOP[i] = (PMTChit ? PMTChit->GetOPInt() : 0);

        // send to histogram manager
        fHistoManager->SetEnergyandPID(i, fPID[i], fHadCalEdep[i],
                                      fOP_sc[i], fOP_ce[i],
                                      fCrystCoverOP[i], fCrystFrontCoverOP[i], fPMTcoverOP[i]);
    }

    // --------------------------
    if (collectReport || fDetectorDisplay) {
        rawDeposits.fill(0.);
        for (size_t i = 0; i < toLoop; ++i)
            if (auto* hit = (*hcHC)[i]) rawDeposits[i] = hit->GetEdep();
        if (fDetectorDisplay) fDetectorDisplay->ShowEvent(fSimcEntry, fEvtNb, rawDeposits);
    }

    // 2) Reconstruct clusters and associate their raw deposits.
    // --------------------------
    std::array<PhotonClusterMatch, 2> photonClusters{};
    std::vector<Double_t> clust_x;
    std::vector<Double_t> clust_y;
    std::vector<Double_t> clust_E;
    std::vector<Int_t> clustSize;
    std::vector<double> clusterDepth, clusterWidth;
    NpsSimulationReport::Clusters reportClusters;
    // Keep all output vectors, raw depth moments, ancestry matches and PDF
    // outlines in the order supplied by the selected reconstruction.
    const auto storeCluster = [&](double energy, double x, double y, const std::vector<int>& blocks) {
        clust_x.push_back(x);
        clust_y.push_back(y);
        clust_E.push_back(energy);
        clustSize.push_back(static_cast<int>(blocks.size()));
        if (collectReport) reportClusters.emplace_back(blocks.begin(), blocks.end());
        std::array<double, 2> deposit{};
        NpsDepthMoments depth;
        for (int blockId : blocks) {
            depth.Merge(B5HadCalorimeterSD::BlockDepth(blockId));
            const auto blockDeposit = B5HadCalorimeterSD::PhotonBlockEdep(blockId);
            deposit[0] += blockDeposit[0];
            deposit[1] += blockDeposit[1];
        }
        clusterDepth.push_back(depth.Mean());
        clusterWidth.push_back(depth.Rms());
        ConsiderPhotonCluster(static_cast<int>(clust_x.size()) - 1, deposit, photonClusters);
    };

    if (fReplayMode == ReplayMode::AvnishWfCalibrated) {
        try {
            for (const auto& cl : AvnishWf::Reconstruct(fHadCalEdep))
                storeCluster(cl.energyGeV, cl.xCm, cl.yCm, cl.blocks);
        } catch (const std::exception& e) {
            FailRun("SIMC entry " + std::to_string(fSimcEntry) + ": " + e.what());
            return;
        }
    } else if (!calo_evt) {
        FailRun("SIMC entry " + std::to_string(fSimcEntry) + ": unavailable calorimeter reconstruction state");
        return;
    } else {
        // Clear previous event contents (TCaloEvent keeps state across events)
        calo_evt->Clear();

        const G4int kNTotalBlocks = 1080;
        // Fill blocks 0..1079. If hcHC doesn't contain that many entries, treat missing blocks as zero energy.
        for (G4int ib = 0; ib < kNTotalBlocks; ++ib) {
            G4double eDep_mev = 0.0;
            if (static_cast<size_t>(ib) < nCrystalsSim) {
                B5HadCalorimeterHit* hit = (*hcHC)[ib];
                if (hit) eDep_mev = hit->GetEdep();
            }
            // NPS_SOFT receives corrected GeV, so trigger and clust_E use same scale.
            G4double energy_GeV = eDep_mev * kCaloEnergyScale * 1e-3;

            // Add block and populate
            TCaloBlock* block = calo_evt->AddBlock(ib);
            if (block) {
                block->AddPulse(energy_GeV, 0.0);   // energy in GeV, time in ns (0 default)
                block->SetBlockEnergy(energy_GeV);  // ensure GetBlockEnergy() returns the same energy
            }
        }

        // Legacy wf and pass2 filter blocks before clustering.
        calo_evt->TriggerSim(kOffline2x2ThresholdGeV);
        calo_evt->DoClustering(kClusterTimeMinNs, kClusterTimeMaxNs);

        const G4int Nb_clust = calo_evt->GetNbClusters();
        std::vector<int> blocks;
        for (G4int ic = 0; ic < Nb_clust; ++ic) {
            TCaloCluster* cl = calo_evt->GetCluster(ic);
            if (!cl) continue;
            const auto centroid = ClusterCentroidCm(*cl, fReplayMode);
            blocks.clear();
            for (int ib = 0; ib < cl->GetClusSize(); ++ib) {
                auto* block = cl->GetBlock(ib);
                if (!block || block->GetBlockNumber() < 0 || block->GetBlockNumber() >= kNTotalBlocks) {
                    FailRun("SIMC entry " + std::to_string(fSimcEntry) + ": invalid cluster member");
                    return;
                }
                blocks.push_back(block->GetBlockNumber());
            }
            storeCluster(cl->GetEnergy(), centroid[0], centroid[1], blocks);
        }
    }
    if (clust_E.size() >= 2 && hit_HMS) {
        fHistoManager->SetCaloData1(clust_E[0], clust_x[0], clust_y[0], clustSize[0]);
        fHistoManager->SetCaloData2(clust_E[1], clust_x[1], clust_y[1], clustSize[1]);
    }
    fHistoManager->SetClusters(clust_x, clust_y, clust_E, clustSize);

    // --------------------------
    // 3) Per-photon SD info and fill photon ntuple
    // --------------------------
    // TRUE HIT POSITIONS (Geant4):
    // - Use the Geant4 local coordinates of the first direct crystal entry.
    // - Add block centers from DetectorConstruction's physical placement/pitch.
    // - No clustering weights or cluster-derived positions are used here.
    // --------------------------
    bool phot1_hit = B5HadCalorimeterSD::Phot1Hit();
    bool phot2_hit = B5HadCalorimeterSD::Phot2Hit();

    // default values if SD not set
    double phot1_hitx = -999., phot1_hity = -999., phot1_hitz = -999.;
    double phot2_hitx = -999., phot2_hity = -999., phot2_hitz = -999.;
    const double phot1_deposit = B5HadCalorimeterSD::Phot1Edep();
    const double phot2_deposit = B5HadCalorimeterSD::Phot2Edep();
    // Keep the no-observation sentinel, but do not discard energy from
    // upstream conversions merely because the original gamma did not enter.
    const double phot1_Ecal = (phot1_hit || phot1_deposit > 0.) ? phot1_deposit / CLHEP::GeV : -999.;
    const double phot2_Ecal = (phot2_hit || phot2_deposit > 0.) ? phot2_deposit / CLHEP::GeV : -999.;

    if (phot1_hit && fDetector) {
        auto p1_local = B5HadCalorimeterSD::Phot1Pos();
        const int columnNo = B5HadCalorimeterSD::Phot1Col();
        const int rowNo = B5HadCalorimeterSD::Phot1Row();

        if (columnNo >= 0 && rowNo >= 0) {
            // Local hit position on the crystal face (mm -> cm)
            const double localX_cm = p1_local.x() / CLHEP::cm;
            const double localY_cm = p1_local.y() / CLHEP::cm;

            // Match DetectorConstruction placement exactly:
            // X=(14.5-row)*pitchX, Y=(column-17.5)*pitchY. The pitch getters
            // include crystal, both wrapper layers, and inter-crystal gap.
            const double pitchX_cm = fDetector->GetCrystalPitchX() / CLHEP::cm;
            const double pitchY_cm = fDetector->GetCrystalPitchY() / CLHEP::cm;
            phot1_hitx = (14.5 - rowNo) * pitchX_cm + localX_cm;
            phot1_hity = (columnNo - 17.5) * pitchY_cm + localY_cm;
            phot1_hitz = p1_local.z() / CLHEP::cm;  // physical depth from front
        } else {
            G4cout << "WARNING: phot1 hit missing block indices; using local position only" << G4endl;
            phot1_hitx = p1_local.x() / CLHEP::cm;
            phot1_hity = p1_local.y() / CLHEP::cm;
            phot1_hitz = p1_local.z() / CLHEP::cm;
        }

    } else if (phot1_hit && !fDetector) {
        G4cout << "WARNING: phot1 hit but DetectorConstruction not available" << G4endl;
        auto p1 = B5HadCalorimeterSD::Phot1Pos();
        phot1_hitx = p1.x() / CLHEP::cm;
        phot1_hity = p1.y() / CLHEP::cm;
        phot1_hitz = p1.z() / CLHEP::cm;
    }

    if (phot2_hit && fDetector) {
        auto p2_local = B5HadCalorimeterSD::Phot2Pos();
        const int columnNo = B5HadCalorimeterSD::Phot2Col();
        const int rowNo = B5HadCalorimeterSD::Phot2Row();

        if (columnNo >= 0 && rowNo >= 0) {
            const double localX_cm = p2_local.x() / CLHEP::cm;
            const double localY_cm = p2_local.y() / CLHEP::cm;

            const double pitchX_cm = fDetector->GetCrystalPitchX() / CLHEP::cm;
            const double pitchY_cm = fDetector->GetCrystalPitchY() / CLHEP::cm;
            phot2_hitx = (14.5 - rowNo) * pitchX_cm + localX_cm;
            phot2_hity = (columnNo - 17.5) * pitchY_cm + localY_cm;
            phot2_hitz = p2_local.z() / CLHEP::cm;
        } else {
            G4cout << "WARNING: phot2 hit missing block indices; using local position only" << G4endl;
            phot2_hitx = p2_local.x() / CLHEP::cm;
            phot2_hity = p2_local.y() / CLHEP::cm;
            phot2_hitz = p2_local.z() / CLHEP::cm;
        }

    } else if (phot2_hit && !fDetector) {
        G4cout << "WARNING: phot2 hit but DetectorConstruction not available" << G4endl;
        auto p2 = B5HadCalorimeterSD::Phot2Pos();
        phot2_hitx = p2.x() / CLHEP::cm;
        phot2_hity = p2.y() / CLHEP::cm;
        phot2_hitz = p2.z() / CLHEP::cm;
    }

    const int cl1 = photonClusters[0].cluster;
    const int cl2 = photonClusters[1].cluster;

    fHistoManager->SetPhotHit1(phot1_hit,
                              phot1_hitx, phot1_hity, phot1_hitz,
                              cl1 >= 0 ? clust_x[cl1] : -999., cl1 >= 0 ? clust_y[cl1] : -999.,
                              phot1_Ecal, cl1 >= 0 ? clustSize[cl1] : -1);

    fHistoManager->SetPhotHit2(phot2_hit,
                              phot2_hitx, phot2_hity, phot2_hitz,
                              cl2 >= 0 ? clust_x[cl2] : -999., cl2 >= 0 ? clust_y[cl2] : -999.,
                              phot2_Ecal, cl2 >= 0 ? clustSize[cl2] : -1);

    fHistoManager->SetVertexGen(fVertex_x, fVertex_y, fVertex_z);
    fHistoManager->SetDepth(B5HadCalorimeterSD::DepthProfiles(), clusterDepth, clusterWidth,
                           cl1 >= 0 ? clusterDepth[cl1] : kUndefinedDepthCm,
                           cl2 >= 0 ? clusterDepth[cl2] : kUndefinedDepthCm);

    if (!fHistoManager->FillNtupleDVCS()) {
        FailRun("could not record SIMC entry " + std::to_string(fSimcEntry));
        return;
    }
    if (collectReport) {
        const auto* run = G4RunManager::GetRunManager()->GetCurrentRun();
        fReport->Record(fSimcEntry, run ? run->GetRunID() : -1, fEvtNb,
                        rawDeposits, std::move(reportClusters));
    }

    // --------------------------
    // 4) Flux hit (if present)
    // --------------------------
    auto* fluxHC = dynamic_cast<FluxHitsCollection*>( collection(fFlxHCID) );
    if (!fluxHC) {
        // It's acceptable to not have a flux collection for some setups; warn but do not abort.
        G4ExceptionDescription msg;
        msg << "Flux hits collection not found for this event." << G4endl;
        G4Exception("EventAction::EndOfEventAction()", "Code002", JustWarning, msg);
        return;
    }
    if (fluxHC->entries() > 0) {
        FluxHit* fluxhit = (*fluxHC)[0];
        if (fluxhit) {
            G4double energy = fluxhit->GetEdep();
            G4int fluxPID = fluxhit->GetPID();
            G4ThreeVector position = fluxhit->GetPos();
            fFluxEnergy = energy;
            fFluxPID = fluxPID;
            fPos = position;
            // store for histograms if desired
            fHistoManager->SetFluxSphereEnergyandPID(fluxPID, energy, position);
        }
    }
}

void EventAction::DefinePrimaries(const TLorentzVector& L_phot1_final,
                                  const TLorentzVector& L_phot2_final,
                                  G4double vertex_x, G4double vertex_y, G4double vertex_z, Long64_t simcEntryIndex)
{
    // Store TLVs by value
    L_calo_phot1 = L_phot1_final;
    L_calo_phot2 = L_phot2_final;

    // Fill only photon-related indices (legacy layout uses indices 2 and 3)
    fPx[2] = L_calo_phot1.Px();
    fPy[2] = L_calo_phot1.Py();
    fPz[2] = L_calo_phot1.Pz();
    fE[2]  = L_calo_phot1.E();

    fPx[3] = L_calo_phot2.Px();
    fPy[3] = L_calo_phot2.Py();
    fPz[3] = L_calo_phot2.Pz();
    fE[3]  = L_calo_phot2.E();

    // Vertex (unit is mm; converted from SIMC cm to Geant mm in PrimaryGeneratorAction.cc)
    fVertex_x = vertex_x / CLHEP::cm;
    fVertex_y = vertex_y / CLHEP::cm;
    fVertex_z = vertex_z / CLHEP::cm;

    fSimcEntry = simcEntryIndex;


}

G4int EventAction::GetEventNb()
{
    return fEvtNb;
}
