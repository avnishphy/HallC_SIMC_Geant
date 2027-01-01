// HistoManager.cc

#include <TH1D.h>
#include <TFile.h>
#include <TTree.h>
#include <TLeaf.h>
#include <TBranch.h>
#include <TObjArray.h>
#include <TObjString.h>
#include <TNamed.h>
#include <TParameter.h>
#include <TClass.h>
#include <TROOT.h>
#include <TSystem.h>

#include <CLHEP/Units/SystemOfUnits.h>

#include "HistoManager.hh"
#include "ReplayReconstruction.hh"
#include "RunConfigParser.hh"
#include "G4UnitsTable.hh"

#include "SimcInput.hh"
#include "G4SystemOfUnits.hh"
#include "G4PhysicalConstants.hh"
#include "G4ios.hh"

#include <iostream>
#include <memory>
#include <stdexcept>
#include <sstream>
#include <cstring>
#include <map>
#include <string>
#include <cmath>
#include <vector>

// -----------------------------------------------------------------------------
// File-static cluster buffers (persist across Fill() calls). These are used
// as addresses for the TTree branches so we don't need to change the class
// layout in the header.
static Int_t sNbClusters = 0;
static std::vector<Double_t> sClust_E;
static std::vector<Double_t> sClust_X;
static std::vector<Double_t> sClust_Y;
static std::vector<Int_t> sClust_Size;
// -----------------------------------------------------------------------------

HistoManager::HistoManager()
    : fRootFile(nullptr),
      fNtuple_DVCS(nullptr)
{
    // initialize default values
    fEvtNb = -1;
    fClust_Ene1 = -999.;
    fClust_X1 = -999.;
    fClust_Y1 = -999.;
    fClust_size1 = -1;
    fClust_Ene2 = -999.;
    fClust_X2 = -999.;
    fClust_Y2 = -999.;
    fClust_size2 = -1;
    fClust_W2 = -999.;
    fPSF = -999.;
    fRIE_Px = fRIE_Py = fRIE_Pz = -999.;
    fGIE_Px = fGIE_Py = fGIE_Pz = -999.;
    fRSE_Px = fRSE_Py = fRSE_Pz = -999.;
    fGSE_Px = fGSE_Py = fGSE_Pz = -999.;
    fRP_Px1 = fRP_Py1 = fRP_Pz1 = -999.;
    fGP_Px1 = fGP_Py1 = fGP_Pz1 = -999.;
    fRP_Px2 = fRP_Py2 = fRP_Pz2 = -999.;
    fGP_Px2 = fGP_Py2 = fGP_Pz2 = -999.;
    fRM = fGM = -999.;
    fRV_Z = -999.;
    fGV_X = fGV_Y = fGV_Z = -999.;
    fRt = fGt = fRxB = fGxB = fRQ2 = fGQ2 = fRphi = fGphi = -999.;
    fX_sum = fX_diff = fX_BH = -999.;
    fRr_val = fGr_val = -999.;

    fEvtNb_ = -1;
    fClust_X_ = fClust_Y_ = fClust_Ene_ = fClust_Px_ = fClust_Py_ = fClust_Pz_ = -999.;

    fFluxEnergy_gamma = fTheta_gamma = fPhi_gamma = -999.;
    fFluxEnergy_pos = fTheta_pos = fPhi_pos = -999.;
    fFluxEnergy_elec = fTheta_elec = fPhi_elec = -999.;
    fFluxEnergy_unknown = -999.;
    fFluxPID_unknown = -999;

    fFluxEvtNb = -1;
    fFluxMomX_OptFiber_gamma = fFluxMomY_OptFiber_gamma = fFluxMomZ_OptFiber_gamma = -999.;
    fFluxMomX_OptFiber_pos = fFluxMomY_OptFiber_pos = fFluxMomZ_OptFiber_pos = -999.;
    fFluxMomX_OptFiber_elec = fFluxMomY_OptFiber_elec = fFluxMomZ_OptFiber_elec = -999.;
    fFluxMomX_OptFiber_unknown = fFluxMomY_OptFiber_unknown = fFluxMomZ_OptFiber_unknown = -999.;

    fFluxEnergy_OptFiber_gamma = fGlobalX_OptFiber_gamma = fGlobalY_OptFiber_gamma = fGlobalZ_OptFiber_gamma = -999.;
    fLocalX_OptFiber_gamma = fLocalY_OptFiber_gamma = fLocalZ_OptFiber_gamma = -999.;

    // zero arrays
    for(int i=0;i<MaxNtuple;i++){
        fEdep[i] = 0.;
        fPID[i] = 0;
        fOP_sc[i] = 0;
        fOP_ce[i] = 0;
        fOP_cover[i] = 0;
        fOP_frontcover[i] = 0;
        fOP_pmtcover[i] = 0;
        fFluxEne[i] = 0.;
        fFluxPID[i] = 0;
    }

    // photon hit defaults
    fPhot1Hit = false;
    fPhot2Hit = false;
    fPhot1_hitx = fPhot1_hity = fPhot1_hitz = -999.;
    fPhot2_hitx = fPhot2_hity = fPhot2_hitz = -999.;
    fPhot1_clustx = fPhot1_clusty = fPhot1_clustz = -999.;
    fPhot2_clustx = fPhot2_clusty = fPhot2_clustz = -999.;
    fPhot1_Ecal = fPhot2_Ecal = -999.;
    fPhot1_clustSize = fPhot2_clustSize = -1;
}

