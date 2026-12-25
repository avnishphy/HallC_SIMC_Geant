#include "NpsDetectorDisplay.hh"
#include "dvcsGlobals.hh"

#include "G4Box.hh"
#include "G4Tubs.hh"
#include "G4LogicalVolume.hh"
#include "G4Polyline.hh"
#include "G4Polyhedron.hh"
#include "G4SystemOfUnits.hh"
#include "G4Text.hh"
#include "G4Transform3D.hh"
#include "G4UImanager.hh"
#include "G4VPhysicalVolume.hh"
#include "G4VUserVisAction.hh"
#include "G4VViewer.hh"
#include "G4VisAttributes.hh"
#include "G4VisExtent.hh"
#include "G4VisManager.hh"
#include "G4Scene.hh"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace {
const G4Colour kInk(0.07, 0.15, 0.23);
const G4Colour kMuted(0.30, 0.37, 0.45);
const G4Colour kGrid(0.55, 0.63, 0.70);
const G4Colour kFrame(0.24, 0.34, 0.43);
const G4Colour kBeam(0.24, 0.38, 0.58);
const G4Colour kTarget(0.84, 0.31, 0.13);
const G4Colour kSweeper(0.43, 0.38, 0.62);
const G4Colour kNps(0.11, 0.55, 0.50);
const std::array<G4Colour, 6> kEnergyColours{{
    {0.87, 0.91, 0.94}, {0.40, 0.64, 0.88}, {0.13, 0.47, 0.69},
    {0.07, 0.59, 0.51}, {0.91, 0.54, 0.10}, {0.79, 0.20, 0.16}
}};
const std::array<const char*, 6> kEnergyLabels{{
    "0 (empty)", ">0 to <1", "1 to <10", "10 to <100", "100 to <500", ">=500 (color cap)"
}};

struct Callback : G4VUserVisAction {
    explicit Callback(std::function<void()> draw) : fDraw(std::move(draw)) {}
    void Draw() override { fDraw(); }
    std::function<void()> fDraw;
};

G4Transform3D Placement(const G4VPhysicalVolume& volume)
{
    const auto p = volume.GetObjectTranslation();
    return G4Transform3D(volume.GetObjectRotationValue(), p);
}

void Text2D(G4VVisManager& vis, const G4String& label, double x, double y,
            double size, const G4Colour& colour = kInk)
{
    G4Text text(label, G4Point3D(x, y, 0));
    text.SetScreenSize(size);
    text.SetLayout(G4Text::left);
    G4VisAttributes attr(colour);
    text.SetVisAttributes(attr);
    vis.Draw2D(text);
}

void Line3D(G4VVisManager& vis, const G4Point3D& a, const G4Point3D& b,
            const G4Colour& colour, double width = 1.)
{
    G4Polyline line;
    line.push_back(a);
    line.push_back(b);
    G4VisAttributes attr(colour);
    attr.SetLineWidth(width);
    line.SetVisAttributes(attr);
    vis.Draw(line);
}

void Text3D(G4VVisManager& vis, const G4String& label, const G4Point3D& p, double size,
            const G4Colour& colour = kInk)
{
    G4Text text(label, p);
    text.SetScreenSize(size);
    text.SetLayout(G4Text::left);
    G4VisAttributes attr(colour);
    text.SetVisAttributes(attr);
    vis.Draw(text);
}

void NamedMarker(G4VVisManager& vis, const G4Point3D& p, const G4Vector3D& displacement,
                 const G4String& name, const G4Colour& colour)
{
    const G4Point3D label = p + displacement;
    Line3D(vis, p, label, colour, 1.5);
    G4Text text(name, label);
    text.SetScreenSize(18.);
    text.SetOffset(7., 5.);
    text.SetLayout(G4Text::centre);
    G4VisAttributes attr(kInk);
    text.SetVisAttributes(attr);
    vis.Draw(text);
}

G4Point3D AxisAtZ(const G4Point3D& p, const G4Vector3D& direction, double z)
{
    if (std::abs(direction.z()) < 1.e-9) return p;
    return p + ((z - p.z()) / direction.z()) * direction;
}

G4String VectorArgs(const G4Vector3D& vector)
{
    std::ostringstream out;
    out << std::setprecision(12) << vector.x() << ' ' << vector.y() << ' ' << vector.z();
    return out.str();
}
}

