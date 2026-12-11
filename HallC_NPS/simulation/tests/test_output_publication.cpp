// Integration test for the ROOT and Cairo publication path without NPS SQL.
#ifdef NDEBUG
#undef NDEBUG
#endif

#include "NpsSimulationReport.hh"
#include "SimulationOutput.hh"

#include "TFile.h"
#include "TTree.h"

#include <cassert>
#include <chrono>
#include <fstream>
#include <future>
#include <iterator>
#include <string>
#include <thread>

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {
std::string contents(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary);
    assert(file);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

NpsDetectorDisplay::Geometry fixtureGeometry()
{
    NpsDetectorDisplay::Geometry geometry{};
    geometry.faceRight = G4Vector3D(1, 0, 0);
    geometry.faceUp = G4Vector3D(0, 1, 0);
    geometry.faceCenter = G4Point3D(0, 0, 4000);
    geometry.beam = {{0, 0, -500}, {0, 0, 500}};
    geometry.nps = {{0, 0, 0}, geometry.faceCenter};
    geometry.sweeper = {{0, 0, 0}, {20, 0, 1000}};
    for (std::size_t i = 0; i < geometry.cells.size(); ++i) {
        const double x = i % 30;
        const double y = i / 30;
        geometry.cells[i] = {{{x, y, 4000}, {x + 1, y, 4000}, {x + 1, y + 1, 4000}, {x, y + 1, 4000}}};
    }
    return geometry;
}

NpsSimulationReport fixtureReport(const fs::path& root, const StagedRoot& staged, int rows)
{
    NpsSimulationReport::Metadata metadata{};
    metadata.settings.geometry = "KinC_fixture";
    metadata.settings.target = "LH2";
    metadata.run = 4253;
    metadata.replay = ReplayMode::Waveform;
    metadata.simcEntries = metadata.batchEventLimit = rows;
    metadata.rootOutput = root.string();
    return NpsSimulationReport(root, staged.Path(), fixtureGeometry(), metadata, {});
}

void writeTree(const fs::path& path, NpsSimulationReport& report, int rows)
{
    TFile file(path.c_str(), "RECREATE");
    assert(!file.IsZombie());
    TTree tree("nerd", "fixture ROOT output");
    int event = 0;
    int clusters = 0;
    double deposits[1080]{};
    tree.Branch("evtNb", &event, "evtNb/I");
    tree.Branch("nClusters", &clusters, "nClusters/I");
    tree.Branch("edep", deposits, "edep[1080]/D");
    for (; event < rows; ++event) {
        assert(tree.Fill() > 0);
        report.Record(event, 0, event, {}, {});
    }
    assert(tree.Write() > 0);
}

void checkSerialization(const fs::path& output)
{
    std::promise<void> starting, acquired;
    auto acquiredFuture = acquired.get_future();
    std::thread other;
    {
        SimulationPublicationLock first(output);
        other = std::thread([&] {
            starting.set_value();
            SimulationPublicationLock second(output);
            acquired.set_value();
        });
        starting.get_future().wait();
        assert(acquiredFuture.wait_for(100ms) == std::future_status::timeout);
    }
    other.join();
    assert(acquiredFuture.wait_for(0ms) == std::future_status::ready);
}
}

int main(int argc, char* argv[])
{
    assert(argc == 2);
    const auto scratch = fs::path(argv[1]);
    const auto root = scratch / "report.root";
    const auto companion = NpsSimulationReport::CompanionPath(root);
    const auto preview = NpsSimulationReport::CheckpointPath(root);
    {
        StagedRoot staged(root);
        auto report = fixtureReport(root, staged, 1);
        writeTree(staged.Path(), report, 1);
        assert(staged.Publish(companion).empty());
        report.Finalize(1);
    }
    const auto oldRoot = contents(root);
    const auto oldReport = contents(companion);
    assert(oldReport.rfind("%PDF-", 0) == 0);
    {
        StagedRoot staged(root);
        auto report = fixtureReport(root, staged, 2001);
        writeTree(staged.Path(), report, 2001);
        assert(contents(preview).rfind("%PDF-", 0) == 0);
        assert(contents(root) == oldRoot && contents(companion) == oldReport);
        fs::remove(staged.Path());
        try {
            staged.Publish(companion);
            assert(false);
        } catch (const fs::filesystem_error&) {
            assert(contents(root) == oldRoot && contents(companion) == oldReport);
        }
    }
    {
        StagedRoot staged(root);
        auto report = fixtureReport(root, staged, 2001);
        writeTree(staged.Path(), report, 2001);
        const auto previous = staged.Publish(companion);
        assert(contents(previous) == oldReport && !fs::exists(companion));
        report.Finalize(2001);
        assert(contents(root) != oldRoot && contents(companion) != oldReport);
        fs::remove(previous);
        fs::remove(previous.parent_path());
    }
    fs::copy_file(root, scratch / "completed.root");
    fs::copy_file(companion, scratch / "completed.pdf");
    fs::copy_file(preview, scratch / "completed.in-progress.pdf");
    const auto completed = contents(companion);
    {
        StagedRoot staged(root);
        auto report = fixtureReport(root, staged, 2);
        writeTree(staged.Path(), report, 2);
        const auto previous = staged.Publish(companion);
        assert(!fs::exists(companion));
        fs::create_directory(companion);
        try {
            report.Finalize(2);
            assert(false);
        } catch (const fs::filesystem_error&) {
            fs::remove(companion);
            assert(!fs::exists(companion) && contents(previous) == completed);
            TFile saved(root.c_str(), "READ");
            auto* tree = saved.Get<TTree>("nerd");
            assert(tree && tree->GetEntries() == 2);
        }
    }
    checkSerialization(root);
}