HistoManager::~HistoManager()
{
    if (fRootFile) {
        delete fRootFile;
        fRootFile = nullptr;
    }
}

void HistoManager::Book(const std::string& fileName, SimcInput& input,
                        ReplayMode replayMode, const RunConfig::Entry& geantSettings,
                        int geantRun, const std::string& settingsSource, double crystalLengthCm)
{
    if (!(crystalLengthCm > 0. && std::isfinite(crystalLengthCm)))
        throw std::runtime_error("active crystal length must be positive and finite");
    // Prepare and check the complete schema before opening the staged output.
    auto tree = std::make_unique<TTree>(
        "nerd", "pi0 events generated and reconstructed (merged SIMC + GEANT)", 99, nullptr);
    const auto branch = [&](const char* name, auto* address, auto... descriptor) {
        if (!tree->Branch(name, address, descriptor...))
            throw std::runtime_error(std::string("cannot create Geant branch '") + name + "'");
    };

    // --- Minimal GEANT branches requested by user --- 
    // event number
    branch("evtNb", &fEvtNb, "evtNb/I");

    // per-crystal energy deposition (1080 crystals) - existing array in the class
    branch("edep", fEdep, "edep[1080]/D");

    // --- Photon 1 ---
    branch("phot1_hit", &fPhot1Hit, "phot1_hit/O");

    branch("phot1_hit_x", &fPhot1_hitx, "phot1_hit_x/D");
    branch("phot1_hit_y", &fPhot1_hity, "phot1_hit_y/D");
    branch("phot1_hit_z", &fPhot1_hitz, "phot1_hit_z/D");

    branch("phot1_clust_x", &fPhot1_clustx, "phot1_clust_x/D");
    branch("phot1_clust_y", &fPhot1_clusty, "phot1_clust_y/D");
    branch("phot1_clust_z", &fPhot1_clustz, "phot1_clust_z/D");

    branch("phot1_Ecal", &fPhot1_Ecal, "phot1_Ecal/D");
    branch("phot1_clustSize", &fPhot1_clustSize, "phot1_clustSize/I");

    // branch("phot1_gen_px", &fGP_Px1, "phot1_gen_px/D");
    // branch("phot1_gen_py", &fGP_Py1, "phot1_gen_py/D");
    // branch("phot1_gen_pz", &fGP_Pz1, "phot1_gen_pz/D");

    // --- Photon 2 ---
    branch("phot2_hit", &fPhot2Hit, "phot2_hit/O");

    branch("phot2_hit_x", &fPhot2_hitx, "phot2_hit_x/D");
    branch("phot2_hit_y", &fPhot2_hity, "phot2_hit_y/D");
    branch("phot2_hit_z", &fPhot2_hitz, "phot2_hit_z/D");

    branch("phot2_clust_x", &fPhot2_clustx, "phot2_clust_x/D");
    branch("phot2_clust_y", &fPhot2_clusty, "phot2_clust_y/D");
    branch("phot2_clust_z", &fPhot2_clustz, "phot2_clust_z/D");

    branch("phot2_Ecal", &fPhot2_Ecal, "phot2_Ecal/D");
    branch("phot2_clustSize", &fPhot2_clustSize, "phot2_clustSize/I");

    // branch("phot2_gen_px", &fGP_Px2, "phot2_gen_px/D");
    // branch("phot2_gen_py", &fGP_Py2, "phot2_gen_py/D");
    // branch("phot2_gen_pz", &fGP_Pz2, "phot2_gen_pz/D");

    // Useful generator-level vertex (kept)
    // branch("GV_x", &fGV_X, "GV_x/D");
    // branch("GV_y", &fGV_Y, "GV_y/D");
    // branch("GV_z", &fGV_Z, "GV_z/D");

    // --- NEW: cluster vectors and count ---
    // note: using file-static sClust_* buffers defined above
    branch("nClusters", &sNbClusters, "nClusters/I");
    // Branch std::vector<double> and std::vector<int> directly.
    // ROOT understands std::vector by class name automatically.
    branch("clust_E", &sClust_E);
    branch("clust_X", &sClust_X);
    branch("clust_Y", &sClust_Y);
    branch("clust_Size", &sClust_Size);
    if (replayMode == ReplayMode::AvnishWfCalibrated)
        branch("clust_shower_path_cm", &fClusterShowerPath);

    branch("geant_vtx_x_cm", &fGV_X, "geant_vtx_x_cm/D");
    branch("geant_vtx_y_cm", &fGV_Y, "geant_vtx_y_cm/D");
    branch("geant_vtx_z_cm", &fGV_Z, "geant_vtx_z_cm/D");
    branch("clust_z", &fClusterDepth);
    branch("clust_z_rms", &fClusterDepthRms);

    const std::array<std::string, 3> prefixes{{"edep_", "phot1_edep_", "phot2_edep_"}};
    for (std::size_t i = 0; i < prefixes.size(); ++i) {
        const auto mean = prefixes[i] + "depth_mean_cm";
        const auto rms = prefixes[i] + "depth_rms_cm";
        const auto profile = prefixes[i] + "depth_profile_mev";
        branch(mean.c_str(), &fDepthMean[i], (mean + "/D").c_str());
        branch(rms.c_str(), &fDepthRms[i], (rms + "/D").c_str());
        branch(profile.c_str(), fDepthProfile[i].data(),
               (profile + "[" + std::to_string(kNpsDepthBins) + "]/F").c_str());
    }
    input.MirrorInto(*tree);

    fRootFile = TFile::Open(fileName.c_str(), "RECREATE");
    if (!fRootFile || fRootFile->IsZombie())
        throw std::runtime_error("cannot create staged ROOT output " + fileName);
    fRootFile->cd();
    const auto write = [](auto object) {
        if (object.Write() <= 0)
            throw std::runtime_error(std::string("cannot write ROOT metadata ") + object.GetName());
    };
    write(TNamed("nps_replay_mode", ReplayModeName(replayMode)));
    if (replayMode == ReplayMode::AvnishWfCalibrated)
        write(TNamed("nps_cluster_reconstruction_version", kAvnishWfReconstructionVersion));
    else
        write(TParameter<double>("nps_cluster_centroid_w0", LegacyReplayCentroidW0(replayMode)));
    write(TParameter<double>("nps_offline_2x2_threshold_gev", kOffline2x2ThresholdGeV));
    write(TNamed("geant_settings_csv", settingsSource.c_str()));
    write(TNamed("geant_simc_geometry", geantSettings.geometry.c_str()));
    write(TParameter<int>("geant_run", geantRun));
    write(TParameter<int>("geant_run_min", geantSettings.runBegin));
    write(TParameter<int>("geant_run_max", geantSettings.runEnd));
    write(TParameter<double>("geant_nps_face_distance_cm", geantSettings.npsFaceDistanceCm));
    write(TParameter<int>("nps_depth_nbins", static_cast<int>(kNpsDepthBins)));
    write(TParameter<double>("nps_depth_min_cm", 0.));
    write(TParameter<double>("nps_depth_max_cm", crystalLengthCm));
    write(TParameter<double>("nps_depth_bin_width_cm", crystalLengthCm / kNpsDepthBins));
    write(TNamed("nps_depth_definition",
                 "Crystal-local distance in cm from sensitive front; midpoint of pre/post step; "
                 "raw MeV per equal bin; final bin includes back face; undefined moments are -999"));

    tree->SetDirectory(fRootFile);
    fNtuple_DVCS = tree.release();
    G4cout << "\n----> Staged ROOT output open in " << fileName << G4endl;
}

