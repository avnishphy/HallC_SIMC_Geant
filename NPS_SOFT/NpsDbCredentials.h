#ifndef NPS_DB_CREDENTIALS_H
#define NPS_DB_CREDENTIALS_H

#include <cerrno>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <utility>
#include <fcntl.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace NpsDbCredentials {
inline std::pair<std::string, std::string> Load()
{
    const char* overridePath = std::getenv("NPS_DB_CREDENTIALS_FILE");
    std::string path;
    if (overridePath && *overridePath) {
        path = overridePath;
    } else {
        const auto* account = getpwuid(geteuid());
        if (!account) throw std::runtime_error("cannot determine the NPS database credentials file");
        path = std::string("/group/nps/") + account->pw_name + "/.nps-db-credentials";
    }
    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) {
        throw std::runtime_error("cannot open NPS database credentials file; set NPS_DB_CREDENTIALS_FILE "
                                 "or provision /group/nps/<account>/.nps-db-credentials");
    }
    struct stat info {};
    if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_uid != geteuid() ||
        ((info.st_mode & 07777) != 0600 && (info.st_mode & 07777) != 0400)) {
        close(fd);
        throw std::runtime_error("the NPS database credentials file must be a regular file owned by "
                                 "this account with mode 0600 or 0400");
    }
    char input[4097];
    std::size_t size = 0;
    while (size < sizeof(input)) {
        const auto count = read(fd, input + size, sizeof(input) - size);
        if (count == 0) break;
        if (count < 0) {
            if (errno == EINTR) continue;
            close(fd);
            throw std::runtime_error("cannot read the protected NPS database credentials file");
        }
        size += count;
    }
    close(fd);
    const auto malformed = [] {
        return std::runtime_error("the NPS database credentials file must contain two nonempty lines "
                                  "(username then password)");
    };
    if (size == sizeof(input)) throw malformed();
    std::string contents(input, size);
    if (contents.find('\0') != std::string::npos || contents.find('\r') != std::string::npos) {
        throw malformed();
    }
    if (!contents.empty() && contents.back() == '\n') contents.pop_back();
    const auto separator = contents.find('\n');
    if (separator == std::string::npos || separator == 0 || separator + 1 == contents.size() ||
        contents.find('\n', separator + 1) != std::string::npos) {
        throw malformed();
    }
    return {contents.substr(0, separator), contents.substr(separator + 1)};
}
}

#endif
