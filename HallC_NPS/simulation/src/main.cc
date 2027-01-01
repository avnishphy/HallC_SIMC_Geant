// main.cc
#include <algorithm>
#include <array>
#include <iostream>
#include <string>
#include <sstream>
#include <vector>
#include <iomanip> // for setw
#include <cstdlib>
#include <cstdio>
#include <cerrno>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <limits>
#include <sys/stat.h>
#include <unistd.h>

// ROOT
#include "TTree.h"
#include "Rtypes.h"

// Geant4
#include "G4RunManagerFactory.hh"
#include "G4UImanager.hh"
#include "G4UIExecutive.hh"
#include "G4VisExecutive.hh"
#include "G4Navigator.hh"
#include "G4TransportationManager.hh"
#include "G4SystemOfUnits.hh"
#include "G4RunManager.hh"
#include "G4ios.hh"
#include "Randomize.hh"

// Project
#include "RunConfigParser.hh"
#include "DetectorConstruction.hh"
#include "PhysicsList.hh"
#include "PrimaryGeneratorAction.hh"
#include "PhotonIdentity.hh"
#include "ReplayReconstruction.hh"
#include "RunAction.hh"
#include "EventAction.hh"
#include "HistoManager.hh"
#include "SimcInput.hh"
#include "NpsDetectorDisplay.hh"
#include "NpsSimulationReport.hh"
#include "SimulationOutput.hh"
#include "dvcsGlobals.hh"

static void PrintRunConfigs(const RunConfig::RunConfigParser& config)
{
    std::ostringstream table;
    table << "\nRun ranges in simc_configuration.csv\n" << std::left
          << std::setw(13) << "Runs" << std::setw(21) << "Master setting"
          << std::setw(24) << "SIMC geometry"
          << "Beam[GeV]   HMS p[GeV]  HMS[deg]    NPS[deg]    NPS face[cm]\n";
    for (const auto& e : config.Entries()) {
        std::ostringstream runs;
        runs << e.runBegin;
        if (e.runEnd != e.runBegin) runs << "-" << e.runEnd;
        table << std::setw(13) << runs.str() << std::setw(21) << e.masterSetting;
        if (!e.Assigned()) {
            table << "(" << e.status << ")\n";
            continue;
        }
        table << std::setw(24) << e.geometry << std::setprecision(8)
              << std::setw(12) << e.beamEnergyGeV << std::setw(12) << e.hmsMomentumGeV
              << std::setw(12) << e.hmsAngleDeg << std::setw(12) << e.npsAngleDeg
              << e.npsFaceDistanceCm << "\n";
    }
    std::cout << table.str() << "\n";
}

void print_usage(const char* prog)
{
    std::cout
        << "Usage:\n"
        << "  " << prog
        << " <simc.root> [tree] [nEvents] [out.root] "
        << "[--batch] [--vis|--vis-single|--vis-seq] "
        << "[--config-file PATH] [--run RUN] [--geometry KinC_NAME]\n"
        << "  [--replay-mode wf|pass2|avnish_wf_calibrated | --avnish_wf_calibrated]\n"
        << "  " << prog << " --list-config [--config-file PATH]\n"
        << "\n"
        << "  --replay-mode: select clustering and centroid (prompted if omitted interactively)\n"
        << "  --avnish_wf_calibrated: WF seed and growth rules, 2.15 cm grid, scale=1.022, "
           "energy-dependent centroid and shower path\n"
        << "  --batch      : no stdin; requires a replay mode and --run or --geometry\n"
        << "Visualization options:\n"
        << "  --vis         : open detector overview, step events with /run/beamOn 1\n"
        << "  --vis-single  : run one event and open the NPS calorimeter face\n"
        << "  --vis-seq     : open the NPS face for /run/beamOn 1 stepping\n"
        << "  Switch with /control/execute vis_overview.mac or vis_face.mac\n"
        << "  --config-file : override the path to simc_configuration.csv\n"
        << "                   Default: " << RunConfig::kDefaultCsv << "\n"
        << "  --run         : select an exact run in an inclusive CSV range\n"
        << "  --geometry    : select an exact simc_geometry (or check it against --run)\n"
        << "  --list-config : validate the CSV and print assigned ranges as TSV without transport\n";
}