void HistoManager::Fail(const std::string& reason)
{
    if (!fFailed) G4cerr << "ERROR: " << reason << G4endl;
    fFailed = true;
}

void HistoManager::SetDepth(const NpsDepthProfiles& statistics, const std::vector<double>& clusterDepth,
                           const std::vector<double>& clusterWidth,
                           double firstClusterDepth, double secondClusterDepth)
{
    fClusterDepth = clusterDepth;
    fClusterDepthRms = clusterWidth;
    fPhot1_clustz = firstClusterDepth;
    fPhot2_clustz = secondClusterDepth;
    for (std::size_t i = 0; i < statistics.size(); ++i) {
        fDepthMean[i] = statistics[i].moments.Mean();
        fDepthRms[i] = statistics[i].moments.Rms();
        std::copy(statistics[i].bins.begin(), statistics[i].bins.end(), fDepthProfile[i].begin());
    }
}

bool HistoManager::Save()
{
    if (!IsBooked() || fFailed) return false;
    if (!fRootFile->IsOpen()) return fSavedEntries >= 0;
    const auto entries = fNtuple_DVCS->GetEntries();
    const auto bytesWritten = fRootFile->Write();
    fRootFile->Close();
    if (bytesWritten <= 0 || fRootFile->TestBit(TFile::kWriteError)) {
        G4cerr << "HistoManager::Save: failed writing ROOT output" << G4endl;
        return false;
    }
    fSavedEntries = entries;

    G4cout << "\n----> Histograms and ntuples are saved\n" << G4endl;
    return true;
}

