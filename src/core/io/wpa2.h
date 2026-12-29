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

// WPA2-PSK (CCMP) authenticator for the virtual access point.
//
// NWM, the 3DS WiFi module, contains its own WPA supplicant, so a saved WPA2 connection needs an access point that
// completes the 4-way handshake. This implements the access point side: key derivation from the passphrase,
// message 1 and 3 generation, and verification of messages 2 and 4. The data frames themselves are not encrypted,
// because the emulated chip hands them to the host in plain form.
//
// New code in this file follows the 3Beans3D naming style: full words and PascalCase.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Wpa2 {
    // Cryptographic primitives (exposed so they can be tested against reference implementations)
    std::vector<uint8_t> Sha1(const std::vector<uint8_t> &Data);
    std::vector<uint8_t> HmacSha1(const std::vector<uint8_t> &Key, const std::vector<uint8_t> &Data);
    std::vector<uint8_t> Pbkdf2HmacSha1(const std::string &Passphrase, const std::string &Salt, int Iterations, size_t OutputLength);
    std::vector<uint8_t> PseudoRandomFunction(const std::vector<uint8_t> &Key, const std::string &Label, const std::vector<uint8_t> &Data, size_t OutputLength);
    std::vector<uint8_t> AesEncryptBlock(const std::vector<uint8_t> &Key, const std::vector<uint8_t> &Block);
    std::vector<uint8_t> AesKeyWrap(const std::vector<uint8_t> &KeyEncryptionKey, const std::vector<uint8_t> &PlainText);

    // The RSN information element advertised in beacons and repeated in message 3 (WPA2-PSK with CCMP)
    const std::vector<uint8_t> &RsnInformationElement();
}

class Wpa2Authenticator {
public:
    // Begin a handshake for a station that just associated; returns the EAPOL frame body of message 1
    std::vector<uint8_t> Start(const std::string &Ssid, const std::string &Passphrase, const uint8_t *AccessPointAddress, const uint8_t *StationAddress);

    // Process an EAPOL frame from the station; returns true and fills Reply if a message should be sent back
    bool HandleFrame(const uint8_t *Frame, size_t Size, std::vector<uint8_t> &Reply);

    bool IsComplete() const { return Complete; }

private:
    std::vector<uint8_t> PairwiseMasterKey;
    std::vector<uint8_t> PairwiseTransientKey;
    std::vector<uint8_t> AuthenticatorNonce;
    std::vector<uint8_t> GroupTemporalKey;
    uint8_t AccessPointMac[6] = {};
    uint8_t StationMac[6] = {};
    uint64_t ReplayCounter = 0;
    int State = 0; // 0 = idle, 1 = waiting for message 2, 2 = waiting for message 4
    bool Complete = false;

    std::vector<uint8_t> BuildKeyFrame(uint16_t KeyInformation, const std::vector<uint8_t> &KeyData, bool WithMic);
    bool VerifyMic(const uint8_t *Frame, size_t Size) const;
};