struct NpsDetectorDisplay::Impl {
    using Kind = Component;
    struct Part {
        const G4VSolid* solid;
        G4Transform3D transform;
        Kind kind;
    };
    struct Cell {
        const G4Box* box = nullptr;
        G4Transform3D transform{};
    };

    Impl(const G4VPhysicalVolume& world, const G4String& setting, const G4String& target,
         bool announce = true)
        : overview([this] { DrawOverview(); }), face([this] { DrawFace(); })
    {
        Walk(world, G4Transform3D{}, -1);
        // The current transport geometry omits the beam pipes. Continue the
        // coordinate-axis guide to the placed NPS range, not to a fake pipe.
        beamEnd = std::max(beamEnd, npsCenter.z());
        std::ostringstream line;
        line << "RUN " << dvcsGlobals::run_number << "    /    " << setting
             << "    /    " << target << "    /    Beam "
             << std::fixed << std::setprecision(3) << dvcsGlobals::Ebeam << " GeV";
        runLabel = line.str();
        line.str("");
        line.clear();
        line << std::fixed << std::setprecision(3)
             << "NPS " << dvcsGlobals::Calo_distance / cm << " cm, "
             << dvcsGlobals::Calo_angle / deg << " deg"
             << "    /    Sweeper axis "
             << std::abs(std::atan2(sweeperAxis.x(), sweeperAxis.z()) / deg)
             << " deg    /    Field " << (dvcsGlobals::SM_field_flag ? "ON" : "OFF");
        geometryLabel = line.str();
        const auto count = std::count_if(cells.begin(), cells.end(), [](const Cell& c) {
            return c.box != nullptr;
        });
        if (announce)
            G4cout << "NPS detector views: " << count << " placed PbWO4 crystal faces." << G4endl;
        if (count == cells.size()) {
            const auto& first = cells.front();
            const auto& last = cells.back();
            const auto a = first.transform * G4Point3D(0., 0., -first.box->GetZHalfLength());
            const auto b = last.transform * G4Point3D(0., 0., -last.box->GetZHalfLength());
            faceCenter = G4Point3D((a.x() + b.x()) / 2., (a.y() + b.y()) / 2., (a.z() + b.z()) / 2.);
            faceNormal = first.transform * G4Vector3D(0., 0., -1.);
            faceUp = first.transform * G4Vector3D(0., 1., 0.);
            faceRight = faceUp.cross(faceNormal);
            faceHalfX = std::abs((a - b).dot(faceRight)) / 2. + first.box->GetXHalfLength();
            faceHalfY = std::abs((a - b).dot(faceUp)) / 2. + first.box->GetYHalfLength();
            faceRadius = 1.11 * std::hypot((a - b).mag() / 2. + first.box->GetXHalfLength(),
                                          first.box->GetYHalfLength());
        }
    }

    void Walk(const G4VPhysicalVolume& volume, const G4Transform3D& parent, int cellId)
    {
        const auto transform = parent * Placement(volume);
        const auto* logical = volume.GetLogicalVolume();
        const auto* solid = logical->GetSolid();
        const auto& name = volume.GetName();
        if (name == "Single") cellId = volume.GetCopyNo();
        if (name == "Crystal" && cellId >= 0 && static_cast<std::size_t>(cellId) < cells.size()) {
            cells[cellId] = {dynamic_cast<const G4Box*>(solid), transform};
        } else if (name == "Beampipe1_pos" || name == "Beampipe2_pos") {
            parts.push_back({solid, transform, Kind::BeamPipe});
            beamEnd = std::max(beamEnd, solid->GetExtent().Transform(transform).GetZmax());
        } else if (name == "ChamberOuter_pos") {
            parts.push_back({solid, transform, Kind::Chamber});
        } else if (name == "Target_pos" || name == "TargetSphere_pos") {
            parts.push_back({solid, transform, Kind::Target});
            if (name == "Target_pos") {
                // The LH2 barrel center is half a cap radius upstream of the liquid midpoint.
                const auto* barrel = dynamic_cast<const G4Tubs*>(solid);
                const double dz = barrel && dvcsGlobals::target_type == 0
                    ? 0.5 * barrel->GetOuterRadius() : 0.;
                targetCenter = transform * G4Point3D(0., 0., dz);
            }
        } else if (name.find("SweepingMagnet_") == 0) {
            parts.push_back({solid, transform, Kind::Sweeper});
        } else if (name == "SweepingMagnetic_pos") {
            sweeperCenter = transform * G4Point3D();
            sweeperAxis = transform * G4Vector3D(0., 0., 1.);
            sweeperLength = 2. * solid->GetExtent().GetZmax();
        } else if (name == "Mother_pos") {
            parts.push_back({solid, transform, Kind::Nps});
            npsCenter = transform * G4Point3D();
        }
        for (int i = 0; i < logical->GetNoDaughters(); ++i)
            Walk(*logical->GetDaughter(i), transform, cellId);
    }

