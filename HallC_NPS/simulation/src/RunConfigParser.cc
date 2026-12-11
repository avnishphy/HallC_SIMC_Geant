#include "RunConfigParser.hh"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <stdexcept>
#include <tuple>
#include <unordered_map>

#include "G4SystemOfUnits.hh"
#include "dvcsGlobals.hh"

namespace RunConfig {
namespace {

std::string Trim(const std::string& text)
{
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

// This aligned, line-oriented CSV allows spaces around fields and quoted commas.
std::vector<std::string> ParseCsvRow(const std::string& line)
{
    std::vector<std::string> fields;
    std::string field;
    bool quoted = false;
    bool afterQuote = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (quoted) {
            if (c != '"') {
                field.push_back(c);
            } else if (i + 1 < line.size() && line[i + 1] == '"') {
                field.push_back('"');
                ++i;
            } else {
                quoted = false;
                afterQuote = true;
            }
        } else if (c == ',') {
            fields.push_back(Trim(field));
            field.clear();
            afterQuote = false;
        } else if (c == '"') {
            if (afterQuote || !Trim(field).empty()) throw std::runtime_error("unexpected quote");
            quoted = true;
        } else if (afterQuote) {
            if (c != ' ' && c != '\t' && c != '\r') throw std::runtime_error("text after quoted field");
        } else {
            field.push_back(c);
        }
    }
    if (quoted) throw std::runtime_error("unterminated quoted field");
    fields.push_back(Trim(field));
    return fields;
}

double PositiveNumber(const std::string& name, const std::string& value)
{
    std::size_t used = 0;
    double result = 0;
    try {
        result = std::stod(value, &used);
    } catch (const std::exception&) {
        // Report the failing field instead of the generic std::stod error.
    }
    if (used != value.size() || !std::isfinite(result) || result <= 0)
        throw std::runtime_error("invalid " + name + " '" + value + "'");
    return result;
}

bool SafeSettingName(const std::string& name)
{
    return !name.empty() &&
           name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-")
               == std::string::npos;
}

constexpr const char* kPhysicsColumns[] = {
    "geant_beam_energy_gev", "geant_hms_momentum_gev", "geant_hms_angle_deg",
    "geant_nps_angle_deg", "geant_nps_face_distance_cm"
};
constexpr const char* kRootColumns[] = {
    "exclusive_2m_rootfile", "delta_2m_rootfile", "sidis_2m_rootfile"
};

} // namespace

bool ParseRunNumber(const std::string& text, int& run)
{
    const auto value = Trim(text);
    const auto result = std::from_chars(value.data(), value.data() + value.size(), run);
    return result.ec == std::errc() && result.ptr == value.data() + value.size() && run > 0;
}

bool Entry::SameGeometrySettings(const Entry& other) const
{
    const auto fields = [](const Entry& entry) {
        return std::tie(entry.geometry, entry.masterSetting, entry.target, entry.beamEnergyGeV,
                        entry.hmsMomentumGeV, entry.hmsAngleDeg, entry.npsAngleDeg,
                        entry.npsFaceDistanceCm, entry.simcRootFiles);
    };
    return fields(*this) == fields(other);
}

RunConfigParser::RunConfigParser(const std::string& path)
{
    std::ifstream input(path);
    if (!input) {
        errorMsg_ = "cannot open " + path;
        return;
    }
    parseCsvFile(input);
}

void RunConfigParser::parseCsvFile(std::istream& input)
{
    std::string line;
    int lineNo = 1;
    try {
        if (!std::getline(input, line)) throw std::runtime_error("empty settings CSV");
        const auto headers = ParseCsvRow(line);
        std::unordered_map<std::string, std::size_t> columns;
        for (std::size_t i = 0; i < headers.size(); ++i) {
            if (headers[i].empty() || !columns.emplace(headers[i], i).second)
                throw std::runtime_error("empty or duplicate CSV column '" + headers[i] + "'");
        }
        const auto require = [&](const std::string& name) {
            if (!columns.count(name)) throw std::runtime_error("missing required CSV column " + name);
        };
        for (const auto* name : {"run_min", "run_max", "master_setting", "simc_geometry", "target", "status"})
            require(name);
        for (const auto* name : kPhysicsColumns) require(name);
        for (const auto* name : kRootColumns) require(name);

        while (std::getline(input, line)) {
            ++lineNo;
            if (Trim(line).empty()) continue;
            const auto fields = ParseCsvRow(line);
            if (fields.size() != headers.size()) throw std::runtime_error("wrong number of CSV fields");
            const auto value = [&](const std::string& name) -> const std::string& {
                return fields[columns.at(name)];
            };
            Entry entry;
            if (!ParseRunNumber(value("run_min"), entry.runBegin) ||
                !ParseRunNumber(value("run_max"), entry.runEnd) || entry.runEnd < entry.runBegin)
                throw std::runtime_error("invalid inclusive run_min/run_max range");
            entry.masterSetting = value("master_setting");
            entry.geometry = value("simc_geometry");
            entry.target = value("target");
            entry.status = value("status");
            if (!SafeSettingName(entry.masterSetting))
                throw std::runtime_error("invalid master_setting '" + entry.masterSetting + "'");
            if (entry.target != "LH2" && entry.target != "LD2")
                throw std::runtime_error("unsupported target '" + entry.target + "'");
            if (entry.Assigned()) {
                if (!SafeSettingName(entry.geometry))
                    throw std::runtime_error("invalid simc_geometry '" + entry.geometry + "'");
                entry.beamEnergyGeV = PositiveNumber(kPhysicsColumns[0], value(kPhysicsColumns[0]));
                entry.hmsMomentumGeV = PositiveNumber(kPhysicsColumns[1], value(kPhysicsColumns[1]));
                entry.hmsAngleDeg = PositiveNumber(kPhysicsColumns[2], value(kPhysicsColumns[2]));
                entry.npsAngleDeg = PositiveNumber(kPhysicsColumns[3], value(kPhysicsColumns[3]));
                entry.npsFaceDistanceCm = PositiveNumber(kPhysicsColumns[4], value(kPhysicsColumns[4]));
                if (entry.hmsMomentumGeV >= entry.beamEnergyGeV ||
                    entry.hmsAngleDeg >= 90 || entry.npsAngleDeg >= 90)
                    throw std::runtime_error("invalid beam/HMS momentum or spectrometer angle");
                for (std::size_t i = 0; i < entry.simcRootFiles.size(); ++i) {
                    entry.simcRootFiles[i] = value(kRootColumns[i]);
                    const auto& path = entry.simcRootFiles[i];
                    if (path.empty() || path.front() != '/' ||
                        path.find_first_of("\t\r\n") != std::string::npos)
                        throw std::runtime_error(std::string("invalid absolute path in ") + kRootColumns[i]);
                }
            } else {
                if (entry.status != "no_geometry" && entry.status != "known_missing")
                    throw std::runtime_error("unknown status '" + entry.status + "'");
                if (!entry.geometry.empty())
                    throw std::runtime_error("unassigned range has a simc_geometry");
                for (const auto* name : kPhysicsColumns)
                    if (!value(name).empty())
                        throw std::runtime_error(std::string("unassigned range has ") + name);
                for (const auto* name : kRootColumns)
                    if (!value(name).empty())
                        throw std::runtime_error(std::string("unassigned range has ") + name);
            }
            entries_.push_back(std::move(entry));
        }
        if (input.bad()) throw std::runtime_error("error reading settings CSV");
        if (std::none_of(entries_.begin(), entries_.end(), [](const Entry& e) { return e.Assigned(); }))
            throw std::runtime_error("no assigned run ranges");
    } catch (const std::exception& error) {
        errorMsg_ = "line " + std::to_string(lineNo) + ": " + error.what();
        return;
    }

    std::sort(entries_.begin(), entries_.end(), [](const Entry& left, const Entry& right) {
        return left.runBegin < right.runBegin;
    });
    for (std::size_t i = 1; i < entries_.size(); ++i) {
        if (entries_[i].runBegin <= entries_[i - 1].runEnd) {
            const auto range = [](const Entry& entry) {
                return std::to_string(entry.runBegin) + "-" + std::to_string(entry.runEnd);
            };
            errorMsg_ = "overlapping run ranges " + range(entries_[i - 1]) + " and " + range(entries_[i]);
            return;
        }
    }
}

const Entry* RunConfigParser::FindByRun(int run) const
{
    for (const auto& entry : entries_) {
        if (run < entry.runBegin) break;
        if (run <= entry.runEnd) return &entry;
    }
    return nullptr;
}

const Entry* RunConfigParser::FindByGeometry(const std::string& geometry, std::string& error) const
{
    const Entry* selected = nullptr;
    for (const auto& entry : entries_) {
        if (!entry.Assigned() || entry.geometry != geometry) continue;
        if (selected && !selected->SameGeometrySettings(entry)) {
            error = "geometry " + geometry + " has conflicting settings; specify --run";
            return nullptr;
        }
        if (!selected) selected = &entry;
    }
    if (!selected) error = "geometry " + geometry + " not found";
    return selected;
}

void RunConfigParser::PrintAssignedRanges(std::ostream& output) const
{
    output << "run_min\trun_max\tmaster_setting\tsimc_geometry\ttarget";
    for (const auto* name : kPhysicsColumns) output << '\t' << name;
    for (const auto* name : kRootColumns) output << '\t' << name;
    output << '\n' << std::setprecision(std::numeric_limits<double>::max_digits10);
    for (const auto& entry : entries_) {
        if (!entry.Assigned()) continue;
        output << entry.runBegin << '\t' << entry.runEnd << '\t' << entry.masterSetting
               << '\t' << entry.geometry << '\t' << entry.target << '\t' << entry.beamEnergyGeV
               << '\t' << entry.hmsMomentumGeV << '\t' << entry.hmsAngleDeg << '\t'
               << entry.npsAngleDeg << '\t' << entry.npsFaceDistanceCm;
        for (const auto& path : entry.simcRootFiles) output << '\t' << path;
        output << '\n';
    }
}

void ApplyConfigToGlobals(const Entry& entry, int run)
{
    // Preserve the established angle convention and use the surveyed face for transport.
    dvcsGlobals::run_number = run;
    dvcsGlobals::Ebeam = entry.beamEnergyGeV;
    dvcsGlobals::HMS_angle = entry.hmsAngleDeg * CLHEP::degree;
    dvcsGlobals::HMS_momentum = entry.hmsMomentumGeV;
    dvcsGlobals::Calo_angle = entry.npsAngleDeg * CLHEP::degree;
    dvcsGlobals::Calo_distance = entry.npsFaceDistanceCm * CLHEP::cm;
    dvcsGlobals::target_type = entry.target == "LD2" ? 1 : 0;
    dvcsGlobals::target_gen_proc_type = entry.target == "LD2" ? 2 : 0;
}

} // namespace RunConfig
