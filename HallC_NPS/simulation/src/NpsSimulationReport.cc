#include "NpsSimulationReport.hh"

#include "G4SystemOfUnits.hh"
#include "G4ios.hh"

#include <cairo-pdf.h>
#include <cairo.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>

namespace {
using Display = NpsDetectorDisplay;
using Component = Display::Component;
namespace fs = std::filesystem;
constexpr double kPageW = 1080, kPageH = 1440, kLeft = 40;
constexpr double kTileX = 100, kTileY = 124, kFirstTileY = 127;
constexpr double kFaceW = 79, kFaceH = 97;
constexpr double kFaceX = (kTileX - kFaceW) / 2., kFaceY = 19;
const G4Colour kInk(.07, .15, .23), kMuted(.32, .40, .48), kRule(.81, .86, .90);
const G4Colour kCard(.96, .98, .99), kWhite(1, 1, 1), kEdge(.59, .66, .72);
const G4Colour kBeam(.24, .38, .58), kTarget(.84, .31, .13);
const G4Colour kSweeper(.43, .38, .62), kNps(.11, .55, .50), kChamber(.49, .62, .70);
const G4Colour kCluster(.22, .05, .26);
const G4Colour kInProgress(.62, .29, .08);
using Surface = std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)>;
using Context = std::unique_ptr<cairo_t, decltype(&cairo_destroy)>;

void Check(cairo_status_t status)
{
    if (status != CAIRO_STATUS_SUCCESS)
        throw std::runtime_error(cairo_status_to_string(status));
}

// Keep the original PDF untouched until the complete new file has been closed.
class TemporaryPdf {
public:
    TemporaryPdf(const fs::path& destination, const fs::path& rootPath)
    {
        const auto permissions = fs::status(rootPath).permissions() & fs::perms::all;
        const auto pattern = (destination.parent_path() / ".geant-report-XXXXXX").string();
        std::vector<char> name(pattern.begin(), pattern.end());
        name.push_back('\0');
        const int fd = mkstemp(name.data());
        if (fd < 0) throw std::system_error(errno, std::generic_category(), "create temporary PDF");
        path = name.data();
        if (fchmod(fd, static_cast<mode_t>(permissions)) == 0) stream = fdopen(fd, "wb");
        if (!stream) {
            const int error = errno;
            close(fd);
            std::remove(path.c_str());
            throw std::system_error(error, std::generic_category(), "open temporary PDF");
        }
    }
    ~TemporaryPdf()
    {
        if (stream) std::fclose(stream);
        if (!path.empty()) std::remove(path.c_str());
    }
    static cairo_status_t Write(void* data, const unsigned char* bytes, unsigned int size)
    {
        auto& file = *static_cast<TemporaryPdf*>(data);
        return std::fwrite(bytes, 1, size, file.stream) == size
            ? CAIRO_STATUS_SUCCESS : CAIRO_STATUS_WRITE_ERROR;
    }
    void CopyFrom(const fs::path& source)
    {
        std::ifstream input(source, std::ios::binary);
        if (!input) throw std::runtime_error("cannot open worker checkpoint " + source.string());
        std::array<char, 65536> bytes;
        while (input) {
            input.read(bytes.data(), bytes.size());
            const auto read = static_cast<std::size_t>(input.gcount());
            if (std::fwrite(bytes.data(), 1, read, stream) != read)
                throw std::system_error(errno, std::generic_category(), "write shared checkpoint");
        }
        if (input.bad() || !input.eof())
            throw std::runtime_error("cannot read worker checkpoint " + source.string());
    }
    void Publish(const fs::path& destination)
    {
        const int closed = std::fclose(stream);
        stream = nullptr;
        if (closed != 0) throw std::system_error(errno, std::generic_category(), "close temporary PDF");
        fs::rename(path, destination);
        path.clear();
    }
private:
    fs::path path;
    std::FILE* stream = nullptr;
};