    G4VisExtent OverviewExtent() const
    {
        double x0 = targetCenter.x(), x1 = x0;
        double y0 = targetCenter.y(), y1 = y0;
        double z0 = BeamStart(), z1 = beamEnd;
        for (const auto& part : parts) {
            const auto extent = part.solid->GetExtent().Transform(part.transform);
            x0 = std::min(x0, extent.GetXmin());
            x1 = std::max(x1, extent.GetXmax());
            y0 = std::min(y0, extent.GetYmin());
            y1 = std::max(y1, extent.GetYmax());
            z0 = std::min(z0, extent.GetZmin());
            z1 = std::max(z1, extent.GetZmax());
        }
        const G4Point3D mid((x0 + x1) / 2., (y0 + y1) / 2., (z0 + z1) / 2.);
        const double radius = 1.04 * (G4Point3D(x1, y1, z1) - mid).mag();
        return G4VisExtent(mid, radius);
    }

    double BeamStart() const { return targetCenter.z() - .14 * (beamEnd - targetCenter.z()); }

    Geometry Snapshot() const
    {
        Geometry data{};
        data.faceCenter = faceCenter;
        data.targetCenter = targetCenter;
        data.faceRight = faceRight;
        data.faceUp = faceUp;
        for (std::size_t id = 0; id < cells.size(); ++id) {
            const auto& cell = cells[id];
            if (!cell.box) throw std::runtime_error("Missing physical NPS crystal " + std::to_string(id));
            const double x = cell.box->GetXHalfLength();
            const double y = cell.box->GetYHalfLength();
            const double z = -cell.box->GetZHalfLength();
            const std::array<G4Point3D, 4> local{{{-x, -y, z}, {x, -y, z}, {x, y, z}, {-x, y, z}}};
            for (std::size_t corner = 0; corner < local.size(); ++corner)
                data.cells[id][corner] = cell.transform * local[corner];
        }
        for (const auto& part : parts) {
            const G4Polyhedron* mesh = part.solid->GetPolyhedron();
            if (!mesh)
                throw std::runtime_error("Missing mesh for placed solid " + part.solid->GetName());
            for (int i = 1; i <= mesh->GetNoFacets(); ++i) {
                G4Point3D vertices[4];
                int n = 0;
                mesh->GetFacet(i, n, vertices);
                Polygon polygon{part.kind, {}};
                for (int j = 0; j < n; ++j) polygon.vertices.push_back(part.transform * vertices[j]);
                if (polygon.vertices.size() >= 3) data.polygons.push_back(std::move(polygon));
            }
        }
        const auto npsAxis = -faceNormal;
        data.beam = {{0., 0., BeamStart()}, {0., 0., beamEnd}};
        data.nps = {AxisAtZ(faceCenter, npsAxis, targetCenter.z()), faceCenter};
        data.sweeper = {AxisAtZ(sweeperCenter, sweeperAxis, targetCenter.z()),
                        sweeperCenter + .60 * sweeperLength * sweeperAxis};
        data.sweeperAngleDeg = std::abs(std::atan2(sweeperAxis.x(), sweeperAxis.z()) / deg);
        return data;
    }

    void Header(G4VVisManager& vis, const G4String& title)
    {
        Text2D(vis, title, -.93, .89, 27.);
        Text2D(vis, runLabel, -.93, .81, 15., kMuted);
        Text2D(vis, geometryLabel, -.93, .75, 15., kMuted);
    }

