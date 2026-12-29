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

#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

// Host network backend: moves raw Ethernet frames between the emulated WiFi chip and the outside world.
// send() is called from the emulation thread; backends may produce frames from their own threads via
// queueRx(), and the emulation thread collects them with receive().
class NetBackend {
public:
    virtual ~NetBackend() {}

    virtual bool start() = 0; // Open the host side; returns false on failure
    virtual void send(const uint8_t *data, size_t size) = 0; // Guest to network

    bool receive(std::vector<uint8_t> &frame); // Network to guest (emulation thread)

protected:
    void queueRx(const uint8_t *data, size_t size); // Called by backend threads

private:
    std::mutex rxMutex;
    std::deque<std::vector<uint8_t>> rxQueue;
};

enum NetBackendType {
    NET_NONE,
    NET_SLIRP,
    NET_TAP
};

NetBackend *createNetBackend(int type, const std::string &arg);
NetBackend *createSlirpBackend(); // net_slirp.cpp, null if built without USE_SLIRP
NetBackend *createTapBackend(const std::string &name); // net_tap.cpp, null if unsupported
