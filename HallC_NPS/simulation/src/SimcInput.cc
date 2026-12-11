#include "SimcInput.hh"

#include "G4ios.hh"
#include "TBranch.h"
#include "TFile.h"
#include "TLeaf.h"
#include "TLeafC.h"
#include "TTree.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>
#include <variant>
#include <vector>

namespace {
constexpr std::array<const char*, 11> kRequired{{
    "Pgamma1x", "Pgamma1y", "Pgamma1z", "Egamma1",
    "Pgamma2x", "Pgamma2y", "Pgamma2z", "Egamma2", "vtx_x", "vtx_y", "vtx_z"
}};

using Scalar = std::variant<Float_t, Double_t, Int_t, UInt_t, Long64_t, ULong64_t,
                            Short_t, UShort_t, Char_t, UChar_t, Bool_t>;
struct Binding {
    std::string name;
    std::string descriptor;
    TBranch* branch;
    Scalar value;
};

template<class T>
T MakeZero() { return T{}; }

// Only exact intrinsic ROOT leaf types. Compressed, object, multileaf and
// array branches are not eligible for scalar mirroring.
std::pair<char, Scalar> LeafType(const std::string& type)
{
    if (type == "Float_t") return {'F', MakeZero<Float_t>()};
    if (type == "Double_t") return {'D', MakeZero<Double_t>()};
    if (type == "Int_t") return {'I', MakeZero<Int_t>()};
    if (type == "UInt_t") return {'i', MakeZero<UInt_t>()};
    if (type == "Long64_t") return {'L', MakeZero<Long64_t>()};
    if (type == "ULong64_t") return {'l', MakeZero<ULong64_t>()};
    if (type == "Short_t") return {'S', MakeZero<Short_t>()};
    if (type == "UShort_t") return {'s', MakeZero<UShort_t>()};
    if (type == "Char_t") return {'B', MakeZero<Char_t>()};
    if (type == "UChar_t") return {'b', MakeZero<UChar_t>()};
    if (type == "Bool_t") return {'O', MakeZero<Bool_t>()};
    return {'\0', MakeZero<Float_t>()};
}

bool ValidBranchName(const std::string& name)
{
    return !name.empty() && name.find_first_not_of(
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") == std::string::npos;
}

void ValidatePhoton(const std::array<Float_t, 4>& p, int slot)
{
    const double momentum = std::hypot(static_cast<double>(p[0]), p[1], p[2]);
    const double energy = p[3];
    const double tolerance = 8. * std::numeric_limits<Float_t>::epsilon() * std::max(energy, momentum);
    if (!(energy > 0. && momentum > 0.) || std::abs(energy - momentum) > tolerance)
        throw std::runtime_error("photon " + std::to_string(slot) +
                                 " must have positive massless E and |p| consistent within Float_t rounding");
}
}

struct SimcInput::Impl {
    ~Impl() { if (tree) tree->ResetBranchAddresses(); }
    std::unique_ptr<TFile> file;
    TTree* tree = nullptr;
    std::set<std::string> inputNames;
    std::vector<std::unique_ptr<Binding>> bindings;
    std::array<const Float_t*, kRequired.size()> required{};
};

SimcInput::SimcInput(const std::string& path, const std::string& treeName)
    : fImpl(std::make_unique<Impl>())
{
    auto& input = *fImpl;
    input.file.reset(TFile::Open(path.c_str(), "READ"));
    if (!input.file || input.file->IsZombie())
        throw OpenError("cannot open SIMC file " + path);
    input.tree = input.file->Get<TTree>(treeName.c_str());
    if (!input.tree) throw std::runtime_error("SIMC tree '" + treeName + "' not found in " + path);

    for (auto* object : *input.tree->GetListOfBranches()) {
        auto* branch = dynamic_cast<TBranch*>(object);
        if (!branch) throw std::runtime_error("non-branch object in SIMC tree branch list");
        const std::string name = branch->GetName();
        if (!input.inputNames.insert(name).second)
            throw std::runtime_error("duplicate SIMC branch name '" + name + "'");
        const auto found = std::find(kRequired.begin(), kRequired.end(), name);
        const bool mandatory = found != kRequired.end();
        const auto* leaves = branch->GetListOfLeaves();
        const auto* leaf = leaves && leaves->GetEntriesFast() == 1
            ? dynamic_cast<const TLeaf*>(leaves->At(0)) : nullptr;
        auto [format, value] = LeafType(leaf ? leaf->GetTypeName() : "");
        const auto descriptor = name + "/" + format;
        // The canonical SIMC converter writes the bare branch title; ROOT's
        // regular leaf-list constructor writes name/type. The leaf title must
        // still be bare to distinguish a scalar from an explicit [1] array.
        const bool scalar = branch->IsA() == TBranch::Class() && leaf && leaf->IsA() != TLeafC::Class() &&
            leaf->GetName() == name && leaf->GetTitle() == name &&
            leaf->GetLenStatic() == 1 && !leaf->GetLeafCount() &&
            (branch->GetTitle() == name || branch->GetTitle() == descriptor) &&
            ValidBranchName(name) && format != '\0';
        if (mandatory && (!scalar || format != 'F'))
            throw std::runtime_error("SIMC branch '" + name + "' must be an exact scalar Float_t leaf of the same name");
        if (!scalar) {
            G4cout << "SIMC input: skipping unsupported ancillary branch '" << name
                   << "' (not a supported same-name scalar)" << G4endl;
            continue;
        }
        if (branch->GetEntries() != input.tree->GetEntries())
            throw std::runtime_error("SIMC branch '" + name + "' has an inconsistent entry count");
        auto binding = std::make_unique<Binding>(Binding{name, descriptor, branch, std::move(value)});
        // Bind through ROOT's typed overload and refuse conversions or unchecked
        // addresses. Stable ownership keeps the branch address valid through Fill.
        const int status = std::visit([&](auto& item) {
            return input.tree->SetBranchAddress(name.c_str(), &item);
        }, binding->value);
        if (status != TTree::kMatch)
            throw std::runtime_error("cannot bind exact SIMC branch '" + name + "' (ROOT status " +
                                     std::to_string(status) + ")");
        if (mandatory) input.required[found - kRequired.begin()] = &std::get<Float_t>(binding->value);
        input.bindings.push_back(std::move(binding));
    }
    for (std::size_t i = 0; i < kRequired.size(); ++i) {
        if (!input.required[i]) throw std::runtime_error(std::string("missing required SIMC branch '") + kRequired[i] + "'");
    }
}

SimcInput::~SimcInput() = default;
Long64_t SimcInput::Entries() const { return fImpl->tree->GetEntries(); }

void SimcInput::MirrorInto(TTree& output)
{
    for (const auto& name : fImpl->inputNames)
        if (output.GetBranch(name.c_str()))
            throw std::runtime_error("SIMC branch '" + name + "' collides with a Geant output branch");
    for (auto& binding : fImpl->bindings) {
        const auto created = std::visit([&](auto& item) {
            return output.Branch(binding->name.c_str(), &item, binding->descriptor.c_str());
        }, binding->value);
        if (!created) throw std::runtime_error("cannot create mirrored branch '" + binding->name + "'");
    }
}

SimcInput::Primaries SimcInput::Read(Long64_t entry)
{
    try {
        if (entry < 0 || entry >= Entries()) throw std::runtime_error("entry out of range");
        for (auto& binding : fImpl->bindings) {
            if (binding->branch->GetEntry(entry) <= 0)
                throw std::runtime_error("cannot read branch '" + binding->name + "'");
        }
        const auto& p = fImpl->required;
        for (std::size_t i = 0; i < p.size(); ++i)
            if (!std::isfinite(*p[i]))
                throw std::runtime_error(std::string("nonfinite value in '") + kRequired[i] + "'");
        Primaries primaries{{*p[0], *p[1], *p[2], *p[3]}, {*p[4], *p[5], *p[6], *p[7]},
                             {*p[8], *p[9], *p[10]}};
        ValidatePhoton(primaries.first, 1);
        ValidatePhoton(primaries.second, 2);
        return primaries;
    } catch (const std::exception& e) {
        throw std::runtime_error("SIMC entry " + std::to_string(entry) + ": " + e.what());
    }
}