    void DrawOverview()
    {
        auto* vis = G4VVisManager::GetConcreteInstance();
        if (!vis) return;
        for (const Part& part : parts) {
            G4VisAttributes colour(kInk);
            switch (part.kind) {
                case Kind::BeamPipe: colour.SetColour(kBeam); break;
                case Kind::Chamber:
                    colour.SetColour(G4Colour(.47, .61, .71, .35));
                    colour.SetForceWireframe(true);
                    break;
                case Kind::Target: colour.SetColour(kTarget); break;
                case Kind::Sweeper: colour.SetColour(kSweeper); break;
                case Kind::Nps: colour.SetColour(kNps); break;
            }
            vis->Draw(*part.solid, colour, part.transform);
        }
        // +Z is the beam direction, not the rotated NPS axis.
        Line3D(*vis, {0., 0., BeamStart()}, {0., 0., beamEnd}, kBeam, 2.);
        Line3D(*vis, {0., 0., beamEnd}, {9. * cm, 0., beamEnd - 20. * cm}, kBeam, 2.);
        Line3D(*vis, {0., 0., beamEnd}, {-9. * cm, 0., beamEnd - 20. * cm}, kBeam, 2.);
        const auto npsAxis = -faceNormal;
        Line3D(*vis, AxisAtZ(faceCenter, npsAxis, targetCenter.z()), faceCenter, kNps, 2.);
        Line3D(*vis, AxisAtZ(sweeperCenter, sweeperAxis, targetCenter.z()),
               sweeperCenter + .60 * sweeperLength * sweeperAxis, kSweeper, 2.);
        NamedMarker(*vis, targetCenter, {50. * cm, 10. * cm, -29. * cm}, "Target", kTarget);
        NamedMarker(*vis, sweeperCenter, {-136. * cm, 10. * cm, 15. * cm}, "Sweeper", kSweeper);
        NamedMarker(*vis, npsCenter, {-49. * cm, 10. * cm, 21. * cm}, "NPS", kNps);
        NamedMarker(*vis, {0., 0., .82 * beamEnd}, {42. * cm, 10. * cm, 0.}, "Beam +Z", kBeam);
        Header(*vis, "HALL C  /  DETECTOR OVERVIEW");
        Text2D(*vis, "GEANT4  /  Placed solids   |   Beam +Z, NPS and sweeper axis guides   |   Event tracks when available",
               -.93, -.89, 14., kMuted);
    }

    void DrawFace()
    {
        auto* vis = G4VVisManager::GetConcreteInstance();
        if (!vis) return;
        for (std::size_t id = 0; id < cells.size(); ++id) {
            const Cell& cell = cells[id];
            if (!cell.box) continue;
            const double x = cell.box->GetXHalfLength();
            const double y = cell.box->GetYHalfLength();
            const double z = -cell.box->GetZHalfLength();
            // A thin display surface; its x/y footprint and transform are
            // copied from the true crystal front face, not an idealized grid.
            G4PolyhedronBox tile(x, y, .025 * mm);
            G4VisAttributes fill(DepositColour(deposits[id]));
            fill.SetForceSolid(true);
            tile.SetVisAttributes(fill);
            vis->Draw(tile, cell.transform * G4Translate3D(0., 0., z));
            G4Polyline border;
            for (const auto& p : std::array<G4Point3D, 5>{{
                    {-x, -y, z - .04 * mm}, {x, -y, z - .04 * mm},
                    {x, y, z - .04 * mm}, {-x, y, z - .04 * mm}, {-x, -y, z - .04 * mm}}}) {
                border.push_back(cell.transform * p);
            }
            G4VisAttributes outline(deposits[id] > 0. ? kFrame : kGrid);
            border.SetVisAttributes(outline);
            vis->Draw(border);
        }
        Header(*vis, "NPS  /  CALORIMETER FRONT FACE");
        std::ostringstream label;
        if (simcEntry < 0) {
            label << "NO EVENT YET   /   Use /run/beamOn 1";
        } else {
            const auto nHit = std::count_if(deposits.begin(), deposits.end(), [](double e) { return e > 0.; });
            label << "SIMC ENTRY " << simcEntry << "   /   " << nHit << " active crystals"
                  << "   /   Geant4 event ID " << geantEvent;
            const auto peak = std::max_element(deposits.begin(), deposits.end());
            if (*peak > 0.) {
                label << "   /   Peak block " << std::distance(deposits.begin(), peak)
                      << " (" << std::fixed << std::setprecision(1) << *peak / MeV << " MeV)";
            }
        }
        Text2D(*vis, label.str(), -.93, -.86, 15.);
        Text2D(*vis, "View from target   |   30 x 36 placed crystals   |   local +X left, +Y up",
               -.93, -.93, 13., kMuted);
        const auto header = faceCenter + 2.02 * faceHalfX * faceRight + .63 * faceHalfY * faceUp;
        Text3D(*vis, "RAW DEPOSIT", header - 14. * mm * faceRight, 17.);
        Text3D(*vis, "MeV / crystal",
               header - 14. * mm * faceRight - .10 * faceHalfY * faceUp, 13., kMuted);
        for (std::size_t i = 0; i < kEnergyColours.size() && cells.front().box; ++i) {
            // Same surface primitive, rotation and palette as the crystal
            // faces, so both receive identical lighting in any driver.
            const auto p = header - (.27 + .164 * i) * faceHalfY * faceUp;
            const double halfSize = 1.2 * cells.front().box->GetXHalfLength();
            G4PolyhedronBox swatch(halfSize, halfSize, .025 * mm);
            G4VisAttributes attr(kEnergyColours[i]);
            attr.SetForceSolid(true);
            swatch.SetVisAttributes(attr);
            vis->Draw(swatch, G4Transform3D(cells.front().transform.getRotation(), {p.x(), p.y(), p.z()}));
            Text3D(*vis, kEnergyLabels[i], p + 26. * mm * faceRight - 6. * mm * faceUp, 13.);
        }
    }