struct Point { double x, y; };
struct Box { double x, y, w, h; };
struct Bounds {
    double left = std::numeric_limits<double>::infinity(), right = -left;
    double top = left, bottom = -left;
    void Add(Point p)
    {
        left = std::min(left, p.x); right = std::max(right, p.x);
        top = std::min(top, p.y); bottom = std::max(bottom, p.y);
    }
    double Scale(Box box) const
    {
        return std::min(box.w / std::max(1.e-6, right - left),
                        box.h / std::max(1.e-6, bottom - top));
    }
    Point Fit(Point p, Box box) const
    {
        const auto scale = Scale(box);
        return {box.x + box.w / 2. + (p.x - (left + right) / 2.) * scale,
                box.y + box.h / 2. + (p.y - (top + bottom) / 2.) * scale};
    }
};

void Color(cairo_t* cr, const G4Colour& c, double alpha = 1.)
{
    cairo_set_source_rgba(cr, c.GetRed(), c.GetGreen(), c.GetBlue(), alpha);
}

void Rectangle(cairo_t* cr, Box box, const G4Colour& c)
{
    cairo_rectangle(cr, box.x, box.y, box.w, box.h);
    Color(cr, c);
    cairo_fill(cr);
}

void Line(cairo_t* cr, Point a, Point b, const G4Colour& c, double width)
{
    cairo_move_to(cr, a.x, a.y);
    cairo_line_to(cr, b.x, b.y);
    cairo_set_line_width(cr, width);
    Color(cr, c);
    cairo_stroke(cr);
}

template<class Vertices>
void Path(cairo_t* cr, const Vertices& p)
{
    cairo_move_to(cr, p.front().x, p.front().y);
    for (std::size_t j = 1; j < p.size(); ++j) cairo_line_to(cr, p[j].x, p[j].y);
    cairo_close_path(cr);
}

void Font(cairo_t* cr, double size, bool bold)
{
    cairo_select_font_face(cr, "sans", CAIRO_FONT_SLANT_NORMAL,
                          bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, size);
}

void Text(cairo_t* cr, double x, double y, const std::string& text, double size,
          const G4Colour& colour = kInk, bool bold = false)
{
    Font(cr, size, bold);
    Color(cr, colour);
    cairo_move_to(cr, x, y);
    cairo_show_text(cr, text.c_str());
}

void FittedText(cairo_t* cr, double x, double y, double width, const std::string& text,
                double size, const G4Colour& color = kInk, bool bold = false)
{
    Font(cr, size, bold);
    cairo_text_extents_t extent;
    cairo_text_extents(cr, text.c_str(), &extent);
    Text(cr, x, y, text, std::min(size, size * width / std::max(width, extent.x_advance)), color, bold);
}

std::string Fixed(double value, int digits = 3)
{
    std::ostringstream out;
    out << std::fixed << std::setprecision(digits) << value;
    return out.str();
}

void LabeledPath(cairo_t* cr, double& y, const std::string& label, const std::string& value)
{
    constexpr double size = 10.5, x = 207, maxWidth = kPageW - kLeft - x;
    Text(cr, kLeft, y, label, size, kMuted, true);
    Font(cr, size, false);
    std::string line;
    for (unsigned char c : value) {
        // PDF labels remain valid on filesystems with byte-oriented filenames.
        if (c < 32 || c > 126) c = '?';
        line += c;
        cairo_text_extents_t e;
        cairo_text_extents(cr, line.c_str(), &e);
        if (e.x_advance > maxWidth) {
            line.pop_back();
            Text(cr, x, y, line, size);
            y += 14;
            line.assign(1, c);
        }
    }
    Text(cr, x, y, line, size);
    y += 18;
}

G4Colour ComponentColor(Component component)
{
    switch (component) {
        case Component::BeamPipe: return kBeam;
        case Component::Chamber: return kChamber;
        case Component::Target: return kTarget;
        case Component::Sweeper: return kSweeper;
        case Component::Nps: return kNps;
    }
    return kInk;
}