static void ConfigureMacroSearchPath(G4UImanager* uiManager, const char* invocation)
{
    std::string macroPath;
    const char* installedMacros = std::getenv("DVCS_MACRO_DIR");
    if (installedMacros && *installedMacros) {
        macroPath = installedMacros;
    } else {
        macroPath = ".:./macros:../macros";
        std::error_code error;
        auto executable = std::filesystem::canonical("/proc/self/exe", error);
        if (error) executable = std::filesystem::canonical(invocation, error);
        if (!error) {
            const auto directory = executable.parent_path();
            macroPath += ":" + directory.string() + ":" + (directory / "macros").string();
        }
    }

    // Pass the path directly so a prefix with spaces is not parsed as a UI command.
    uiManager->SetMacroSearchPath(macroPath);
    uiManager->ParseMacroSearchPath();
}

static void PrintReplayScope()
{
    std::cout << "\nwf and pass2 use NPS_SOFT block filtering and clustering.\n"
              << "avnish_wf_calibrated uses 2x2-qualified seeds and synchronous WF growth.\n"
              << "All modes use zero-time Geant deposits.\n";
}

static bool ExecuteFirstAvailableMacro(
    G4UImanager* uiManager,
    const std::vector<std::string>& candidateMacros)
{
    for (const auto& macro : candidateMacros) {
        if (uiManager->ApplyCommand("/control/execute " + macro) == 0) {
            G4cout << "Loaded visualization macro: " << uiManager->FindMacroPath(macro) << G4endl;
            return true;
        }
    }
    return false;
}

