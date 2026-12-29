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

// User-mode NAT backend using libslirp (the same library QEMU and melonDS use). No root or host setup
// needed: it provides DHCP, DNS and NAT for the guest. Build with `make SLIRP=1`.
// NOTE: written against the libslirp 4.x API from memory and not yet compiled against the real headers.

#include <atomic>
#include <cstring>
#include <thread>
#include "net_backend.h"
#include "../defines.h"

#if defined(USE_SLIRP) && !defined(WINDOWS)
#include <arpa/inet.h>
#include <chrono>
#include <libslirp.h>
#include <poll.h>

class SlirpBackend: public NetBackend {
public:
    ~SlirpBackend();

    bool start();
    void send(const uint8_t *data, size_t size);

private:
    struct Timer {
        SlirpTimerCb cb;
        void *opaque;
        int64_t expire; // ms, or -1 if unarmed
    };

    Slirp *slirp = nullptr;
    SlirpCb cb = {}; // libslirp keeps a pointer to this, so it must live as long as the stack
    std::mutex mutex;
    std::thread thread;
    std::atomic<bool> running{false};
    std::vector<struct pollfd> fds;
    std::vector<Timer*> timers;

    void run();
    void fireTimers();

    static int64_t nowMs();
    static ssize_t cbSendPacket(const void *buf, size_t len, void *opaque);
    static void cbGuestError(const char *msg, void *opaque);
    static int64_t cbClockGetNs(void *opaque);
    static void *cbTimerNew(SlirpTimerCb cb, void *cbOpaque, void *opaque);
    static void cbTimerFree(void *timer, void *opaque);
    static void cbTimerMod(void *timer, int64_t expire, void *opaque);
    static void cbRegisterPollFd(int fd, void *opaque) {}
    static void cbUnregisterPollFd(int fd, void *opaque) {}
    static void cbNotify(void *opaque) {}
    static int cbAddPoll(int fd, int events, void *opaque);
    static int cbGetREvents(int idx, void *opaque);
};

SlirpBackend::~SlirpBackend() {
    // Stop the poll thread and tear down the stack
    running = false;
    if (thread.joinable()) thread.join();
    if (slirp) slirp_cleanup(slirp);
    for (Timer *timer : timers) delete timer;
}

bool SlirpBackend::start() {
    // Describe a small private network: guest 10.0.2.15, gateway 10.0.2.2, DNS 10.0.2.3
    SlirpConfig cfg = {};
    cfg.version = 1;
    cfg.in_enabled = true;
    cfg.in6_enabled = false;
    cfg.vhostname = "3beans";
    inet_pton(AF_INET, "10.0.2.0", &cfg.vnetwork);
    inet_pton(AF_INET, "255.255.255.0", &cfg.vnetmask);
    inet_pton(AF_INET, "10.0.2.2", &cfg.vhost);
    inet_pton(AF_INET, "10.0.2.15", &cfg.vdhcp_start);
    inet_pton(AF_INET, "10.0.2.3", &cfg.vnameserver);

    memset(&cb, 0, sizeof(cb));
    cb.send_packet = cbSendPacket;
    cb.guest_error = cbGuestError;
    cb.clock_get_ns = cbClockGetNs;
    cb.timer_new = cbTimerNew;
    cb.timer_free = cbTimerFree;
    cb.timer_mod = cbTimerMod;
    cb.register_poll_fd = cbRegisterPollFd;
    cb.unregister_poll_fd = cbUnregisterPollFd;
    cb.notify = cbNotify;

    if (!(slirp = slirp_new(&cfg, &cb, this))) {
        LOG_CRIT("SLIRP: failed to create the network stack\n");
        return false;
    }
    running = true;
    thread = std::thread(&SlirpBackend::run, this);
    return true;
}

void SlirpBackend::send(const uint8_t *data, size_t size) {
    // Hand a guest frame to the stack
    std::lock_guard<std::mutex> guard(mutex);
    slirp_input(slirp, data, size);
}

