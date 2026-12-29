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

#include "wpa2.h"
#include <cstring>
#include <random>

namespace Wpa2 {

// ---------------------------------------------------------------- SHA-1 and HMAC

static uint32_t RotateLeft(uint32_t Value, int Bits) {
    return (Value << Bits) | (Value >> (32 - Bits));
}

std::vector<uint8_t> Sha1(const std::vector<uint8_t> &Data) {
    uint32_t State[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };

    // Pad the message to a multiple of 64 bytes with the bit length at the end
    std::vector<uint8_t> Message = Data;
    Message.push_back(0x80);
    while (Message.size() % 64 != 56) Message.push_back(0);
    uint64_t BitLength = (uint64_t)Data.size() * 8;
    for (int Shift = 56; Shift >= 0; Shift -= 8) Message.push_back(BitLength >> Shift);

    for (size_t Offset = 0; Offset < Message.size(); Offset += 64) {
        uint32_t Words[80];
        for (int Index = 0; Index < 16; Index++)
            Words[Index] = (Message[Offset + Index * 4] << 24) | (Message[Offset + Index * 4 + 1] << 16) |
                           (Message[Offset + Index * 4 + 2] << 8) | Message[Offset + Index * 4 + 3];
        for (int Index = 16; Index < 80; Index++)
            Words[Index] = RotateLeft(Words[Index - 3] ^ Words[Index - 8] ^ Words[Index - 14] ^ Words[Index - 16], 1);

        uint32_t A = State[0], B = State[1], C = State[2], D = State[3], E = State[4];
        for (int Index = 0; Index < 80; Index++) {
            uint32_t Function, Constant;
            if (Index < 20) { Function = (B & C) | (~B & D); Constant = 0x5A827999; }
            else if (Index < 40) { Function = B ^ C ^ D; Constant = 0x6ED9EBA1; }
            else if (Index < 60) { Function = (B & C) | (B & D) | (C & D); Constant = 0x8F1BBCDC; }
            else { Function = B ^ C ^ D; Constant = 0xCA62C1D6; }
            uint32_t Temporary = RotateLeft(A, 5) + Function + E + Constant + Words[Index];
            E = D; D = C; C = RotateLeft(B, 30); B = A; A = Temporary;
        }
        State[0] += A; State[1] += B; State[2] += C; State[3] += D; State[4] += E;
    }

    std::vector<uint8_t> Digest;
    for (int Index = 0; Index < 5; Index++)
        for (int Shift = 24; Shift >= 0; Shift -= 8) Digest.push_back(State[Index] >> Shift);
    return Digest;
}

std::vector<uint8_t> HmacSha1(const std::vector<uint8_t> &Key, const std::vector<uint8_t> &Data) {
    std::vector<uint8_t> BlockKey = Key.size() > 64 ? Sha1(Key) : Key;
    BlockKey.resize(64, 0);

    std::vector<uint8_t> Inner(64), Outer(64);
    for (int Index = 0; Index < 64; Index++) {
        Inner[Index] = BlockKey[Index] ^ 0x36;
        Outer[Index] = BlockKey[Index] ^ 0x5C;
    }
    Inner.insert(Inner.end(), Data.begin(), Data.end());
    std::vector<uint8_t> InnerDigest = Sha1(Inner);
    Outer.insert(Outer.end(), InnerDigest.begin(), InnerDigest.end());
    return Sha1(Outer);
}

std::vector<uint8_t> Pbkdf2HmacSha1(const std::string &Passphrase, const std::string &Salt, int Iterations, size_t OutputLength) {
    std::vector<uint8_t> Key(Passphrase.begin(), Passphrase.end());
    std::vector<uint8_t> Output;
    for (uint32_t BlockIndex = 1; Output.size() < OutputLength; BlockIndex++) {
        std::vector<uint8_t> Input(Salt.begin(), Salt.end());
        for (int Shift = 24; Shift >= 0; Shift -= 8) Input.push_back(BlockIndex >> Shift);
        std::vector<uint8_t> Current = HmacSha1(Key, Input);
        std::vector<uint8_t> Accumulated = Current;
        for (int Iteration = 1; Iteration < Iterations; Iteration++) {
            Current = HmacSha1(Key, Current);
            for (size_t Index = 0; Index < Accumulated.size(); Index++) Accumulated[Index] ^= Current[Index];
        }
        Output.insert(Output.end(), Accumulated.begin(), Accumulated.end());
    }
    Output.resize(OutputLength);
    return Output;
}

std::vector<uint8_t> PseudoRandomFunction(const std::vector<uint8_t> &Key, const std::string &Label, const std::vector<uint8_t> &Data, size_t OutputLength) {
    std::vector<uint8_t> Output;
    for (int Counter = 0; Output.size() < OutputLength; Counter++) {
        std::vector<uint8_t> Input(Label.begin(), Label.end());
        Input.push_back(0);
        Input.insert(Input.end(), Data.begin(), Data.end());
        Input.push_back(Counter);
        std::vector<uint8_t> Block = HmacSha1(Key, Input);
        Output.insert(Output.end(), Block.begin(), Block.end());
    }
    Output.resize(OutputLength);
    return Output;
}

// ---------------------------------------------------------------- AES-128 (encryption only) and key wrap

static uint8_t SubstitutionBox[256];
static bool SubstitutionBoxReady = false;

static uint8_t MultiplyByTwo(uint8_t Value) {
    return (Value << 1) ^ ((Value & 0x80) ? 0x1B : 0);
}

static void BuildSubstitutionBox() {
    // Generate the AES S-box from its definition (multiplicative inverse followed by an affine transform)
    uint8_t Power = 1, Inverse = 1;
    do {
        Power = Power ^ MultiplyByTwo(Power); // Multiply by 3
        Inverse ^= Inverse << 1; // Divide by 3
        Inverse ^= Inverse << 2;
        Inverse ^= Inverse << 4;
        if (Inverse & 0x80) Inverse ^= 0x09;
        uint8_t Transformed = Inverse ^ ((Inverse << 1) | (Inverse >> 7)) ^ ((Inverse << 2) | (Inverse >> 6)) ^
                              ((Inverse << 3) | (Inverse >> 5)) ^ ((Inverse << 4) | (Inverse >> 4));
        SubstitutionBox[Power] = Transformed ^ 0x63;
    } while (Power != 1);
    SubstitutionBox[0] = 0x63;
    SubstitutionBoxReady = true;
}

std::vector<uint8_t> AesEncryptBlock(const std::vector<uint8_t> &Key, const std::vector<uint8_t> &Block) {
    if (!SubstitutionBoxReady) BuildSubstitutionBox();

    // Expand the 128-bit key into 11 round keys
    uint8_t RoundKeys[176];
    memcpy(RoundKeys, Key.data(), 16);
    uint8_t RoundConstant = 1;
    for (int Index = 16; Index < 176; Index += 4) {
        uint8_t Word[4] = { RoundKeys[Index - 4], RoundKeys[Index - 3], RoundKeys[Index - 2], RoundKeys[Index - 1] };
        if (Index % 16 == 0) {
            uint8_t First = Word[0];
            Word[0] = SubstitutionBox[Word[1]] ^ RoundConstant;
            Word[1] = SubstitutionBox[Word[2]];
            Word[2] = SubstitutionBox[Word[3]];
            Word[3] = SubstitutionBox[First];
            RoundConstant = MultiplyByTwo(RoundConstant);
        }
        for (int Byte = 0; Byte < 4; Byte++) RoundKeys[Index + Byte] = RoundKeys[Index - 16 + Byte] ^ Word[Byte];
    }

    uint8_t State[16];
    for (int Index = 0; Index < 16; Index++) State[Index] = Block[Index] ^ RoundKeys[Index];
    for (int Round = 1; Round <= 10; Round++) {
        // SubBytes and ShiftRows
        uint8_t Shifted[16];
        for (int Column = 0; Column < 4; Column++)
            for (int Row = 0; Row < 4; Row++)
                Shifted[Column * 4 + Row] = SubstitutionBox[State[((Column + Row) % 4) * 4 + Row]];

        // MixColumns (skipped in the last round) and AddRoundKey
        for (int Column = 0; Column < 4; Column++) {
            uint8_t *Bytes = &Shifted[Column * 4];
            uint8_t Output[4];
            if (Round < 10) {
                Output[0] = MultiplyByTwo(Bytes[0]) ^ (MultiplyByTwo(Bytes[1]) ^ Bytes[1]) ^ Bytes[2] ^ Bytes[3];
                Output[1] = Bytes[0] ^ MultiplyByTwo(Bytes[1]) ^ (MultiplyByTwo(Bytes[2]) ^ Bytes[2]) ^ Bytes[3];
                Output[2] = Bytes[0] ^ Bytes[1] ^ MultiplyByTwo(Bytes[2]) ^ (MultiplyByTwo(Bytes[3]) ^ Bytes[3]);
                Output[3] = (MultiplyByTwo(Bytes[0]) ^ Bytes[0]) ^ Bytes[1] ^ Bytes[2] ^ MultiplyByTwo(Bytes[3]);
            }
            else {
                memcpy(Output, Bytes, 4);
            }
            for (int Row = 0; Row < 4; Row++) State[Column * 4 + Row] = Output[Row] ^ RoundKeys[Round * 16 + Column * 4 + Row];
        }
    }
    return std::vector<uint8_t>(State, State + 16);
}

std::vector<uint8_t> AesKeyWrap(const std::vector<uint8_t> &KeyEncryptionKey, const std::vector<uint8_t> &PlainText) {
    // RFC 3394: the plain text must be a multiple of 8 bytes
    size_t BlockCount = PlainText.size() / 8;
    std::vector<uint8_t> Integrity(8, 0xA6);
    std::vector<std::vector<uint8_t>> Blocks;
    for (size_t Index = 0; Index < BlockCount; Index++)
        Blocks.push_back(std::vector<uint8_t>(PlainText.begin() + Index * 8, PlainText.begin() + Index * 8 + 8));

    for (int Round = 0; Round < 6; Round++) {
        for (size_t Index = 0; Index < BlockCount; Index++) {
            std::vector<uint8_t> Input = Integrity;
            Input.insert(Input.end(), Blocks[Index].begin(), Blocks[Index].end());
            std::vector<uint8_t> Encrypted = AesEncryptBlock(KeyEncryptionKey, Input);
            uint64_t Step = (uint64_t)BlockCount * Round + Index + 1;
            for (int Byte = 0; Byte < 8; Byte++) Integrity[Byte] = Encrypted[Byte] ^ (uint8_t)(Step >> (56 - Byte * 8));
            Blocks[Index].assign(Encrypted.begin() + 8, Encrypted.end());
        }
    }

    std::vector<uint8_t> Output = Integrity;
    for (size_t Index = 0; Index < BlockCount; Index++) Output.insert(Output.end(), Blocks[Index].begin(), Blocks[Index].end());
    return Output;
}

const std::vector<uint8_t> &RsnInformationElement() {
    static const std::vector<uint8_t> Element = {
        0x30, 0x14,                   // Element ID and length
        0x01, 0x00,                   // Version 1
        0x00, 0x0F, 0xAC, 0x04,       // Group cipher: CCMP
        0x01, 0x00, 0x00, 0x0F, 0xAC, 0x04, // One pairwise cipher: CCMP
        0x01, 0x00, 0x00, 0x0F, 0xAC, 0x02, // One authentication suite: PSK
        0x00, 0x00                    // No capabilities
    };
    return Element;
}

} // namespace Wpa2