void OverviewView(cairo_t* cr, const Display::Geometry& geo, Box card, const char* title,
                  const char* coordinates, G4Vector3D right, G4Vector3D up)
{
    right = right.unit();
    up = up.unit();
    const auto camera = right.cross(up);
    const auto projection = [&](const G4Point3D& p) {
        const G4Vector3D v(p.x(), p.y(), p.z());
        return Point{v.dot(right), -v.dot(up)};
    };
    Bounds bounds;
    struct Facet { Component component; double depth; std::vector<Point> vertices; };
    std::vector<Facet> facets;
    for (const auto& polygon : geo.polygons) {
        Facet f{polygon.component, 0., {}};
        for (const auto& v : polygon.vertices) {
            f.vertices.push_back(projection(v));
            f.depth += G4Vector3D(v.x(), v.y(), v.z()).dot(camera);
            bounds.Add(f.vertices.back());
        }
        f.depth /= f.vertices.size();
        facets.push_back(std::move(f));
    }
    for (const auto& guide : {geo.beam, geo.nps, geo.sweeper}) {
        bounds.Add(projection(guide.from));
        bounds.Add(projection(guide.to));
    }
    const Box draw{card.x + 32., card.y + 52., card.w - 64., card.h - 74.};
    Rectangle(cr, card, kCard);
    Text(cr, card.x + 16., card.y + 24., title, 15., kInk, true);
    Text(cr, card.x + 16., card.y + 43., coordinates, 11., kMuted);
    const auto fit = [&](Point p) { return bounds.Fit(p, draw); };
    std::stable_sort(facets.begin(), facets.end(), [](const Facet& a, const Facet& b) {
        return a.depth < b.depth;
    });
    for (auto& facet : facets) {
        for (auto& v : facet.vertices) v = fit(v);
        Path(cr, facet.vertices);
        const auto c = ComponentColor(facet.component);
        if (facet.component != Component::Chamber) {
            Color(cr, c);
            cairo_fill_preserve(cr);
            Color(cr, kInk, .20);
        } else {
            Color(cr, c, .26);
        }
        cairo_set_line_width(cr, .47);
        cairo_stroke(cr);
    }
    const auto guide = [&](const Display::Guide& axis, G4Colour colour) {
        const auto a = fit(projection(axis.from)), b = fit(projection(axis.to));
        const double dash[] = {6., 4.};
        cairo_set_dash(cr, dash, 2, 0.);
        Line(cr, a, b, kWhite, 3.0);
        Line(cr, a, b, colour, 1.5);
        cairo_set_dash(cr, nullptr, 0, 0.);
        return b;
    };
    const auto beam = guide(geo.beam, kBeam);
    guide(geo.sweeper, kSweeper);
    guide(geo.nps, kNps);
    const auto target = fit(projection(geo.targetCenter));
    cairo_arc(cr, target.x, target.y, 3.7, 0., 2. * std::acos(-1.));
    Color(cr, kTarget);
    cairo_fill_preserve(cr);
    Color(cr, kWhite);
    cairo_set_line_width(cr, .7);
    cairo_stroke(cr);
    Text(cr, beam.x - 22, beam.y - 7, "+Z", 10., kBeam, true);
    const double scale = bounds.Scale(draw) * CLHEP::m;
    const Point ruler{card.x + 17., card.y + card.h - 12.};
    Line(cr, ruler, {ruler.x + scale, ruler.y}, kMuted, 1.2);
    Line(cr, {ruler.x, ruler.y - 3.}, {ruler.x, ruler.y + 3.}, kMuted, 1.);
    Line(cr, {ruler.x + scale, ruler.y - 3.}, {ruler.x + scale, ruler.y + 3.}, kMuted, 1.);
    Text(cr, ruler.x + scale + 7., ruler.y + 4., "1 m", 10., kMuted);
}

