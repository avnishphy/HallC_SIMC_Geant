#ifndef SimcInput_h
#define SimcInput_h

#include "RtypesCore.h"

#include <array>
#include <memory>
#include <stdexcept>
#include <string>

class TTree;

// One checked input stream for both generation and lossless scalar mirroring.
class SimcInput {
public:
    struct OpenError : std::runtime_error { using std::runtime_error::runtime_error; };

    struct Primaries {
        std::array<Float_t, 4> first, second; // px, py, pz, E in SIMC MeV
        std::array<Float_t, 3> vertex;         // SIMC centimetres
    };

    SimcInput(const std::string& path, const std::string& treeName);
    ~SimcInput();
    Long64_t Entries() const;
    void MirrorInto(TTree& output);
    Primaries Read(Long64_t entry);

private:
    struct Impl;
    std::unique_ptr<Impl> fImpl;
};

#endif
