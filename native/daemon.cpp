#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <thread>

// Implemented by socket_server.cpp. The server authenticates the exact target
// UID with SO_PEERCRED before invoking the fixed contextual-search Binder call.
int start_server(uid_t targetUid);
void serve_once(int listener);

namespace {
constexpr char kModule[] = "/data/adb/modules/coloros_cts_redirect";
constexpr char kPackage[] = "com.coloros.colordirectservice";
constexpr char kContext[] = "u:r:cts_redirect:s0";
constexpr char kMemfdName[] = "cts_redirect_hook";
volatile sig_atomic_t running = 1;
void stop(int) { running = 0; }

std::string read(const std::string& path, size_t limit = 16384) {
    std::ifstream input(path, std::ios::binary);
    std::string value(limit, '\0');
    input.read(value.data(), static_cast<std::streamsize>(limit));
    value.resize(static_cast<size_t>(input.gcount()));
    return value;
}
bool trusted(const std::string& path, bool directory = false) {
    struct stat st {};
    return lstat(path.c_str(), &st) == 0 && st.st_uid == 0 &&
           (st.st_mode & 0022) == 0 &&
           (directory ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode));
}
void log(const std::string& value) {
    struct stat st {};
    if (fstat(STDERR_FILENO, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 2 * 1024 * 1024)
        ftruncate(STDERR_FILENO, 0);
    std::fprintf(stderr, "cts-daemon [%lld] %s\n",
                 static_cast<long long>(std::chrono::system_clock::to_time_t(
                     std::chrono::system_clock::now())), value.c_str());
    std::fflush(stderr);
}
std::string startTime(pid_t pid) {
    // Field 2 is parenthesized and may contain spaces or ')'.
    const std::string stat = read("/proc/" + std::to_string(pid) + "/stat", 4096);
    const auto end = stat.rfind(')');
    if (end == std::string::npos) return {};
    std::istringstream fields(stat.substr(end + 1));
    std::string field;
    for (int i = 3; i <= 22; ++i) if (!(fields >> field)) return {};
    return field;
}
bool isTarget(pid_t pid, uid_t uid, const std::string& birth = {}) {
    const std::string proc = "/proc/" + std::to_string(pid);
    struct stat st {};
    if (stat(proc.c_str(), &st) != 0 || st.st_uid != uid) return false;
    std::string cmdline = read(proc + "/cmdline", 512);
    cmdline.resize(cmdline.find('\0') == std::string::npos ? cmdline.size() : cmdline.find('\0'));
    return cmdline == kPackage && (birth.empty() || startTime(pid) == birth);
}
bool mapped(pid_t pid) {
    const std::string maps = read("/proc/" + std::to_string(pid) + "/maps", 8 * 1024 * 1024);
    return maps.find("/memfd:" + std::string(kMemfdName)) != std::string::npos ||
           maps.find("/libcts_hook.so") != std::string::npos;
}
void status(const std::string& base, pid_t pid, const std::string& state) {
    std::ofstream output(base + "/state/last-injection", std::ios::trunc);
    output << "pid=" << pid << "\nstate=" << state << "\n";
}
int inject(const std::string& base, pid_t pid, uid_t uid, const std::string& birth) {
    const std::string injector = base + "/bin/AndKittyInjector";
    const std::string library = base + "/lib/libcts_hook.so";
    if (!trusted(injector) || !trusted(library) || !isTarget(pid, uid, birth)) return 2;
    const pid_t child = fork();
    if (child < 0) return 2;
    if (child == 0) {
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        const std::string number = std::to_string(pid);
        if (!isTarget(pid, uid, birth)) _exit(2);
        execl(injector.c_str(), injector.c_str(), "--pid", number.c_str(),
              "--libs", library.c_str(), "--memfd", "--memfd-name", kMemfdName,
              "--timeout", "5000", static_cast<char*>(nullptr));
        _exit(127);
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    int result = 0;
    while (running && std::chrono::steady_clock::now() < deadline) {
        const pid_t waited = waitpid(child, &result, WNOHANG);
        if (waited == child) return WIFEXITED(result) ? WEXITSTATUS(result) : 128;
        if (waited < 0) return 2;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    kill(child, SIGKILL);
    waitpid(child, &result, 0);
    log("injector-timeout pid=" + std::to_string(pid));
    return 124;
}
struct Attempt {
    std::string birth;
    int tries = 0;
    bool done = false;
    std::chrono::steady_clock::time_point next {};
};
}

int main(int argc, char** argv) {
    const std::string base(kModule);
    bool once = false;
    if ((argc != 3 && argc != 4) || std::string(argv[1]) != "--module-dir" || argv[2] != base ||
        (argc == 4 && !(once = std::string(argv[3]) == "--once"))) {
        log("invalid arguments"); return 2;
    }
    std::string context = read("/proc/self/attr/current", 128);
    while (!context.empty() && (context.back() == '\0' || context.back() == '\n')) context.pop_back();
    if (geteuid() != 0 || context != kContext) {
        log("refusing startup outside root/custom domain; context=" + context); return 2;
    }
    for (const std::string& directory : {base, base + "/bin", base + "/lib", base + "/state"}) {
        if (!trusted(directory, true)) { log("untrusted directory: " + directory); return 2; }
    }
    const int logfd = open((base + "/state/daemon.log").c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC | O_NOFOLLOW, 0600);
    struct stat logstat {};
    if (logfd < 0 || fstat(logfd, &logstat) != 0 || logstat.st_uid != 0 ||
        !S_ISREG(logstat.st_mode) || (logstat.st_mode & 0022) != 0) {
        log("untrusted or inaccessible daemon.log"); return 2;
    }
    if (dup2(logfd, STDOUT_FILENO) < 0 || dup2(logfd, STDERR_FILENO) < 0) return 2;
    close(logfd);
    if (!trusted(base + "/state/target-uid")) { log("missing trusted target-uid"); return 2; }
    const std::string uidText = read(base + "/state/target-uid", 32);
    char* end = nullptr;
    const unsigned long parsedUid = std::strtoul(uidText.c_str(), &end, 10);
    if (parsedUid < 10000 || parsedUid > 19999 || (end && *end != '\0' && *end != '\n')) {
        log("invalid primary-user target UID"); return 2;
    }
    const uid_t targetUid = static_cast<uid_t>(parsedUid);
    const int lock = open((base + "/state/daemon.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB) != 0) { log("another daemon is running or lock denied"); return 2; }
    ftruncate(lock, 0);
    const std::string pidText = std::to_string(getpid()) + "\n";
    write(lock, pidText.data(), pidText.size());
    signal(SIGTERM, stop);
    signal(SIGINT, stop);
    const int listener = start_server(targetUid);
    if (listener < 0) { log("cannot start authenticated contextual-search bridge"); return 2; }
    log("ready context=" + context + " target=" + kPackage + " uid=" + std::to_string(targetUid));
    std::map<pid_t, Attempt> attempts;
    do {
        // ColorOS 16 uses cgroup v2 with per-UID pid_* children. Enumerate only
        // that UID, avoiding /proc scans and access checks on unrelated tasks.
        const std::string uidGroup = "/sys/fs/cgroup/apps/uid_" + std::to_string(targetUid);
        DIR* directory = opendir(uidGroup.c_str());
        while (running && directory) {
            const dirent* entry = readdir(directory);
            if (!entry) break;
            const std::string groupName(entry->d_name);
            if (!groupName.starts_with("pid_")) continue;
            const std::string name = groupName.substr(4);
            if (name.empty() || !std::all_of(name.begin(), name.end(), [](unsigned char c) { return std::isdigit(c); })) continue;
            const pid_t pid = static_cast<pid_t>(std::strtol(name.c_str(), nullptr, 10));
            if (!isTarget(pid, targetUid)) continue;
            const std::string birth = startTime(pid);
            if (birth.empty()) continue;
            Attempt& attempt = attempts[pid];
            if (attempt.birth != birth) attempt = Attempt{birth};
            if (attempt.done || attempt.tries >= 2 || std::chrono::steady_clock::now() < attempt.next) continue;
            if (mapped(pid)) {
                log("already-mapped pid=" + name + "; hook readiness must be checked separately");
                attempt.done = true;
                continue;
            }
            ++attempt.tries;
            log("injecting pid=" + name + " attempt=" + std::to_string(attempt.tries));
            const int result = inject(base, pid, targetUid, birth);
            const bool loaded = result == 0 && isTarget(pid, targetUid, birth) && mapped(pid);
            attempt.done = loaded;
            attempt.next = std::chrono::steady_clock::now() + std::chrono::seconds(15);
            const std::string state = loaded ? "library-loaded" : "failed-exit-" + std::to_string(result);
            log(state + " pid=" + name + "; Java hook readiness is reported by CTSRedirect logcat");
            status(base, pid, state);
        }
        if (directory) closedir(directory);
        for (auto it = attempts.begin(); it != attempts.end();) {
            if (startTime(it->first) != it->second.birth) it = attempts.erase(it); else ++it;
        }
        if (!once) {
            pollfd pending {listener, POLLIN, 0};
            if (poll(&pending, 1, 250) > 0 && (pending.revents & POLLIN)) serve_once(listener);
        }
    } while (running && !once);
    log("stopped");
    close(listener);
    close(lock);
    return 0;
}