void OverviewPage(cairo_t* cr, const Display::Geometry& geo,
                  const NpsSimulationReport::Metadata& m,
                  std::optional<long long> finalRootEntries, std::size_t displayed)
{
    const auto& s = m.settings;
    const bool avnish = m.replay == ReplayMode::AvnishWfCalibrated;
    const std::string replay = avnish ? kAvnishWfReconstructionVersion :
        (m.replay == ReplayMode::Waveform ? "Waveform (wf)" : "Pass2 (pass2)");
    Text(cr, kLeft, 42, "HALL C  |  GEANT4 + SIMC", 11.5, kMuted, true);
    Text(cr, kLeft, 78, "Simulation overview", 30., kInk, true);
    FittedText(cr, kLeft, 108, 700., s.geometry + "   |   Run " +
               std::to_string(m.run) + "   |   " + s.target + "   |   " + replay, 14.5, kMuted);
    if (finalRootEntries) {
        Text(cr, 756., 44, "EVENT COVERAGE", 10.5, kMuted, true);
        FittedText(cr, 756., 71, 284., std::to_string(*finalRootEntries) + " written / " +
                   std::to_string(displayed) + " shown", 15., kInk, true);
        Text(cr, 756., 92, displayed ? "First 2,000 records at most; 100 faces per page"
                                   : "No written events; overview only", 10.5, kMuted);
    } else {
        Text(cr, 756., 44, "IN PROGRESS  /  PDF CHECKPOINT", 10.5, kInProgress, true);
        FittedText(cr, 756., 71, 284., std::to_string(displayed) + " event records captured",
                   15., kInk, true);
        Text(cr, 756., 92, "ROOT not finalized; final event total pending", 10.5, kMuted);
    }
    Line(cr, {kLeft, 128}, {kPageW - kLeft, 128}, kRule, 1.);

    using Row = std::pair<std::string, std::string>;
    constexpr double panelWidth = (1000. - 32.) / 3.;
    const auto panel = [&](double x, const char* title, const std::vector<Row>& rows) {
        Rectangle(cr, {x, 145., panelWidth, 205.}, kCard);
        Rectangle(cr, {x, 145., 3., 205.}, kNps);
        Text(cr, x + 16., 173., title, 13., kInk, true);
        Line(cr, {x + 16., 186.}, {x + panelWidth - 16., 186.}, kRule, .7);
        double y = 209.;
        for (const auto& row : rows) {
            FittedText(cr, x + 16., y, 127., row.first, 11.5, kMuted);
            FittedText(cr, x + 151., y, panelWidth - 167., row.second, 14., kInk);
            y += 29.;
        }
    };
    panel(kLeft, "Beam and SIMC setting", {
        {"Master setting", s.masterSetting},
        {"CSV run range", std::to_string(s.runBegin) + "-" + std::to_string(s.runEnd)},
        {"Beam energy", Fixed(s.beamEnergyGeV, 6) + " GeV"},
        {"HMS momentum", Fixed(s.hmsMomentumGeV, 4) + " GeV/c"},
        {"HMS / beam angle", Fixed(s.hmsAngleDeg) + " deg"}
    });
    panel(kLeft + panelWidth + 16., "NPS and sweeper geometry", {
        {"NPS face distance", Fixed(s.npsFaceDistanceCm) + " cm"},
        {"NPS / beam angle", Fixed(s.npsAngleDeg, 4) + " deg"},
        {"Sweeper / beam angle", Fixed(geo.sweeperAngleDeg, 4) + " deg"},
        {"Offset from NPS", Fixed(m.sweeperOffsetDeg) + " deg to beam"},
        {"Transport field", m.sweeperFieldOn ? "ON" : "OFF"}
    });
    panel(kLeft + 2. * (panelWidth + 16.), "Cluster reconstruction", {
        {"Centroid W0", avnish ? "Energy-dependent" : Fixed(LegacyReplayCentroidW0(m.replay), 1)},
        {"Block positions", m.replay == ReplayMode::Pass2 ? "HCANA / 2.16 cm" : "Waveform / 2.15 cm"},
        {avnish ? "2x2 seed threshold" : "2x2 filter threshold", Fixed(kOffline2x2ThresholdGeV, 1) + " GeV"},
        {"Pulse time window", avnish ? "All simultaneous" : "-5 to +5 ns"},
        {"Energy multiplier", Fixed(ReplayEnergyScale(m.replay), avnish ? 3 : 2)}
    });

    Text(cr, kLeft, 377., std::string(avnish ? "WF seed and growth" : "NPS_SOFT grouping") +
         "   |   All block pulses set to 0 ns   |   No additional PDF event selection", 12.);
    Text(cr, kLeft, 398., "Atlas colors: raw Geant4 deposit in MeV/crystal, before the reconstruction energy multiplier.", 12., kMuted);
    if (avnish) {
        FittedText(cr, kLeft, 417., 1000., std::string("W0(E) = ") + kAvnishWfCentroidW0Formula +
                   "   |   L(E) = " + kAvnishWfShowerPathFormula + " cm   |   E = cluster energy in GeV",
                   12., kMuted);
    }
    Text(cr, kLeft, 435., "Placed detector geometry", 16., kInk, true);
    OverviewView(cr, geo, {kLeft, 451, 1000, 329}, "Oblique detector view",
                 "Orthographic projection of placed Geant4 solids", {-.68, 0., .73}, {.28, .92, .26});
    OverviewView(cr, geo, {kLeft, 796, 492, 268}, "Plan view (XZ)",
                 "Looking down from +Y  /  +Z right, +X up", {0., 0., 1.}, {1., 0., 0.});
    OverviewView(cr, geo, {548, 796, 492, 268}, "Elevation (YZ)",
                 "Looking from -X  /  +Z right, +Y up", {0., 0., 1.}, {0., 1., 0.});
    const std::array<std::pair<G4Colour, const char*>, 5> key{{
        {kBeam, "Beam +Z guide"}, {kTarget, "Target"}, {kChamber, "Scattering chamber"},
        {kSweeper, "Sweeper"}, {kNps, "NPS calorimeter"}
    }};
    for (std::size_t i = 0; i < key.size(); ++i) {
        const double x = kLeft + i * 198.;
        Rectangle(cr, {x, 1082, 12, 12}, key[i].first);
        Text(cr, x + 20, 1093, key[i].second, 11.5);
    }
    Text(cr, kLeft, 1116., "Dashed lines are axis guides; the beam guide is not a placed beam pipe. HMS values describe the SIMC setting.", 11., kMuted);
    Line(cr, {kLeft, 1132.}, {kPageW - kLeft, 1132.}, kRule, .8);
    Text(cr, kLeft, 1153., "EXECUTION AND APPLICATION DEFAULTS", 10.5, kMuted, true);
    Text(cr, kLeft, 1173., "Input tree: " + m.simcTree + "  /  " + std::to_string(m.simcEntries) +
         " entries    |    Output tree: nerd    |    " +
         (m.interactive ? "Interactive session" : "Batch request: " + std::to_string(m.batchEventLimit) + " events"), 11.5);
    Text(cr, kLeft, 1191., "Default physics: standard EM + decay; optical physics disabled; production range cut " +
         Fixed(m.defaultCutMm, 1) + " mm.", 11., kMuted);
    Text(cr, kLeft, 1209., "Random start: " + m.randomEngine + "; configured seed inputs " +
         std::to_string(m.configuredSeeds[0]) + ", " + std::to_string(m.configuredSeeds[1]) +
         "; index " + std::to_string(m.configuredSeedIndex) + " for each Geant run.", 11., kMuted);
    Text(cr, kLeft, 1240., "FILE PROVENANCE", 10.5, kMuted, true);
    double y = 1262.;
    LabeledPath(cr, y, m.configInput == m.configSource ? "Settings CSV" : "Settings CSV origin", m.configSource);
    if (m.configInput != m.configSource) LabeledPath(cr, y, "Settings CSV read", m.configInput);
    LabeledPath(cr, y, "SIMC input source", m.simcSource);
    if (m.simcInput != m.simcSource) LabeledPath(cr, y, "SIMC input read", m.simcInput);
    LabeledPath(cr, y, "ROOT output", m.rootOutput);
    Line(cr, {kLeft, 1390.}, {kPageW - kLeft, 1390.}, kRule, .8);
    Text(cr, kLeft, 1410., displayed ? "Atlas follows ROOT write order, including empty events. All reconstructed clusters are outlined."
                                  : "No events were written. This PDF contains only the detector overview.", 10.5, kMuted);
}

