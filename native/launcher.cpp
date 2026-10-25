#include <sys/stat.h>
#include <fcntl.h>
#include <grp.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

// Deliberately implements only the service contract shipped in module/cts.rc.
// It is NOT Android init, and does not register anything with PID 1.
namespace {
constexpr char kModule[] = "/data/adb/modules/coloros_cts_redirect";
constexpr char kContext[] = "u:r:cts_redirect:s0";

bool trusted(const std::string& path, bool directory = false) {
    struct stat st {};
    return lstat(path.c_str(), &st) == 0 && st.st_uid == 0 &&
           (st.st_mode & 0022) == 0 &&
           (directory ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode));
}

int fail(const char* text) {
    std::fprintf(stderr, "cts-launcher: %s (%s)\n", text, std::strerror(errno));
    return 2;
}
}

int main(int argc, char** argv) {
    if (getuid() != 0 || geteuid() != 0) return fail("root required");
    const std::string base(kModule);
    const std::string rc = base + "/cts.rc";
    if (argc != 1 && !(argc == 3 && std::string(argv[1]) == "--rc" && argv[2] == rc)) {
        errno = EINVAL;
        return fail("expected no arguments, or --rc with the installed cts.rc");
    }
    if (!trusted(base, true) || !trusted(base + "/bin", true) || !trusted(rc)) {
        return fail("module directories and rc must be root-owned and not writable by group/others");
    }
    struct stat st {};
    if (stat(rc.c_str(), &st) != 0 || st.st_size > 4096) return fail("invalid rc size");
    std::ifstream input(rc);
    std::vector<std::string> command;
    bool user = false, group = false, context = false;
    std::string line;
    while (std::getline(input, line)) {
        const auto comment = line.find('#');
        if (comment != std::string::npos) line.resize(comment);
        std::istringstream stream(line);
        std::vector<std::string> words;
        std::string word;
        while (stream >> word) words.push_back(word);
        if (words.empty()) continue;
        if (words[0] == "service" && command.empty() && words.size() == 5 &&
            words[1] == "cts_redirect" && words[2] == base + "/bin/cts-daemon" &&
            words[3] == "--module-dir" && words[4] == base) {
            command.assign(words.begin() + 2, words.end());
        } else if (words == std::vector<std::string>{"user", "root"} && !user) {
            user = true;
        } else if (words == std::vector<std::string>{"group", "root"} && !group) {
            group = true;
        } else if (words == std::vector<std::string>{"seclabel", kContext} && !context) {
            context = true;
        } else if (words == std::vector<std::string>{"disabled"} ||
                   words == std::vector<std::string>{"oneshot"}) {
            // Accepted service options. This foreground launcher never restarts.
        } else {
            errno = EINVAL;
            return fail("unsupported rc directive");
        }
    }
    if (command.empty() || !user || !group || !context || !trusted(command[0])) {
        errno = EINVAL;
        return fail("incomplete/untrusted service contract");
    }
    if (setgroups(0, nullptr) != 0 || setgid(0) != 0 || setuid(0) != 0)
        return fail("cannot set service credentials");
    int fd = open("/proc/self/attr/exec", O_WRONLY | O_CLOEXEC);
    if (fd < 0) return fail("cannot open SELinux exec context");
    const ssize_t written = write(fd, kContext, sizeof(kContext));
    const int saved_errno = errno;
    close(fd);
    errno = saved_errno;
    if (written != static_cast<ssize_t>(sizeof(kContext)))
        return fail("cannot select enforcing custom SELinux domain");
    std::vector<char*> args;
    for (auto& arg : command) args.push_back(arg.data());
    args.push_back(nullptr);
    execv(args[0], args.data());
    return fail("cannot exec custom-domain daemon");
}