bool HistoManager::FillNtupleDVCS()
{
    // ensure sNbClusters and sClust_* are written as-is by ROOT (they must be up to date)
    if (fFailed) return false;
    if (!fNtuple_DVCS || fNtuple_DVCS->Fill() <= 0 || fRootFile->TestBit(TFile::kWriteError)) {
        Fail("could not fill Geant ROOT event tree");
        return false;
    }
    return true;
}

// Existing small helpers left unchanged (FillNtuple, FillNtupleClust etc.)
// ...

void HistoManager::FillNtupleFluxOptFiber(G4int) {}
void HistoManager::SetFluxEnergyandPID(G4int, G4int, G4double) {}
void HistoManager::FillNtuple2() {}
void HistoManager::FillNtupleFluxSphere(G4int) {}

// Existing SetEnergyandPID / SetEvtNb / SetCaloData1 / SetCaloData2 omitted for brevity,
// assume they remain exactly as in your supplied file.

void HistoManager::SetEnergyandPID(G4int id, G4int PID, G4double edep, G4int sc, G4int ce, G4int opc, G4int opfc, G4int oppc)
{
    if(id < 0 || id >= MaxNtuple) return;
    fEdep[id] = edep;
    // keep PID/op arrays if needed
}

void HistoManager::SetVertexGen(G4double gv_x, G4double gv_y, G4double gv_z) { fGV_X = gv_x; fGV_Y = gv_y; fGV_Z = gv_z; }

// // simple setters
void HistoManager::SetEvtNb(G4int evtNb) { fEvtNb = evtNb; }
void HistoManager::SetCaloData1(G4double clust_ene, G4double clust_x, G4double clust_y, G4int clust_size)
{
    fClust_Ene1 = clust_ene; fClust_X1 = clust_x; fClust_Y1 = clust_y; fClust_size1 = clust_size;
}
void HistoManager::SetCaloData2(G4double clust_ene, G4double clust_x, G4double clust_y, G4int clust_size)
{
    fClust_Ene2 = clust_ene; fClust_X2 = clust_x; fClust_Y2 = clust_y; fClust_size2 = clust_size;
}