using Face = std::array<std::array<Point, 4>, 1080>;

Face FitFaces(const Display::Geometry& geo)
{
    Face face;
    Bounds bounds;
    for (std::size_t i = 0; i < geo.cells.size(); ++i) {
        for (std::size_t j = 0; j < geo.cells[i].size(); ++j) {
            const auto relative = geo.cells[i][j] - geo.faceCenter;
            face[i][j] = {relative.dot(geo.faceRight), -relative.dot(geo.faceUp)};
            bounds.Add(face[i][j]);
        }
    }
    for (auto& cell : face)
        for (auto& p : cell) p = bounds.Fit(p, {0., 0., kFaceW, kFaceH});
    return face;
}

void ClusterPerimeters(cairo_t* cr, const Face& face, const NpsSimulationReport::Clusters& clusters)
{
    constexpr int rows = 36, cols = 30;
    for (const auto& cluster : clusters) {
        std::array<bool, rows * cols> members{};
        for (auto id : cluster) members[id] = true;
        for (const int id : cluster) {
            const int row = id % rows, col = id / rows;
            // Corners are ordered (-X,-Y), (+X,-Y), (+X,+Y), (-X,+Y)
            // in the local crystal frame. Increasing column means local -X.
            const std::array<int, 4> neighbor{{row > 0 ? id - 1 : -1,
                col > 0 ? id - rows : -1, row + 1 < rows ? id + 1 : -1,
                col + 1 < cols ? id + rows : -1}};
            for (std::size_t edge = 0; edge < neighbor.size(); ++edge) {
                if (neighbor[edge] >= 0 && members[neighbor[edge]]) continue;
                const auto a = face[id][edge], b = face[id][(edge + 1) % 4];
                cairo_move_to(cr, a.x, a.y);
                cairo_line_to(cr, b.x, b.y);
            }
        }
    }
    Color(cr, kWhite);
    cairo_set_line_width(cr, .95);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_stroke_preserve(cr);
    Color(cr, kCluster);
    cairo_set_line_width(cr, .52);
    cairo_stroke(cr);
}