    Callback overview;
    Callback face;
    std::vector<Part> parts;
    std::array<Cell, 1080> cells{};
    Deposits deposits{};
    G4Point3D targetCenter, sweeperCenter, npsCenter, faceCenter;
    G4Vector3D faceNormal{0., 0., -1.}, faceUp{0., 1., 0.}, faceRight{-1., 0., 0.};
    G4Vector3D sweeperAxis{0., 0., 1.};
    G4double beamEnd = 0., sweeperLength = 0.;
    G4double faceHalfX = 32. * cm, faceHalfY = 38. * cm;
    G4double faceRadius = 55. * cm;
    G4String runLabel, geometryLabel;
    long long simcEntry = -1;
    int geantEvent = -1;
};

NpsDetectorDisplay::NpsDetectorDisplay(const G4VPhysicalVolume& world,
                                       const G4String& setting, const G4String& target)
    : fImpl(std::make_unique<Impl>(world, setting, target)) {}

NpsDetectorDisplay::~NpsDetectorDisplay() = default;

void NpsDetectorDisplay::Register(G4VisManager& vis, G4UImanager& ui)
{
    vis.RegisterRunDurationUserVisAction("DVCSOverview", &fImpl->overview, fImpl->OverviewExtent());
    vis.RegisterRunDurationUserVisAction("DVCSFace", &fImpl->face,
                                        G4VisExtent(fImpl->faceCenter, fImpl->faceRadius));
    ui.ApplyCommand("/control/alias DVCS_FACE_NORMAL " + VectorArgs(fImpl->faceNormal));
    ui.ApplyCommand("/control/alias DVCS_FACE_UP " + VectorArgs(fImpl->faceUp));
}

void NpsDetectorDisplay::ShowEvent(long long simcEntry, int geantEvent, const Deposits& deposits)
{
    fImpl->simcEntry = simcEntry;
    fImpl->geantEvent = geantEvent;
    fImpl->deposits = deposits;
    const auto peak = std::max_element(deposits.begin(), deposits.end());
    G4cout << "NPS display event: SIMC entry " << simcEntry << ", Geant event " << geantEvent;
    if (*peak > 0.) {
        G4cout << ", peak block " << std::distance(deposits.begin(), peak)
               << " raw deposit " << *peak / MeV << " MeV";
    }
    G4cout << G4endl;
    if (auto* vis = G4VisManager::GetInstance()) {
        auto* scene = vis->GetCurrentScene();
        auto* viewer = vis->GetCurrentViewer();
        if (scene && viewer && scene->GetName() == "DVCSFace") {
            // Kept as run-duration drawing so switching views can redraw the
            // same event without another transport. Invalidate any viewer cache.
            viewer->SetNeedKernelVisit(true);
        }
    }
}

std::size_t NpsDetectorDisplay::DepositBin(double e)
{
    if (!(e > 0.)) return 0;
    if (e < 1. * MeV) return 1;
    if (e < 10. * MeV) return 2;
    if (e < 100. * MeV) return 3;
    if (e < 500. * MeV) return 4;
    return 5;
}

G4Colour NpsDetectorDisplay::DepositColour(double e)
{
    return kEnergyColours[DepositBin(e)];
}

const char* NpsDetectorDisplay::DepositLabel(std::size_t bin)
{
    return kEnergyLabels.at(bin);
}

NpsDetectorDisplay::Geometry NpsDetectorDisplay::ReadGeometry(const G4VPhysicalVolume& world)
{
    return Impl(world, "", "", false).Snapshot();
}