void HistoManager::SetPhotRec1(G4double px, G4double py, G4double pz) { fRP_Px1 = px; fRP_Py1 = py; fRP_Pz1 = pz; }
void HistoManager::SetPhotRec2(G4double px, G4double py, G4double pz) { fRP_Px2 = px; fRP_Py2 = py; fRP_Pz2 = pz; }
void HistoManager::SetPhotGen1(G4double px, G4double py, G4double pz) { fGP_Px1 = px; fGP_Py1 = py; fGP_Pz1 = pz; }
void HistoManager::SetPhotGen2(G4double px, G4double py, G4double pz) { fGP_Px2 = px; fGP_Py2 = py; fGP_Pz2 = pz; }

// NEW: accept per-photon hit info (kept unchanged)
void HistoManager::SetPhotHit1(bool hit,
                              G4double hit_x, G4double hit_y, G4double hit_z,
                              G4double clust_x, G4double clust_y,
                              G4double Ecal, G4int clustSize)
{
    fPhot1Hit = hit;
    fPhot1_hitx = hit_x; fPhot1_hity = hit_y; fPhot1_hitz = hit_z;
    fPhot1_clustx = clust_x; fPhot1_clusty = clust_y;
    fPhot1_Ecal = Ecal;
    fPhot1_clustSize = clustSize;
}

void HistoManager::SetPhotHit2(bool hit,
                              G4double hit_x, G4double hit_y, G4double hit_z,
                              G4double clust_x, G4double clust_y,
                              G4double Ecal, G4int clustSize)
{
    fPhot2Hit = hit;
    fPhot2_hitx = hit_x; fPhot2_hity = hit_y; fPhot2_hitz = hit_z;
    fPhot2_clustx = clust_x; fPhot2_clusty = clust_y;
    fPhot2_Ecal = Ecal;
    fPhot2_clustSize = clustSize;
}

// NEW: SetClusters implementation
void HistoManager::SetClusters(const std::vector<Double_t>& clust_x,
                               const std::vector<Double_t>& clust_y,
                               const std::vector<Double_t>& clust_E,
                               const std::vector<Int_t>& clustSize,
                               const std::vector<Double_t>& clusterShowerPath)
{
    // copy into file-static buffers
    sClust_X = clust_x;
    sClust_Y = clust_y;
    sClust_E = clust_E;
    sClust_Size = clustSize;
    fClusterShowerPath = clusterShowerPath;
    sNbClusters = static_cast<Int_t>(sClust_E.size());

    // also keep a convenience copy in member vars if needed elsewhere in code
    // (optional, but harmless)
    if(sNbClusters > 0){
        fClust_Ene1 = sClust_E.size() > 0 ? sClust_E[0] : -999.;
        fClust_X1   = sClust_X.size() > 0 ? sClust_X[0] : -999.;
        fClust_Y1   = sClust_Y.size() > 0 ? sClust_Y[0] : -999.;
        fClust_size1= sClust_Size.size() > 0 ? sClust_Size[0] : -1;
    } else {
        fClust_Ene1 = fClust_X1 = fClust_Y1 = -999.;
        fClust_size1 = -1;
    }
    if(sNbClusters > 1){
        fClust_Ene2 = sClust_E.size() > 1 ? sClust_E[1] : -999.;
        fClust_X2   = sClust_X.size() > 1 ? sClust_X[1] : -999.;
        fClust_Y2   = sClust_Y.size() > 1 ? sClust_Y[1] : -999.;
        fClust_size2= sClust_Size.size() > 1 ? sClust_Size[1] : -1;
    } else {
        fClust_Ene2 = fClust_X2 = fClust_Y2 = -999.;
        fClust_size2 = -1;
    }
}