// ---------------------------------------------------------------- 4-way handshake

static const size_t KeyFrameHeaderSize = 99; // EAPOL header (4 bytes) plus the key descriptor up to the key data
static const size_t MicOffset = 81;
static const uint16_t KeyInformationMessage1 = 0x008A;
static const uint16_t KeyInformationMessage2 = 0x010A;
static const uint16_t KeyInformationMessage3 = 0x13CA;
static const uint16_t KeyInformationMessage4 = 0x030A;

static std::vector<uint8_t> RandomBytes(size_t Count) {
    static std::random_device Device;
    std::vector<uint8_t> Bytes(Count);
    for (size_t Index = 0; Index < Count; Index++) Bytes[Index] = Device();
    return Bytes;
}

std::vector<uint8_t> Wpa2Authenticator::Start(const std::string &Ssid, const std::string &Passphrase, const uint8_t *AccessPointAddress, const uint8_t *StationAddress) {
    memcpy(AccessPointMac, AccessPointAddress, 6);
    memcpy(StationMac, StationAddress, 6);
    PairwiseMasterKey = Wpa2::Pbkdf2HmacSha1(Passphrase, Ssid, 4096, 32);
    PairwiseTransientKey.clear();
    AuthenticatorNonce = RandomBytes(32);
    GroupTemporalKey = RandomBytes(16);
    ReplayCounter = 1;
    State = 1;
    Complete = false;
    return BuildKeyFrame(KeyInformationMessage1, std::vector<uint8_t>(), false);
}