// Reuse one hi-res empty face as a PDF image XObject. Only nonzero cells
// and cluster membership add drawing commands to each of the 2000 tiles.
Surface EmptyFace(const Face& face)
{
    constexpr double scale = 5.;
    Surface surface(cairo_image_surface_create(CAIRO_FORMAT_RGB24, kFaceW * scale,
                                               kFaceH * scale), cairo_surface_destroy);
    Check(cairo_surface_status(surface.get()));
    cairo_surface_set_device_scale(surface.get(), scale, scale);
    Context cr(cairo_create(surface.get()), cairo_destroy);
    Rectangle(cr.get(), {0., 0., kFaceW, kFaceH}, kWhite);
    for (const auto& cell : face) Path(cr.get(), cell);
    Color(cr.get(), Display::DepositColour(0.));
    cairo_fill_preserve(cr.get());
    cairo_set_line_width(cr.get(), .12);
    Color(cr.get(), kEdge);
    cairo_stroke(cr.get());
    Check(cairo_status(cr.get()));
    return surface;
}

constexpr std::array<double, 6> kPaletteProbe{{0., .5, 1., 10., 100., 500.}};

void EventHeader(cairo_t* cr, const NpsSimulationReport::Metadata& m,
                 std::size_t start, std::size_t end)
{
    Text(cr, kLeft, 42, "NPS CALORIMETER  /  FRONT FACE", 25., kInk, true);
    Text(cr, 641, 41, m.settings.geometry + "  /  run " + std::to_string(m.run) +
         "  /  ROOT entries " + std::to_string(start) + "-" + std::to_string(end), 13., kMuted);
    Text(cr, kLeft, 67, "View from target  /  30 x 36 placed crystals  /  local +X left, +Y up"
         "    |    ROOT entry, SIMC entry and Geant run:event are zero-based.", 13., kMuted);
    Text(cr, kLeft, 100, "Raw MeV per crystal", 12., kInk, true);
    double x = 190;
    for (std::size_t i = 0; i < kPaletteProbe.size(); ++i) {
        Rectangle(cr, {x, 87, 14, 14}, Display::DepositColour(kPaletteProbe[i] * CLHEP::MeV));
        Text(cr, x + 20, 99, Display::DepositLabel(i), 10.5);
        x += (i == 5 ? 103 : 93);
    }
    cairo_rectangle(cr, 770, 87, 14, 14);
    Color(cr, kCluster);
    cairo_set_line_width(cr, 1.1);
    cairo_stroke(cr);
    Text(cr, 792, 99, "Reconstructed cluster boundary", 11., kInk, true);
    Line(cr, {kLeft, 115}, {kPageW - kLeft, 115}, kRule, 1.);
}
} // namespace

