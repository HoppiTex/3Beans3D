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

#include "net_backend.h"
#include "../defines.h"

#define MAX_RX_QUEUE 512

bool NetBackend::receive(std::vector<uint8_t> &frame) {
    // Pop the oldest frame received from the network, if any
    std::lock_guard<std::mutex> guard(rxMutex);
    if (rxQueue.empty()) return false;
    frame.swap(rxQueue.front());
    rxQueue.pop_front();
    return true;
}

void NetBackend::queueRx(const uint8_t *data, size_t size) {
    // Queue a frame for the guest, dropping it if the guest isn't keeping up
    std::lock_guard<std::mutex> guard(rxMutex);
    if (rxQueue.size() >= MAX_RX_QUEUE) return;
    rxQueue.push_back(std::vector<uint8_t>(data, data + size));
}

NetBackend *createNetBackend(int type, const std::string &arg) {
    // Create a backend of the requested type, or null if unavailable
    switch (type) {
        case NET_SLIRP: return createSlirpBackend();
        case NET_TAP: return createTapBackend(arg);
        default: return nullptr;
    }
}