std::vector<uint8_t> Wpa2Authenticator::BuildKeyFrame(uint16_t KeyInformation, const std::vector<uint8_t> &KeyData, bool WithMic) {
    std::vector<uint8_t> Frame(KeyFrameHeaderSize, 0);
    Frame[0] = 0x02; // EAPOL version 2 (802.1X-2004)
    Frame[1] = 0x03; // Packet type: EAPOL-Key
    uint16_t BodyLength = KeyFrameHeaderSize - 4 + KeyData.size();
    Frame[2] = BodyLength >> 8; Frame[3] = BodyLength;
    Frame[4] = 0x02; // Descriptor type: RSN
    Frame[5] = KeyInformation >> 8; Frame[6] = KeyInformation;
    Frame[7] = 0; Frame[8] = 16; // Key length: CCMP
    for (int Index = 0; Index < 8; Index++) Frame[9 + Index] = ReplayCounter >> (56 - Index * 8);
    memcpy(&Frame[17], AuthenticatorNonce.data(), 32);
    Frame[97] = KeyData.size() >> 8; Frame[98] = KeyData.size();
    Frame.insert(Frame.end(), KeyData.begin(), KeyData.end());

    if (WithMic) {
        // The MIC covers the whole frame with the MIC field zeroed; it's the first 16 bytes of an HMAC-SHA1
        std::vector<uint8_t> KeyConfirmationKey(PairwiseTransientKey.begin(), PairwiseTransientKey.begin() + 16);
        std::vector<uint8_t> Digest = Wpa2::HmacSha1(KeyConfirmationKey, Frame);
        memcpy(&Frame[MicOffset], Digest.data(), 16);
    }
    return Frame;
}