std::filesystem::path NpsSimulationReport::CompanionPath(std::filesystem::path rootPath)
{
    if (rootPath.extension() == ".root") return rootPath.replace_extension(".pdf");
    return rootPath += ".pdf";
}

std::filesystem::path NpsSimulationReport::CheckpointPath(std::filesystem::path rootPath)
{
    return CompanionPath(std::move(rootPath)).replace_extension(".in-progress.pdf");
}

bool NpsSimulationReport::PathsAlias(const fs::path& a, const fs::path& b)
{
    if (fs::weakly_canonical(a) == fs::weakly_canonical(b)) return true;
    std::error_code error;
    return fs::equivalent(a, b, error);
}

NpsSimulationReport::NpsSimulationReport(fs::path rootPath, fs::path stagedRootPath,
                                         Display::Geometry geometry, Metadata metadata, fs::path sharedCheckpoint)
    : fRootPath(std::move(rootPath)), fStagedRootPath(std::move(stagedRootPath)),
      fPdfPath(CompanionPath(fRootPath)),
      fCheckpointPath(CheckpointPath(fRootPath)),
      fSharedCheckpoint(std::move(sharedCheckpoint)),
      fGeometry(std::move(geometry)), fMetadata(std::move(metadata))
{}

void NpsSimulationReport::PublishSharedCheckpoint() const
{
    // Recheck since worker and destination names can be created after launch.
    const std::array<fs::path, 9> protectedPaths{{
        fRootPath, fStagedRootPath, fPdfPath, fCheckpointPath, fMetadata.rootOutput, fMetadata.simcInput,
        fMetadata.simcSource, fMetadata.configInput, fMetadata.configSource
    }};
    for (const auto& path : protectedPaths) {
        if (PathsAlias(fSharedCheckpoint, path))
            throw std::runtime_error("destination aliases protected path " + path.string());
    }
    TemporaryPdf shared(fSharedCheckpoint, fStagedRootPath);
    shared.CopyFrom(fCheckpointPath);
    shared.Publish(fSharedCheckpoint);
}

void NpsSimulationReport::Record(long long simcEntry, int geantRun, int geantEvent,
                                 const Display::Deposits& raw, Clusters clusters)
{
    if (!Collecting()) return;
    Event event{simcEntry, geantRun, geantEvent, {}, std::move(clusters)};
    for (std::size_t block = 0; block < raw.size(); ++block) {
        if (const auto bin = Display::DepositBin(raw[block]); bin != 0)
            event.hits.emplace_back(block, bin);
    }
    fEvents.push_back(std::move(event));
    if (!Collecting()) {
        // This transition is reached exactly once, after the 2000th successful
        // TTree::Fill. Only the PDF is published; ROOT remains open.
        try {
            Write(std::nullopt);
            G4cout << "Companion PDF checkpoint: " << fCheckpointPath.string()
                   << " (" << fEvents.size() << " event records captured; ROOT still open)" << G4endl;
        } catch (const std::exception& e) {
            G4cerr << "WARNING: cannot write companion PDF checkpoint " << fCheckpointPath.string()
                   << ": " << e.what() << ". Continuing transport; will retry after ROOT finalization."
                   << G4endl;
            return;
        }
        if (!fSharedCheckpoint.empty()) {
            try {
                PublishSharedCheckpoint();
                G4cout << "Shared companion PDF checkpoint: " << fSharedCheckpoint.string() << G4endl;
            } catch (const std::exception& e) {
                G4cerr << "WARNING: cannot publish shared companion PDF checkpoint "
                       << fSharedCheckpoint.string() << ": " << e.what()
                       << ". Keeping the worker-local PDF and normal final SWIF stage-out." << G4endl;
            }
        }
    }
}