// Flux setters (unchanged)
void HistoManager::SetFluxSphereEnergyandPID(G4int FluxPID, G4double energy, G4ThreeVector position)
{
    const double pi = M_PI;
    if(FluxPID == 22){
        fFluxEnergy_gamma = energy;
        fTheta_gamma = (180./pi)*(acos(position.z()/sqrt(position.x()*position.x() + position.y()*position.y() + position.z()*position.z())));
        fPhi_gamma = (180./pi)*(atan2(position.y(), position.x()));
    }
    else if(FluxPID == -11){
        fFluxEnergy_pos = energy;
        fTheta_pos = (180./pi)*(acos(position.z()/sqrt(position.x()*position.x() + position.y()*position.y() + position.z()*position.z())));
        fPhi_pos = (180./pi)*(atan2(position.y(), position.x()));
    }
    else if(FluxPID == 11){
        fFluxEnergy_elec = energy;
        fTheta_elec = (180./pi)*(acos(position.z()/sqrt(position.x()*position.x() + position.y()*position.y() + position.z()*position.z())));
        fPhi_elec = (180./pi)*(atan2(position.y(), position.x()));
    }
    else{
        fFluxEnergy_unknown = energy;
        fFluxPID_unknown = FluxPID;
        fTheta_unknown = (180./pi)*(acos(position.z()/sqrt(position.x()*position.x() + position.y()*position.y() + position.z()*position.z())));
        fPhi_unknown = (180./pi)*(atan2(position.y(), position.x()));
    }
}

void HistoManager::SetFluxOptFiberEnergyandPID(G4int evtNb, G4int FluxPID, G4double energy, G4ThreeVector mom, G4ThreeVector position, G4ThreeVector localPosition)
{
    fFluxEvtNb = evtNb;
    if(FluxPID == 22){
        fFluxEnergy_OptFiber_gamma = energy;
        fFluxMomX_OptFiber_gamma = mom.x();
        fFluxMomY_OptFiber_gamma = mom.y();
        fFluxMomZ_OptFiber_gamma = mom.z();
        fGlobalX_OptFiber_gamma = position.x(); fGlobalY_OptFiber_gamma = position.y(); fGlobalZ_OptFiber_gamma = position.z();
        fLocalX_OptFiber_gamma = localPosition.x(); fLocalY_OptFiber_gamma = localPosition.y(); fLocalZ_OptFiber_gamma = localPosition.z();
    }
    else if(FluxPID == -11){
        fFluxEnergy_OptFiber_pos = energy;
        fFluxMomX_OptFiber_pos = mom.x();
        fFluxMomY_OptFiber_pos = mom.y();
        fFluxMomZ_OptFiber_pos = mom.z();
        fGlobalX_OptFiber_pos = position.x(); fGlobalY_OptFiber_pos = position.y(); fGlobalZ_OptFiber_pos = position.z();
        fLocalX_OptFiber_pos = localPosition.x(); fLocalY_OptFiber_pos = localPosition.y(); fLocalZ_OptFiber_pos = localPosition.z();
    }
    else if(FluxPID == 11){
        fFluxEnergy_OptFiber_elec = energy;
        fFluxMomX_OptFiber_elec = mom.x();
        fFluxMomY_OptFiber_elec = mom.y();
        fFluxMomZ_OptFiber_elec = mom.z();
        fGlobalX_OptFiber_elec = position.x(); fGlobalY_OptFiber_elec = position.y(); fGlobalZ_OptFiber_elec = position.z();
        fLocalX_OptFiber_elec = localPosition.x(); fLocalY_OptFiber_elec = localPosition.y(); fLocalZ_OptFiber_elec = localPosition.z();
    }
    else{
        fFluxEnergy_OptFiber_unknown = energy;
        fFluxMomX_OptFiber_unknown = mom.x();
        fFluxMomY_OptFiber_unknown = mom.y();
        fFluxMomZ_OptFiber_unknown = mom.z();
        fFluxPID_OptFiber_unknown = FluxPID;
        fGlobalX_OptFiber_unknown = position.x(); fGlobalY_OptFiber_unknown = position.y(); fGlobalZ_OptFiber_unknown = position.z();
        fLocalX_OptFiber_unknown = localPosition.x(); fLocalY_OptFiber_unknown = localPosition.y(); fLocalZ_OptFiber_unknown = localPosition.z();
    }
}

void HistoManager::SetOP(G4int a, G4int b){ /*stub*/ }
void HistoManager::PrintStatistic(){ /*stub*/ }
