#ifndef NpsDetectorDisplay_h
#define NpsDetectorDisplay_h

#include "G4Colour.hh"
#include "G4Point3D.hh"
#include "G4String.hh"
#include "G4Vector3D.hh"

#include <array>
#include <memory>
#include <vector>

class G4UImanager;
class G4VisManager;
class G4VPhysicalVolume;

// Native Geant4 views and a headless geometry snapshot of the same placements.
class NpsDetectorDisplay {
public:
    using Deposits = std::array<double, 1080>;
    NpsDetectorDisplay(const G4VPhysicalVolume& world, const G4String& setting,
                       const G4String& target);
    ~NpsDetectorDisplay();
    void Register(G4VisManager&, G4UImanager&);
    void ShowEvent(long long simcEntry, int geantEvent, const Deposits&);
    static std::size_t DepositBin(double energy);
    static G4Colour DepositColour(double energy);
    static const char* DepositLabel(std::size_t bin);

    enum class Component { BeamPipe, Chamber, Target, Sweeper, Nps };
    struct Polygon {
        Component component;
        std::vector<G4Point3D> vertices;
    };
    struct Guide {
        G4Point3D from, to;
    };
    struct Geometry {
        // Crystal polygons in world space, indexed by sensitive-detector block ID.
        std::array<std::array<G4Point3D, 4>, 1080> cells;
        G4Point3D faceCenter, targetCenter;
        G4Vector3D faceRight, faceUp;
        std::vector<Polygon> polygons;
        Guide beam, sweeper, nps;
        double sweeperAngleDeg;
    };
    static Geometry ReadGeometry(const G4VPhysicalVolume& world);

private:
    struct Impl;
    std::unique_ptr<Impl> fImpl;
};

#endif