void NpsSimulationReport::Finalize(long long rootEntries) const
{
    if (rootEntries < 0 || fEvents.size() !=
        static_cast<std::size_t>(std::min<long long>(rootEntries, kMaxEvents)))
        throw std::runtime_error("PDF event capture does not match the number of written ROOT entries");
    Write(rootEntries);
}

void NpsSimulationReport::Write(std::optional<long long> finalRootEntries) const
{
    const auto& destination = finalRootEntries ? fPdfPath : fCheckpointPath;
    TemporaryPdf temp(destination, finalRootEntries ? fRootPath : fStagedRootPath);
    Surface pdf(cairo_pdf_surface_create_for_stream(TemporaryPdf::Write, &temp, kPageW, kPageH),
                cairo_surface_destroy);
    Check(cairo_surface_status(pdf.get()));
    cairo_pdf_surface_set_metadata(pdf.get(), CAIRO_PDF_METADATA_TITLE,
                                   ("Hall C NPS simulation / " + fMetadata.settings.geometry).c_str());
    Context cr(cairo_create(pdf.get()), cairo_destroy);
    OverviewPage(cr.get(), fGeometry, fMetadata, finalRootEntries, fEvents.size());
    cairo_show_page(cr.get());

    const auto face = FitFaces(fGeometry);
    const auto empty = EmptyFace(face);
    const auto eventPages = (fEvents.size() + kPerPage - 1) / kPerPage;
    for (std::size_t page = 0; page < eventPages; ++page) {
        const auto start = page * kPerPage, end = std::min(start + kPerPage, fEvents.size());
        EventHeader(cr.get(), fMetadata, start, end - 1);
        for (auto idx = start; idx < end; ++idx) {
            const auto& event = fEvents[idx];
            const double x = kLeft + ((idx - start) % 10) * kTileX;
            const double y = kFirstTileY + ((idx - start) / 10) * kTileY;
            FittedText(cr.get(), x + 3, y + 8, kTileX - 6, "ROOT " + std::to_string(idx) +
                       "  /  SIMC " + (event.simcEntry < 0 ? "-" : std::to_string(event.simcEntry)), 8.2, kInk, true);
            FittedText(cr.get(), x + 3, y + 17, kTileX - 6, "G4 " + std::to_string(event.geantRun) + ":" +
                       std::to_string(event.geantEvent) + " / " + std::to_string(event.clusters.size()) +
                       (event.clusters.size() == 1 ? " cluster" : " clusters") +
                       (event.hits.empty() ? " / empty" : ""), 7.2, kMuted);
            cairo_save(cr.get());
            cairo_translate(cr.get(), x + kFaceX, y + kFaceY);
            cairo_set_source_surface(cr.get(), empty.get(), 0., 0.);
            cairo_rectangle(cr.get(), 0., 0., kFaceW, kFaceH);
            cairo_fill(cr.get());
            for (const auto& hit : event.hits) {
                Path(cr.get(), face[hit.first]);
                Color(cr.get(), Display::DepositColour(kPaletteProbe[hit.second] * CLHEP::MeV));
                cairo_fill(cr.get());
            }
            ClusterPerimeters(cr.get(), face, event.clusters);
            cairo_restore(cr.get());
        }
        Line(cr.get(), {kLeft, 1385}, {kPageW - kLeft, 1385}, kRule, 1.);
        Text(cr.get(), kLeft, 1410, "HALL C NPS    /    Empty faces are written ROOT events with no raw crystal deposit.",
             12., kMuted);
        if (!finalRootEntries)
            Text(cr.get(), 739, 1410, "IN PROGRESS", 11., kInProgress, true);
        Text(cr.get(), 888, 1410, "Face page " + std::to_string(page + 1) + " / " +
             std::to_string(eventPages), 12., kMuted);
        cairo_show_page(cr.get());
    }
    Check(cairo_status(cr.get()));
    cr.reset();
    cairo_surface_finish(pdf.get());
    Check(cairo_surface_status(pdf.get()));
    temp.Publish(destination);
}
