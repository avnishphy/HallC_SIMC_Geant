#ifndef NpsSimulationReport_h
#define NpsSimulationReport_h

#include "NpsDetectorDisplay.hh"
#include "ReplayReconstruction.hh"
#include "RunConfigParser.hh"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class NpsSimulationReport {
public:
    static constexpr std::size_t kMaxEvents = 2000;
    static constexpr std::size_t kPerPage = 100;
    using Clusters = std::vector<std::vector<std::uint16_t>>;

    struct Metadata {
        RunConfig::Entry settings;
        int run;
        ReplayMode replay;
        std::string configSource, configInput, simcSource, simcInput, simcTree, rootOutput;
        long long simcEntries, batchEventLimit;
        bool interactive, sweeperFieldOn;
        double sweeperOffsetDeg;
        std::string randomEngine;
        std::array<long, 2> configuredSeeds;
        int configuredSeedIndex;
        double defaultCutMm;
    };

    static std::filesystem::path CompanionPath(std::filesystem::path rootPath);
    static std::filesystem::path CheckpointPath(std::filesystem::path rootPath);
    static bool PathsAlias(const std::filesystem::path&, const std::filesystem::path&);
    NpsSimulationReport(std::filesystem::path rootPath, std::filesystem::path stagedRootPath,
                        NpsDetectorDisplay::Geometry, Metadata,
                        std::filesystem::path sharedCheckpoint);
    bool Collecting() const { return fEvents.size() < kMaxEvents; }
    void Record(long long simcEntry, int geantRun, int geantEvent,
                const NpsDetectorDisplay::Deposits&, Clusters);
    void Finalize(long long rootEntries) const;

private:
    void Write(std::optional<long long> finalRootEntries) const;
    void PublishSharedCheckpoint() const;

    struct Event {
        long long simcEntry;
        int geantRun, geantEvent;
        std::vector<std::pair<std::uint16_t, std::uint8_t>> hits;
        Clusters clusters;
    };
    const std::filesystem::path fRootPath, fStagedRootPath, fPdfPath, fCheckpointPath, fSharedCheckpoint;
    const NpsDetectorDisplay::Geometry fGeometry;
    const Metadata fMetadata;
    std::vector<Event> fEvents;
};

#endif
