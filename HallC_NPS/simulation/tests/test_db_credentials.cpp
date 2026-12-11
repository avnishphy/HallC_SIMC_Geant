#ifdef NDEBUG
#undef NDEBUG
#endif

#include "NpsDbCredentials.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

int main(int argc, char* argv[])
{
    assert(argc == 2);
    const auto scratch = fs::path(argv[1]);
    const auto credentials = scratch / "credentials";
    setenv("NPS_DB_CREDENTIALS_FILE", credentials.c_str(), 1);
    const auto rejects = [](const std::string& diagnostic) {
        try {
            NpsDbCredentials::Load();
            assert(false);
        } catch (const std::runtime_error& error) {
            assert(std::string(error.what()).find(diagnostic) != std::string::npos);
        }
    };
    rejects("cannot open NPS database credentials file");
    std::ofstream(credentials) << "fixture-account\nsample-only-secret;@\n";
    fs::permissions(credentials, fs::perms::owner_read | fs::perms::owner_write);
    const auto loaded = NpsDbCredentials::Load();
    assert(loaded.first == "fixture-account" && loaded.second == "sample-only-secret;@");
    fs::permissions(credentials, fs::perms::group_read, fs::perm_options::add);
    rejects("owned by this account");
    fs::permissions(credentials, fs::perms::group_read, fs::perm_options::remove);
    const auto alias = scratch / "link";
    fs::create_symlink(credentials, alias);
    setenv("NPS_DB_CREDENTIALS_FILE", alias.c_str(), 1);
    rejects("cannot open NPS database credentials file");
    setenv("NPS_DB_CREDENTIALS_FILE", credentials.c_str(), 1);
    std::ofstream(credentials) << "fixture-account\n\n";
    rejects("two nonempty lines");
}
