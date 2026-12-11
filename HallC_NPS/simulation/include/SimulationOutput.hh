#ifndef SimulationOutput_h
#define SimulationOutput_h

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fcntl.h>
#include <stdexcept>
#include <system_error>
#include <vector>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

// Hold the same directory lock through both ROOT and PDF publication. A
// competing DVCS process can still stage its output while this lock is held.
class SimulationPublicationLock {
public:
    explicit SimulationPublicationLock(const std::filesystem::path& destination)
    {
        const auto directory = destination.has_parent_path() ? destination.parent_path()
                                                              : std::filesystem::path(".");
        fDescriptor = open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (fDescriptor < 0)
            throw std::system_error(errno, std::generic_category(), "open output publication directory");
        int result;
        do {
            result = flock(fDescriptor, LOCK_EX);
        } while (result < 0 && errno == EINTR);
        if (result < 0) {
            const auto error = errno;
            close(fDescriptor);
            throw std::system_error(error, std::generic_category(), "lock output publication directory");
        }
    }
    ~SimulationPublicationLock() { close(fDescriptor); }
    SimulationPublicationLock(const SimulationPublicationLock&) = delete;
    SimulationPublicationLock& operator=(const SimulationPublicationLock&) = delete;

private:
    int fDescriptor;
};

// A sibling stage keeps partially written ROOT files out of the final path.
class StagedRoot {
public:
    explicit StagedRoot(const std::filesystem::path& destination) : fDestination(destination)
    {
        if (destination.filename().empty() || std::filesystem::is_directory(destination))
            throw std::runtime_error("ROOT output is not a file path: " + destination.string());
        const auto pattern = (destination.parent_path() / ".geant-root-XXXXXX.root").string();
        std::vector<char> name(pattern.begin(), pattern.end());
        name.push_back('\0');
        const int fd = mkstemps(name.data(), 5);
        if (fd < 0) throw std::system_error(errno, std::generic_category(), "create staged ROOT output");
        const auto mask = umask(0);
        umask(mask);
        const int permissionStatus = fchmod(fd, 0666 & ~mask);
        const int permissionError = errno;
        const int closeStatus = close(fd);
        if (permissionStatus != 0 || closeStatus != 0) {
            const int error = permissionStatus != 0 ? permissionError : errno;
            std::remove(name.data());
            throw std::system_error(error, std::generic_category(), "prepare staged ROOT output");
        }
        fStaged = name.data();
    }

    ~StagedRoot() { if (!fStaged.empty()) std::remove(fStaged.c_str()); }
    StagedRoot(const StagedRoot&) = delete;
    StagedRoot& operator=(const StagedRoot&) = delete;
    const std::filesystem::path& Path() const { return fStaged; }

    // Quarantine an earlier report before exposing the new ROOT. If the
    // replacement fails, restore the previous report beside its ROOT.
    std::filesystem::path Publish(const std::filesystem::path& companion)
    {
        namespace fs = std::filesystem;
        const auto status = fs::symlink_status(companion);
        fs::path previous;
        if (fs::is_regular_file(status) || fs::is_symlink(status)) {
            const auto pattern = (companion.parent_path() / ".geant-previous-XXXXXX").string();
            std::vector<char> name(pattern.begin(), pattern.end());
            name.push_back('\0');
            if (!mkdtemp(name.data()))
                throw std::system_error(errno, std::generic_category(), "quarantine prior companion PDF");
            previous = fs::path(name.data()) / companion.filename();
            try {
                fs::rename(companion, previous);
            } catch (...) {
                std::error_code unused;
                fs::remove(previous.parent_path(), unused);
                throw;
            }
        }
        try {
            fs::rename(fStaged, fDestination);
        } catch (const fs::filesystem_error& publication) {
            if (!previous.empty()) {
                std::error_code restore;
                fs::rename(previous, companion, restore);
                if (restore)
                    throw std::runtime_error(std::string(publication.what()) + "; could not restore PDF: "
                                             + restore.message() + "; previous PDF is at " + previous.string());
                std::error_code unused;
                fs::remove(previous.parent_path(), unused);
            }
            throw;
        }
        fStaged.clear();
        return previous;
    }

private:
    const std::filesystem::path fDestination;
    std::filesystem::path fStaged;
};

#endif