bool Wpa2Authenticator::VerifyMic(const uint8_t *Frame, size_t Size) const {
    if (PairwiseTransientKey.size() < 16 || Size < KeyFrameHeaderSize) return false;
    std::vector<uint8_t> Copy(Frame, Frame + Size);
    memset(&Copy[MicOffset], 0, 16);
    std::vector<uint8_t> KeyConfirmationKey(PairwiseTransientKey.begin(), PairwiseTransientKey.begin() + 16);
    std::vector<uint8_t> Digest = Wpa2::HmacSha1(KeyConfirmationKey, Copy);
    return memcmp(Digest.data(), Frame + MicOffset, 16) == 0;
}

bool Wpa2Authenticator::HandleFrame(const uint8_t *Frame, size_t Size, std::vector<uint8_t> &Reply) {
    // Only EAPOL-Key frames with an RSN descriptor are of interest
    if (State == 0 || Size < KeyFrameHeaderSize || Frame[1] != 0x03 || Frame[4] != 0x02) return false;
    uint16_t KeyInformation = (Frame[5] << 8) | Frame[6];

    if (State == 1 && KeyInformation == KeyInformationMessage2) {
        // Derive the PTK from both nonces and both addresses (ordered smaller first), then check the MIC
        std::vector<uint8_t> StationNonce(Frame + 17, Frame + 49);
        std::vector<uint8_t> Data;
        bool StationAddressFirst = memcmp(StationMac, AccessPointMac, 6) < 0;
        Data.insert(Data.end(), StationAddressFirst ? StationMac : AccessPointMac, (StationAddressFirst ? StationMac : AccessPointMac) + 6);
        Data.insert(Data.end(), StationAddressFirst ? AccessPointMac : StationMac, (StationAddressFirst ? AccessPointMac : StationMac) + 6);
        bool StationNonceFirst = memcmp(StationNonce.data(), AuthenticatorNonce.data(), 32) < 0;
        Data.insert(Data.end(), StationNonceFirst ? StationNonce.begin() : AuthenticatorNonce.begin(), StationNonceFirst ? StationNonce.end() : AuthenticatorNonce.end());
        Data.insert(Data.end(), StationNonceFirst ? AuthenticatorNonce.begin() : StationNonce.begin(), StationNonceFirst ? AuthenticatorNonce.end() : StationNonce.end());
        PairwiseTransientKey = Wpa2::PseudoRandomFunction(PairwiseMasterKey, "Pairwise key expansion", Data, 48);
        if (!VerifyMic(Frame, Size)) return false; // Wrong passphrase, or a damaged frame

        // Message 3 carries the RSN information element and the group key, encrypted with the key encryption key
        std::vector<uint8_t> KeyData = Wpa2::RsnInformationElement();
        KeyData.insert(KeyData.end(), { 0xDD, 0x16, 0x00, 0x0F, 0xAC, 0x01, 0x01, 0x00 });
        KeyData.insert(KeyData.end(), GroupTemporalKey.begin(), GroupTemporalKey.end());
        KeyData.push_back(0xDD); // Padding to a multiple of 8 bytes
        while (KeyData.size() % 8) KeyData.push_back(0x00);
        std::vector<uint8_t> KeyEncryptionKey(PairwiseTransientKey.begin() + 16, PairwiseTransientKey.begin() + 32);

        ReplayCounter++;
        Reply = BuildKeyFrame(KeyInformationMessage3, Wpa2::AesKeyWrap(KeyEncryptionKey, KeyData), true);
        State = 2;
        return true;
    }

    if (State == 2 && KeyInformation == KeyInformationMessage4) {
        if (!VerifyMic(Frame, Size)) return false;
        Complete = true;
        State = 0;
    }
    return false;
}