// ------------------------------------------------------------
int main(int argc, char** argv)
{
    std::string simc_path;
    std::string simc_tree = "h10";
    long        nEventsToRun = -1;
    std::string output_root = "geant_output.root";
    bool        batch_mode  = false;
    bool        visualize   = false;
    std::string vis_macro   = "vis_setup.mac";
    std::string configFile;
    std::string configOrigin;
    std::string simcOrigin;
    std::string outputLabel;
    std::filesystem::path sharedCheckpoint;
    std::string geometry;
    int         runNumber = -1;
    bool        listConfig = false;
    std::optional<ReplayMode> replayMode;

    // ---------------- Argument parsing ----------------
    if (argc < 2) {
        print_usage(argv[0]);
        // Prompt interactively for the SIMC file. Keep prompting until non-empty or EOF.
        while (true) {
            std::cout << "Enter SIMC ROOT file: ";
            if (!std::getline(std::cin, simc_path)) {
                // EOF or error
                std::cerr << "\nNo input provided. Exiting.\n";
                return 1;
            }
            // trim leading/trailing whitespace (simple)
            if (!simc_path.empty()) break;
            std::cout << "Empty input; please enter the path to the SIMC ROOT file.\n";
        }
    } else {
        std::vector<std::string> positional;
        positional.reserve(static_cast<std::size_t>(argc));

        for (int i = 1; i < argc; ++i) {
            std::string a = argv[i];
            if (a == "--help" || a == "-h") {
                print_usage(argv[0]);
                return 0;
            }
            if (a == "--list-config") {
                listConfig = true;
                continue;
            }
            if (a == "--avnish_wf_calibrated" || a == "--replay-mode") {
                if (replayMode) {
                    std::cerr << "ERROR: select only one replay mode.\n";
                    return 1;
                }
                if (a == "--avnish_wf_calibrated") {
                    replayMode = ReplayMode::AvnishWfCalibrated;
                    continue;
                }
            }
            if (a == "--config-source" || a == "--config-file" || a == "--config-origin" ||
                a == "--simc-origin" || a == "--output-label" || a == "--checkpoint-output" ||
                a == "--run" || a == "--geometry" ||
                a == "--replay-mode") {
                if (i + 1 >= argc) {
                    std::cerr << "ERROR: " << a << " requires a value.\n";
                    return 1;
                }
                const std::string value = argv[++i];
                if (a == "--config-source") {
                    // Keep old explicit CSV commands working without a legacy fallback.
                    if (value != "csv") {
                        std::cerr << "ERROR: use simc_configuration.csv; alternate --config-source values are no longer supported.\n";
                        return 1;
                    }
                } else if (a == "--config-file") {
                    if (value.empty()) {
                        std::cerr << "ERROR: --config-file requires a simc_configuration.csv path.\n";
                        return 1;
                    }
                    configFile = value;
                } else if (a == "--config-origin") {
                    if (value.empty()) {
                        std::cerr << "ERROR: --config-origin requires the original settings CSV path.\n";
                        return 1;
                    }
                    configOrigin = value;
                } else if (a == "--simc-origin") {
                    simcOrigin = value;
                } else if (a == "--output-label") {
                    outputLabel = value;
                } else if (a == "--checkpoint-output") {
                    // Explicit worker argument only. Output labels are never write destinations.
                    sharedCheckpoint = value;
                    if (!sharedCheckpoint.is_absolute() || sharedCheckpoint.extension() != ".pdf") {
                        std::cerr << "ERROR: --checkpoint-output requires an absolute PDF path.\n";
                        return 1;
                    }
                } else if (a == "--geometry") {
                    if (value.empty()) {
                        std::cerr << "ERROR: --geometry requires a simc_geometry name.\n";
                        return 1;
                    }
                    geometry = value;
                } else if (a == "--replay-mode") {
                    replayMode = ParseReplayMode(value);
                    if (!replayMode) {
                        std::cerr << "ERROR: expected wf, pass2 or avnish_wf_calibrated.\n";
                        return 1;
                    }
                } else {
                    if (!RunConfig::ParseRunNumber(value, runNumber)) {
                        std::cerr << "ERROR: --run requires a positive integer, got '" << value << "'.\n";
                        return 1;
                    }
                }
                continue;
            }
            if (a == "--batch") {
                batch_mode = true;
                continue;
            }
            if (a == "--vis") {
                visualize = true;
                vis_macro = "vis_setup.mac";
                continue;
            }
            if (a == "--vis-single") {
                visualize = true;
                vis_macro = "vis_single.mac";
                continue;
            }
            if (a == "--vis-seq" || a == "--vis-sequential") {
                visualize = true;
                vis_macro = "vis_sequential.mac";
                continue;
            }
            positional.push_back(a);
        }

        if (listConfig && (!positional.empty() || runNumber > 0 || !geometry.empty() || !configOrigin.empty() ||
                           !simcOrigin.empty() || !outputLabel.empty() || !sharedCheckpoint.empty() ||
                           replayMode || batch_mode || visualize)) {
            std::cerr << "ERROR: --list-config only accepts a --config-file override.\n";
            return 1;
        }
        if (positional.empty() && !listConfig) {
            print_usage(argv[0]);
            std::cerr << "ERROR: missing required SIMC ROOT file argument.\n";
            return 1;
        }

        if (!positional.empty()) simc_path = positional[0];
        if (positional.size() >= 2) simc_tree = positional[1];
        if (positional.size() >= 3) {
            try {
                std::size_t used = 0;
                nEventsToRun = std::stol(positional[2], &used);
                if (used != positional[2].size()) throw std::invalid_argument("trailing text");
            } catch (const std::exception&) {
                std::cerr << "ERROR: nEvents must be an integer, got '" << positional[2] << "'.\n";
                return 1;
            }
        }
        if (positional.size() >= 4) output_root = positional[3];
        if (positional.size() > 4) {
            print_usage(argv[0]);
            std::cerr << "ERROR: too many positional arguments were provided.\n";
            return 1;
        }

        if (batch_mode && visualize) {
            std::cout << "Note: both --batch and visualization flags were set; running in visualization mode.\n";
        }
    }

    if (batch_mode && (!replayMode || (runNumber < 0 && geometry.empty()))) {
        std::cerr << "ERROR: --batch requires a replay mode and --run RUN or --geometry NAME.\n";
        return 1;
    }

    // ---------------- Kinematic configuration ----------------
    if (!configOrigin.empty() && configFile.empty()) {
        std::cerr << "ERROR: --config-origin labels an explicit --config-file snapshot; it does not select a file.\n";
        return 1;
    }
    if (configFile.empty()) configFile = RunConfig::kDefaultCsv;

    RunConfig::RunConfigParser cfg(configFile);
    if (!cfg.IsValid()) {
        std::cerr << "ERROR: Geant settings (simc_configuration.csv) at " << configFile
                  << ": " << cfg.ErrorMessage() << "\n";
        return 4;
    }
    std::ostream& configLog = listConfig ? std::cerr : std::cout;
    configLog << "Using simc_configuration.csv for Geant settings: " << configFile << "\n";
    if (!configOrigin.empty()) configLog << "Original settings CSV: " << configOrigin << "\n";
    if (listConfig) {
        cfg.PrintAssignedRanges(std::cout);
        return 0;
    }

    if (runNumber < 0 && geometry.empty()) {
        PrintRunConfigs(cfg);
        std::cout << "Enter run number from simc_configuration.csv (" << configFile << "): ";
        std::string runText;
        if (!std::getline(std::cin, runText)) {
            std::cerr << "Failed to read run number.\n";
            return 6;
        }
        if (!RunConfig::ParseRunNumber(runText, runNumber)) {
            std::cerr << "Run number must be a positive integer.\n";
            return 6;
        }
    }

    const RunConfig::Entry* selected = nullptr;
    if (runNumber > 0) {
        selected = cfg.FindByRun(runNumber);
        if (!selected || !selected->Assigned()) {
            std::cerr << "ERROR: run " << runNumber
                      << (selected ? " has status " + selected->status : " not found")
                      << " in " << configFile << "\n";
            return 5;
        }
        if (!geometry.empty() && selected->geometry != geometry) {
            std::cerr << "ERROR: run " << runNumber << " uses " << selected->geometry
                      << ", not " << geometry << ", in " << configFile << "\n";
            return 5;
        }
    } else {
        std::string error;
        selected = cfg.FindByGeometry(geometry, error);
        if (!selected) {
            std::cerr << "ERROR: " << error << " in " << configFile << "\n";
            return 5;
        }
        runNumber = selected->runBegin;
    }
    RunConfig::ApplyConfigToGlobals(*selected, runNumber);
    std::cout << std::setprecision(12)
              << "Geant setting: run " << runNumber << " (CSV range " << selected->runBegin
              << "-" << selected->runEnd << "), " << selected->masterSetting << " / "
              << selected->geometry << ", " << selected->target << "\n"
              << "Beam " << selected->beamEnergyGeV << " GeV, HMS p "
              << selected->hmsMomentumGeV << " GeV, HMS angle " << selected->hmsAngleDeg
              << " deg, NPS angle " << selected->npsAngleDeg << " deg\n"
              << "Physical NPS face distance used by Geant: " << selected->npsFaceDistanceCm << " cm\n";

    PrintReplayScope();
    if (!replayMode) {
        std::cout << "\nSelect calorimeter replay mode:\n"
                  << "  1. wf    (2.15 cm waveform grid, W0=3.6)\n"
                  << "  2. pass2 (HCANA 2.16 cm grid, W0=4.0)\n"
                  << "  3. avnish_wf_calibrated (WF clustering, 2.15 cm grid, scale=1.022, energy-dependent W0 and shower path)\n"
                  << "Selection [wf/pass2/avnish_wf_calibrated]: ";
        std::string selectionLine;
        std::string selection;
        if (std::getline(std::cin, selectionLine)) {
            std::istringstream(selectionLine) >> selection;
        }
        if (selection == "1") selection = "wf";
        if (selection == "2") selection = "pass2";
        if (selection == "3") selection = "avnish_wf_calibrated";
        replayMode = ParseReplayMode(selection);
        if (!replayMode) {
            std::cerr << "ERROR: select wf, pass2 or avnish_wf_calibrated.\n";
            return 1;
        }
    }
    if (*replayMode == ReplayMode::Waveform && (runNumber < 1500 || runNumber > 999999)) {
        std::cerr << "ERROR: Hall C waveform geometry is documented for runs 1500-999999; selected "
                  << runNumber << ".\n";
        return 5;
    }
    const bool avnish = *replayMode == ReplayMode::AvnishWfCalibrated;
    std::cout << "NPS replay mode: " << ReplayModeName(*replayMode) << " (";
    if (avnish)
        std::cout << "version=" << kAvnishWfReconstructionVersion;
    else
        std::cout << "W0=" << LegacyReplayCentroidW0(*replayMode);
    std::cout << ", scale=" << ReplayEnergyScale(*replayMode)
              << ", offline 2x2 threshold " << kOffline2x2ThresholdGeV << " GeV)\n";
    if (avnish) {
        std::cout << "  W0(E) = " << kAvnishWfCentroidW0Formula << "\n"
                  << "  clust_shower_path_cm = " << kAvnishWfShowerPathFormula
                  << " (E is reconstructed cluster energy in GeV)\n";
    }

    // Sweeping magnet remains disabled in this workflow; config files do not
    // currently control field maps or strength.
    dvcsGlobals::SM_field_flag = false;
    dvcsGlobals::SM_field_str  = 1.;

    // Refuse aliases before ROOT RECREATE can truncate an input or when the
    // new companion path would collide with either of the ROOT paths.
    const auto reportPath = NpsSimulationReport::CompanionPath(output_root);
    const auto checkpointPath = NpsSimulationReport::CheckpointPath(output_root);
    try {
        const std::array<std::filesystem::path, 4> sources{{simc_path, simcOrigin, configFile, configOrigin}};
        const std::array<std::filesystem::path, 4> destinations{{output_root, reportPath, checkpointPath, sharedCheckpoint}};
        for (std::size_t i = 0; i < destinations.size(); ++i) {
            const auto& destination = destinations[i];
            if (destination.empty()) continue;
            const auto aliases = [&](const auto& path) {
                return !path.empty() && NpsSimulationReport::PathsAlias(path, destination);
            };
            if (std::any_of(sources.begin(), sources.end(), aliases) ||
                std::any_of(destinations.begin(), destinations.begin() + i, aliases)) {
                std::cerr << "ERROR: SIMC input, settings CSV, ROOT output and PDF outputs must be different files.\n";
                return 2;
            }
        }
    } catch (const std::filesystem::filesystem_error& e) {
        std::cerr << "ERROR: cannot resolve simulation paths: " << e.what() << "\n";
        return 2;
    }

    // Check the input schema before creating any ROOT output.
    std::unique_ptr<SimcInput> input;
    try {
        input = std::make_unique<SimcInput>(simc_path, simc_tree);
    } catch (const SimcInput::OpenError& e) {
        std::cerr << "ERROR: " << e.what() << "\n";
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "ERROR: " << e.what() << "\n";
        return 3;
    }

    const auto simcEntries = input->Entries();
    if (nEventsToRun <= 0 || nEventsToRun > simcEntries)
        nEventsToRun = simcEntries;

    std::cout << "SIMC entries: " << simcEntries << "\n";
    std::cout << "Will run     : " << nEventsToRun << " events\n";

    // --- Print dvcsGlobals for debugging ---
    std::cout << "\n===== dvcsGlobals =====\n";
    std::cout << "run_number           : " << dvcsGlobals::run_number << "\n";
    std::cout << "Ebeam (GeV)         : " << dvcsGlobals::Ebeam << "\n";
    std::cout << "HMS_angle (rad)     : " << dvcsGlobals::HMS_angle << "\n";
    std::cout << "HMS_momentum (GeV)  : " << dvcsGlobals::HMS_momentum << "\n";
    std::cout << "Calo_distance (mm)  : " << dvcsGlobals::Calo_distance << "\n";
    std::cout << "Calo_angle (rad)    : " << dvcsGlobals::Calo_angle << "\n";
    std::cout << "target_type          : " << dvcsGlobals::target_type << "\n";
    std::cout << "target_gen_proc_type : " << dvcsGlobals::target_gen_proc_type << "\n";
    // DetectorConstruction reports the placed cell. Legacy target globals stay zero.
    std::cout << "hit_HMS_CALO_flag    : " << dvcsGlobals::hit_HMS_CALO_flag << "\n";
    std::cout << "SM_field_flag        : " << dvcsGlobals::SM_field_flag << "\n";
    std::cout << "SM_field_str         : " << dvcsGlobals::SM_field_str << "\n";
    std::cout << "Sweeper offset toward beamline (deg): "
              << dvcsGlobals::SM_angle / CLHEP::degree << "\n";
    std::cout << "Sweeper axis angle to beam (deg)    : "
              << (dvcsGlobals::Calo_angle - dvcsGlobals::SM_angle) / CLHEP::degree << "\n";
    std::cout << "=======================\n\n";

    // ---------------- RunManager ----------------
    auto runManager = G4RunManagerFactory::CreateRunManager(G4RunManagerType::Serial);

    // ---------------- Detector ----------------
    const G4bool   useSIMCGeometry = true;
    const G4double targetZ         = 0.0 * CLHEP::cm;

    auto* detector = new DetectorConstruction(
        dvcsGlobals::Calo_distance,
        dvcsGlobals::Calo_angle,
        dvcsGlobals::SM_field_flag,
        dvcsGlobals::SM_field_str
    );
    runManager->SetUserInitialization(detector);

    // ---------------- Physics ----------------
    auto* physics = new PhysicsList();
    runManager->SetUserInitialization(physics);
    const double defaultCutMm = physics->GetDefaultCutValue() / CLHEP::mm;

    // ---------------- Histogram manager ----------------
    std::optional<StagedRoot> stagedRoot;
    auto histo = std::make_unique<HistoManager>();
    try {
        stagedRoot.emplace(output_root);
        // Keep the single-file contract even for very large selected inputs.
        TTree::SetMaxTreeSize(std::numeric_limits<Long64_t>::max());
        histo->Book(stagedRoot->Path().string(), *input, *replayMode, *selected, runNumber,
                    configOrigin.empty() ? configFile : configOrigin,
                    detector->GetCrystalLength() / CLHEP::cm);
    } catch (const std::exception& e) {
        std::cerr << "ERROR: " << e.what() << "\n";
        return 4;
    }

    // ---------------- RunAction ----------------
    constexpr int seedIndex = 0;
    const std::array<long, 2> seeds{0, nEventsToRun};
    auto* runAction = new RunAction(
        histo.get(),
        "DVCS",
        seedIndex,
        seeds[0],
        seeds[1],
        !visualize
    );
    runManager->SetUserAction(runAction);

    // ---------------- EventAction ----------------
    EventAction* eventAction = nullptr;
    try {
        eventAction = new EventAction(runAction, histo.get(), detector, *replayMode);
    } catch (const std::exception& e) {
        std::cerr << "ERROR: cannot initialize NPS reconstruction: " << e.what() << "\n";
        return 4;
    }
    runManager->SetUserAction(eventAction);

    // ---------------- Primary generator ----------------
    auto* primary = new PrimaryGeneratorAction(eventAction, *input);
    runManager->SetUserAction(primary);
    runManager->SetUserAction(new PhotonTrackingAction);

    // ---------------- Initialize ----------------
    try {
        runManager->Initialize();
    } catch (const std::exception& e) {
        std::cerr << "ERROR: cannot initialize simulation: " << e.what() << "\n";
        return 4;
    }
    const std::string randomEngine = G4Random::getTheEngine()->name();

    auto* uiManager = G4UImanager::GetUIpointer();
    const auto* world = G4TransportationManager::GetTransportationManager()
                            ->GetNavigatorForTracking()->GetWorldVolume();
    if (!world) {
        std::cerr << "ERROR: detector world was not initialized.\n";
        return 4;
    }
    // Copy the initialized placements while Geant still owns the geometry.
    std::optional<NpsSimulationReport> report;
    try {
        NpsSimulationReport::Metadata metadata{
            *selected, runNumber, *replayMode,
            configOrigin.empty() ? configFile : configOrigin, configFile,
            simcOrigin.empty() ? simc_path : simcOrigin, simc_path, simc_tree,
            outputLabel.empty() ? output_root : outputLabel,
            simcEntries, nEventsToRun, visualize, bool(dvcsGlobals::SM_field_flag),
            dvcsGlobals::SM_angle / CLHEP::degree, randomEngine, seeds, seedIndex, defaultCutMm
        };
        report.emplace(output_root, stagedRoot->Path(), NpsDetectorDisplay::ReadGeometry(*world), std::move(metadata),
                       std::move(sharedCheckpoint));
        eventAction->SetSimulationReport(&*report);
    } catch (const std::exception& e) {
        std::cerr << "ERROR: cannot snapshot detector for " << reportPath << ": " << e.what() << "\n";
        return 4;
    }

    // ---------------- Visualization / Batch ----------------
    if (visualize) {
        auto* visManager = new G4VisExecutive();
        visManager->Initialize();
        NpsDetectorDisplay display(*world, selected->geometry, selected->target);
        display.Register(*visManager, *uiManager);
        eventAction->SetDetectorDisplay(&display);

        auto* uiExec = new G4UIExecutive(argc, argv);
        ConfigureMacroSearchPath(uiManager, argv[0]);

        std::vector<std::string> macroCandidates = {vis_macro};
        if (vis_macro != "vis.mac") {
            macroCandidates.push_back("vis.mac");
        }

        if (!ExecuteFirstAvailableMacro(uiManager, macroCandidates)) {
            G4cerr << "WARNING: could not load any visualization macro candidate for mode '"
                   << vis_macro
                   << "'. Use /control/execute <path-to-macro> manually." << G4endl;
        }

        uiExec->SessionStart();

        eventAction->SetDetectorDisplay(nullptr);
        delete uiExec;
        delete visManager;
    } else {
        if (uiManager->ApplyCommand("/run/initialize") != 0) return 4;

        G4cout << "Requesting /run/beamOn " << nEventsToRun << G4endl;
        if (nEventsToRun > 0 &&
            uiManager->ApplyCommand("/run/beamOn " + std::to_string(nEventsToRun)) != 0)
            return 4;
    }

    // Batch normally saves in EndOfRunAction. Save is idempotent so this
    // also finalizes interactive files and files with zero events.
    if (histo->Failed() || !histo->Save()) {
        std::cerr << "ERROR: ROOT output was not finalized and no completed PDF was published: "
                  << output_root << "\n";
        return 4;
    }
    const auto expectedEntries = visualize ? primary->EntriesRead() : nEventsToRun;
    if (histo->SavedEntries() != expectedEntries) {
        std::cerr << "ERROR: expected " << expectedEntries << " SIMC rows but staged ROOT has "
                  << histo->SavedEntries() << "; output was not published.\n";
        return 4;
    }
    std::filesystem::path previousReport;
    std::optional<SimulationPublicationLock> publicationLock;
    try {
        publicationLock.emplace(output_root);
        previousReport = stagedRoot->Publish(reportPath);
    } catch (const std::exception& e) {
        std::cerr << "ERROR: cannot publish ROOT output: " << e.what() << "\n";
        return 4;
    }
    try {
        report->Finalize(histo->SavedEntries());
    } catch (const std::exception& e) {
        std::cerr << "ERROR: cannot write " << reportPath << ": " << e.what()
                  << "\nThe ROOT output was saved to " << output_root << "\n";
        if (!previousReport.empty())
            std::cerr << "Previous companion PDF quarantined at " << previousReport << "\n";
        return 5;
    }
    if (!previousReport.empty()) {
        std::error_code cleanup;
        std::filesystem::remove(previousReport, cleanup);
        if (!cleanup) std::filesystem::remove(previousReport.parent_path(), cleanup);
        if (cleanup)
            std::cerr << "WARNING: cannot remove previous companion quarantine "
                      << previousReport.parent_path() << ": " << cleanup.message() << "\n";
    }

    std::cout << "DONE. Output: " << output_root << "\n";
    std::cout << "Companion PDF: " << reportPath.string() << "\n";
    return 0;
}
