/*
    Copyright 2023-2026 Hydr8gon

    This file is part of 3Beans.

    3Beans is free software: you can redistribute it and/or modify it
    under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    3Beans is distributed in the hope that it will be useful, but
    WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
    General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with 3Beans. If not, see <https://www.gnu.org/licenses/>.
*/

// TAP backend (Linux): bridges the guest onto a host TAP device. The device must already exist and be
// configured by the user, e.g.:
//   sudo ip tuntap add dev 3beans0 mode tap user $USER
//   sudo ip addr add 10.0.3.1/24 dev 3beans0 && sudo ip link set 3beans0 up
// plus IP forwarding/masquerading and a DHCP server (e.g. dnsmasq) on that interface.

#include <atomic>
#include <thread>
#include "net_backend.h"
#include "../defines.h"

#ifdef __linux__
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/if.h>
#include <linux/if_tun.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

class TapBackend: public NetBackend {
public:
    TapBackend(const std::string &name): name(name) {}
    ~TapBackend();

    bool start();
    void send(const uint8_t *data, size_t size);

private:
    std::string name;
    int fd = -1;
    std::atomic<bool> running{false};
    std::thread thread;

    void run();
};

TapBackend::~TapBackend() {
    // Stop the reader thread and close the device
    running = false;
    if (thread.joinable()) thread.join();
    if (fd >= 0) close(fd);
}

bool TapBackend::start() {
    // Attach to an existing TAP device by name
    if ((fd = open("/dev/net/tun", O_RDWR)) < 0) {
        LOG_CRIT("TAP: failed to open /dev/net/tun: %s\n", strerror(errno));
        return false;
    }
    struct ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));
    ifr.ifr_flags = IFF_TAP | IFF_NO_PI;
    strncpy(ifr.ifr_name, name.c_str(), IFNAMSIZ - 1);
    if (ioctl(fd, TUNSETIFF, &ifr) < 0) {
        LOG_CRIT("TAP: failed to attach to '%s': %s\n", name.c_str(), strerror(errno));
        close(fd);
        fd = -1;
        return false;
    }

    // Start reading frames from the host
    running = true;
    thread = std::thread(&TapBackend::run, this);
    return true;
}

void TapBackend::send(const uint8_t *data, size_t size) {
    // Write a guest frame to the TAP device
    if (fd >= 0 && write(fd, data, size) < 0)
        LOG_WARN("TAP: write failed: %s\n", strerror(errno));
}

void TapBackend::run() {
    // Read frames from the TAP device until stopped
    uint8_t buf[2048];
    while (running) {
        struct pollfd pfd = { fd, POLLIN, 0 };
        if (poll(&pfd, 1, 100) <= 0 || !(pfd.revents & POLLIN)) continue;
        ssize_t size = read(fd, buf, sizeof(buf));
        if (size > 0) queueRx(buf, size);
    }
}

NetBackend *createTapBackend(const std::string &name) {
    return new TapBackend(name);
}
#else
NetBackend *createTapBackend(const std::string &name) {
    LOG_CRIT("TAP backend is only supported on Linux\n");
    return nullptr;
}
#endif
