#include <android/log.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <chrono>
#include <cstdio>
#include <cerrno>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <string>

bool trigger_contextual_search();
namespace {
constexpr char kSocket[] = "cts_redirect";
constexpr char kPackage[] = "com.coloros.colordirectservice";
uid_t permitted_uid = static_cast<uid_t>(-1);
auto last_trigger = std::chrono::steady_clock::time_point::min();
bool exact_process(pid_t pid) {
    std::ifstream stream("/proc/" + std::to_string(pid) + "/cmdline", std::ios::binary);
    std::string cmdline;
    std::getline(stream, cmdline, '\0');
    return cmdline == kPackage;
}
}

int start_server(uid_t uid) {
    permitted_uid = uid;
    auto error = [](const char* step) { std::fprintf(stderr, "cts socket %s: %s\n", step, std::strerror(errno)); return -1; };
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0) return error("create");
    sockaddr_un address {};
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path + 1, kSocket, sizeof(kSocket) - 1);
    // Abstract UNIX address: no filesystem labels, stale files or /dev writes.
    const socklen_t length = offsetof(sockaddr_un, sun_path) + sizeof(kSocket);
    if (bind(fd, reinterpret_cast<sockaddr*>(&address), length) != 0) { const int saved = errno; close(fd); errno = saved; return error("bind"); }
    if (listen(fd, 4) != 0) {
        const int saved = errno; close(fd); errno = saved; return error("listen");
    }
    return fd;
}

void serve_once(int listener) {
    const int client = accept4(listener, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
    if (client < 0) return;
    ucred credentials {};
    socklen_t size = sizeof(credentials);
    char result = '0';
    if (getsockopt(client, SOL_SOCKET, SO_PEERCRED, &credentials, &size) == 0 &&
        credentials.uid == permitted_uid && exact_process(credentials.pid)) {
        pollfd event {client, POLLIN, 0};
        char request = 0;
        if (poll(&event, 1, 150) > 0 && recv(client, &request, 1, 0) == 1 && request == 'P') {
            result = '1'; // readiness handshake; preloading must never launch UI
        } else if (request == 'C') {
            const auto now = std::chrono::steady_clock::now();
            if (last_trigger != std::chrono::steady_clock::time_point::min() &&
                now - last_trigger < std::chrono::milliseconds(500)) {
                result = '1'; // debounce the same gesture's duplicate Binder call
            } else if (trigger_contextual_search()) {
                last_trigger = now;
                result = '1';
            }
        }
    } else {
        __android_log_print(ANDROID_LOG_WARN, "CTSRedirect", "rejected socket peer uid=%u pid=%d", credentials.uid, credentials.pid);
    }
    send(client, &result, 1, MSG_NOSIGNAL);
    close(client);
}
