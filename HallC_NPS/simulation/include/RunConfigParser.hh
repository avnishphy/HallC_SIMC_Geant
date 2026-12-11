#pragma once
#include <array>
#include <iosfwd>
#include <string>
#include <vector>

namespace RunConfig {

inline constexpr char kDefaultCsv[] =
    "/work/hallc/nps/singhav/nps_analysis/pi0_analysis/root_analysis_env_main/"
    "config/simc_configuration.csv";

struct Entry {
    std::string geometry;
    std::string masterSetting;
    std::string target;
    std::string status;
    int runBegin = 0;
    int runEnd = 0;
    double beamEnergyGeV = 0.0;
    double hmsMomentumGeV = 0.0;
    double hmsAngleDeg = 0.0;
    double npsAngleDeg = 0.0;
    double npsFaceDistanceCm = 0.0;
    // In channel order: exclusive, delta, SIDIS.
    std::array<std::string, 3> simcRootFiles;

    bool Assigned() const { return status == "assigned"; }
    bool SameGeometrySettings(const Entry& other) const;
};

class RunConfigParser {
public:
    explicit RunConfigParser(const std::string& path);

    bool IsValid() const { return errorMsg_.empty(); }
    const std::string& ErrorMessage() const { return errorMsg_; }
    const std::vector<Entry>& Entries() const { return entries_; }
    const Entry* FindByRun(int run) const;
    const Entry* FindByGeometry(const std::string& geometry, std::string& error) const;
    void PrintAssignedRanges(std::ostream& output) const;

private:
    void parseCsvFile(std::istream& input);
    std::vector<Entry> entries_;
    std::string errorMsg_;
};

bool ParseRunNumber(const std::string& text, int& run);
void ApplyConfigToGlobals(const Entry& entry, int run);

} // namespace RunConfig