void SlirpBackend::run() {
    // Service sockets and timers until stopped
    while (running) {
        uint32_t timeout = 10;
        {
            std::lock_guard<std::mutex> guard(mutex);
            fds.clear();
            slirp_pollfds_fill(slirp, &timeout, cbAddPoll, this);
        }
        int ret = poll(fds.data(), fds.size(), timeout > 10 ? 10 : timeout);
        {
            std::lock_guard<std::mutex> guard(mutex);
            slirp_pollfds_poll(slirp, ret < 0, cbGetREvents, this);
            fireTimers();
        }
    }
}

void SlirpBackend::fireTimers() {
    // Run any expired libslirp timers (mutex held)
    int64_t now = nowMs();
    for (size_t i = 0; i < timers.size(); i++) {
        Timer *timer = timers[i];
        if (timer->expire < 0 || timer->expire > now) continue;
        timer->expire = -1;
        timer->cb(timer->opaque);
    }
}

int64_t SlirpBackend::nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

ssize_t SlirpBackend::cbSendPacket(const void *buf, size_t len, void *opaque) {
    // Stack to guest; called with the mutex held, so only touch the RX queue
    ((SlirpBackend*)opaque)->queueRx((const uint8_t*)buf, len);
    return len;
}

void SlirpBackend::cbGuestError(const char *msg, void *opaque) {
    LOG_WARN("SLIRP guest error: %s\n", msg);
}

int64_t SlirpBackend::cbClockGetNs(void *opaque) {
    return nowMs() * 1000000;
}

void *SlirpBackend::cbTimerNew(SlirpTimerCb cb, void *cbOpaque, void *opaque) {
    SlirpBackend *self = (SlirpBackend*)opaque;
    Timer *timer = new Timer{ cb, cbOpaque, -1 };
    self->timers.push_back(timer);
    return timer;
}

void SlirpBackend::cbTimerFree(void *timer, void *opaque) {
    SlirpBackend *self = (SlirpBackend*)opaque;
    for (size_t i = 0; i < self->timers.size(); i++) {
        if (self->timers[i] != timer) continue;
        self->timers.erase(self->timers.begin() + i);
        break;
    }
    delete (Timer*)timer;
}

void SlirpBackend::cbTimerMod(void *timer, int64_t expire, void *opaque) {
    ((Timer*)timer)->expire = expire; // milliseconds
}

int SlirpBackend::cbAddPoll(int fd, int events, void *opaque) {
    // Translate libslirp poll flags to poll(2) flags
    SlirpBackend *self = (SlirpBackend*)opaque;
    struct pollfd pfd = { fd, 0, 0 };
    if (events & SLIRP_POLL_IN) pfd.events |= POLLIN;
    if (events & SLIRP_POLL_OUT) pfd.events |= POLLOUT;
    if (events & SLIRP_POLL_PRI) pfd.events |= POLLPRI;
    self->fds.push_back(pfd);
    return self->fds.size() - 1;
}

int SlirpBackend::cbGetREvents(int idx, void *opaque) {
    // Translate poll(2) results back to libslirp flags
    SlirpBackend *self = (SlirpBackend*)opaque;
    if (idx < 0 || idx >= (int)self->fds.size()) return 0;
    int rev = self->fds[idx].revents, out = 0;
    if (rev & POLLIN) out |= SLIRP_POLL_IN;
    if (rev & POLLOUT) out |= SLIRP_POLL_OUT;
    if (rev & POLLPRI) out |= SLIRP_POLL_PRI;
    if (rev & POLLERR) out |= SLIRP_POLL_ERR;
    if (rev & POLLHUP) out |= SLIRP_POLL_HUP;
    return out;
}

NetBackend *createSlirpBackend() {
    return new SlirpBackend();
}
#else
NetBackend *createSlirpBackend() {
    LOG_CRIT("3Beans was built without libslirp support (use make SLIRP=1)\n");
    return nullptr;
}
#endif
