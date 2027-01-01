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

#include <cstdlib>
#include <cstring>
#include "../core.h"
#include "net_backend.h"

#define NET_POLL_CYCLES 268112 // ~1ms at 268MHz
#define HTC_CREDIT_COUNT 0x20 // Send buffers offered to the host
#define HTC_CREDIT_SIZE 0x80 // Bytes per credit

// The unit tests run the chip without a core
#ifdef B3_WIFI_TEST
#define SCHEDULE_NET_POLL() do {} while (0)
#else
#define SCHEDULE_NET_POLL() core.schedule(WIFI_NET_POLL, NET_POLL_CYCLES)
#endif
#define WMI_SERVICE_CONTROL 0x100 // 3DS/DSi service IDs (Linux ath6kl uses 0x300..0x304)
#define WMI_SERVICE_DATA_BE 0x101

// Opt-in network log, independent of LOG_LEVEL: run with B3_NETLOG=1 to write 3beans-net.log
static FILE *netLogFile() {
    static FILE *file = getenv("B3_NETLOG") ? fopen("3beans-net.log", "w") : nullptr;
    return file;
}

#define NETLOG(...) do { \
    FILE *f_ = netLogFile(); \
    if (f_) { fprintf(f_, __VA_ARGS__); fflush(f_); } \
} while (0)

// Locally-administered BSSID for the virtual access point
const uint8_t Wifi::apBssid[6] = { 0x02, 0x33, 0x42, 0x65, 0x61, 0x6E };

// The MAC address the emulated chip reports in its ready event
const uint8_t Wifi::stationMac[6] = { 0x40, 0xD2, 0x8A, 0x12, 0x34, 0x56 };

const uint8_t Wifi::func0Reg0[] = {
    0x11, 0x00, 0x02, 0x02, 0x00, 0x00, 0x00, 0x82, // 0x00-0x07
    0x17, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, // 0x08-0x0F
    0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00 // 0x10-0x16
};

const uint8_t Wifi::func0Reg1[] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // 0x00-0x07
    0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, // 0x08-0x0F
    0x80, 0x00 // 0x10-0x11
};

const uint8_t Wifi::func0Cis0[] = {
    0x01, 0x03, 0xD9, 0x01, 0xFF, 0x20, 0x04, 0x71, // 0x00-0x07
    0x02, 0x00, 0x02, 0x21, 0x02, 0x0C, 0x00, 0x22, // 0x08-0x0F
    0x04, 0x00, 0x00, 0x08, 0x32, 0x1A, 0x05, 0x01, // 0x10-0x17
    0x01, 0x00, 0x02, 0x07, 0x1B, 0x08, 0xC1, 0x41, // 0x18-0x1F
    0x30, 0x30, 0xFF, 0xFF, 0x32, 0x00, 0x14, 0x00, // 0x20-0x27
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, // 0x28-0x2F
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, // 0x30-0x37
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, // 0x38-0x3F
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF // 0x40-0x44
};

const uint8_t Wifi::func0Cis1[] = {
    0x20, 0x04, 0x71, 0x02, 0x00, 0x02, 0x21, 0x02, // 0x00-0x07
    0x0C, 0x00, 0x22, 0x2A, 0x01, 0x01, 0x11, 0x00, // 0x08-0x0F
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // 0x10-0x17
    0x00, 0x08, 0x00, 0x00, 0xFF, 0x80, 0x00, 0x00, // 0x18-0x1F
    0x00, 0x00, 0x01, 0x0A, 0x00, 0x00, 0x00, 0x00, // 0x20-0x27
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, // 0x28-0x2F
    0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x80, 0x01, // 0x30-0x37
    0x06, 0x81, 0x01, 0x07, 0x82, 0x01, 0xDF, 0xFF, // 0x38-0x3F
    0x01, 0x00 // 0x40-0x41
};

static void logUnknown(const char *kind, uint32_t a, uint32_t b = 0) {
    static int budget = 200;
    if (budget-- > 0) NETLOG("%s 0x%X 0x%X\n", kind, a, b);
}

static void put16(std::vector<uint8_t> &v, uint16_t value) {
    v.push_back(value);
    v.push_back(value >> 8);
}

static void put32(std::vector<uint8_t> &v, uint32_t value) {
    put16(v, value);
    put16(v, value >> 16);
}

static void logHex(const char *tag, const std::vector<uint8_t> &v, int *budget = nullptr) {
    // Dump a buffer to the net log; frame dumps are limited to a budget to keep the log small
    FILE *f = netLogFile();
    if (!f || (budget && (*budget)-- <= 0)) return;
    fprintf(f, "%s (%d bytes):", tag, (int)v.size());
    for (size_t i = 0; i < v.size() && i < 64; i++)
        fprintf(f, " %02X", v[i]);
    fprintf(f, v.size() > 64 ? " ...\n" : "\n");
    fflush(f);
}

// Convert a frame from the guest (802.3 with optional LLC/SNAP, or an 802.11 ToDS data frame) to Ethernet II
static bool toEthernet(bool dot11, const uint8_t *d, size_t n, std::vector<uint8_t> &out) {
    out.clear();
    if (!dot11) {
        if (n < 14) return false;
        uint16_t typeLen = (d[12] << 8) | d[13];
        if (typeLen <= 1500 && n >= 22 && d[14] == 0xAA && d[15] == 0xAA && d[16] == 0x03) {
            // 802.3 with SNAP: keep the addresses, take the EtherType from the SNAP header
            out.assign(d, d + 12);
            out.push_back(d[20]);
            out.push_back(d[21]);
            out.insert(out.end(), d + 22, d + n);
        }
        else {
            // Already Ethernet II
            out.assign(d, d + n);
        }
        return true;
    }

    // 802.11 data frame heading to the AP: addr1 = BSSID, addr2 = source, addr3 = destination
    if (n < 32 || (d[0] & 0x0C) != 0x08 || (d[1] & 0x03) != 0x01) return false;
    size_t hdr = 24 + ((d[0] & 0x80) ? 2 : 0); // QoS data frames have 2 extra bytes
    if (n < hdr + 8) return false;
    out.insert(out.end(), d + 16, d + 22); // Destination
    out.insert(out.end(), d + 10, d + 16); // Source
    out.push_back(d[hdr + 6]);
    out.push_back(d[hdr + 7]);
    out.insert(out.end(), d + hdr + 8, d + n);
    return true;
}

// Convert an Ethernet II frame from the network to the format the guest expects
static bool fromEthernet(bool dot11, const uint8_t *e, size_t n, const uint8_t *bssid, std::vector<uint8_t> &out) {
    if (n < 14) return false;
    static const uint8_t snap[] = { 0xAA, 0xAA, 0x03, 0x00, 0x00, 0x00 };
    if (!dot11) {
        // 802.3 with LLC/SNAP: length covers the SNAP header and payload
        out.insert(out.end(), e, e + 12);
        uint16_t len = (n - 14) + 8;
        out.push_back(len >> 8);
        out.push_back(len);
    }
    else {
        // 802.11 data frame from the AP: addr1 = destination, addr2 = BSSID, addr3 = source
        out.push_back(0x08); // Data
        out.push_back(0x02); // From DS
        put16(out, 0); // Duration
        out.insert(out.end(), e, e + 6);
        out.insert(out.end(), bssid, bssid + 6);
        out.insert(out.end(), e + 6, e + 12);
        put16(out, 0); // Sequence
    }
    out.insert(out.end(), snap, snap + 6);
    out.push_back(e[12]);
    out.push_back(e[13]);
    out.insert(out.end(), e + 14, e + n);
    return true;
}

Wifi::~Wifi() {
    // Shut down the network backend
    delete net;
}

void Wifi::extInterrupt(int bit) {
    // Set an external interrupt request bit
    wifiIrqStatus |= BIT(bit);

    // Send an interrupt to the ARM11 if the new bit is unmasked
    if (~wifiIrqMask & BIT(bit))
        core.interrupts.sendInterrupt(ARM11, 0x40);
}

void Wifi::cardInterrupt(int bit) {
    // Set a card interrupt request bit
    wifiCardIrqStat |= BIT(bit);

    // Send an interrupt to the ARM11 if the new bit is unmasked
    if (~wifiCardIrqMask & BIT(bit))
        core.interrupts.sendInterrupt(ARM11, 0x40);
}

void Wifi::f0Interrupt(int bit) {
    // Set a function 0 interrupt request bit
    f0IntStat |= BIT(bit);

    // Send an interrupt to the card if the new bit is unmasked
    if (f0IntMask & BIT(bit))
        cardInterrupt(0);
}

void Wifi::f1Interrupt(int bit) {
    // Set a function 1 interrupt request bit
    f1IntStat |= BIT(bit);

    // Send an interrupt to function 0 if the new bit is unmasked
    if (f1IntMask & BIT(bit))
        f0Interrupt(1);
}

void Wifi::startWrite() {
    // Change to write state and trigger an initial DRQ
    cardStatus = (cardStatus & ~0x1E00) | (0x6 << 9);
    core.cdmas[CDMA0].setDrq(0x4);
    core.cdmas[CDMA1].setDrq(0x4);

    // Write a block right away if the FIFO is full, or trigger a FIFO empty interrupt
    if (wifiDataCtl & BIT(1)) { // 32-bit
        if ((dataFifo32.size() << 2) >= wifiData32Blklen)
            core.schedule(WIFI_WRITE_BLOCK, 1);
        else if (dataFifo32.empty() && (wifiData32Irq & BIT(12)))
            core.interrupts.sendInterrupt(ARM11, 0x40);
    }
    else { // 16-bit
        if ((dataFifo16.size() << 1) >= wifiData16Blklen)
            core.schedule(WIFI_WRITE_BLOCK, 1);
        else if (dataFifo16.empty())
            extInterrupt(25);
    }
}

uint32_t Wifi::popFifo() {
    // Handle 32-bit FIFO mode
    if (wifiDataCtl & BIT(1)) {
        // Pop a value from the 32-bit FIFO and check if empty
        if (dataFifo32.empty()) return 0;
        uint32_t value = dataFifo32.front();
        dataFifo32.pop();
        wifiData32Irq &= ~BIT(8); // Not full
        if (!dataFifo32.empty()) return value;

        // Trigger a 32-bit FIFO empty interrupt if enabled and finish a block
        wifiData32Irq &= ~BIT(9); // Empty
        if (wifiData32Irq & BIT(12))
            core.interrupts.sendInterrupt(ARM11, 0x40);
        curBlock--;
        return value;
    }

    // Pop two values from the 16-bit FIFO and check if empty
    if (dataFifo16.empty()) return 0;
    uint32_t value = dataFifo16.front();
    dataFifo16.pop();
    if (!dataFifo16.empty()) {
        value |= dataFifo16.front() << 16;
        dataFifo16.pop();
    }
    if (!dataFifo16.empty()) return value;

    // Trigger a 16-bit FIFO empty interrupt and finish a block
    extInterrupt(25);
    curBlock--;
    return value;
}

void Wifi::pushFifo(uint32_t value) {
    // Handle 32-bit FIFO mode
    if (wifiDataCtl & BIT(1)) {
        // Push a value to the 32-bit FIFO and check if full
        uint32_t size = (dataFifo32.size() << 2);
        if (size >= 0x200) return;
        dataFifo32.push(value);
        wifiData32Irq |= BIT(9); // Not empty
        if (size + 4 < wifiData32Blklen) return;

        // Trigger a 32-bit FIFO full interrupt if enabled and finish a block
        wifiData32Irq |= BIT(8);
        if (wifiData32Irq & BIT(11))
            core.interrupts.sendInterrupt(ARM11, 0x40);
        curBlock--;
        return;
    }

    // Push two values to the 16-bit FIFO and check if full
    uint32_t size = (dataFifo16.size() << 1);
    if (size >= 0x200) return;
    dataFifo16.push(value);
    dataFifo16.push(value >> 16);
    if (size + 4 < wifiData16Blklen) return;

    // Trigger a 16-bit FIFO full interrupt and finish a block
    extInterrupt(24);
    curBlock--;
}

void Wifi::pushResponse(uint32_t value) {
    // Push a value to the response registers, shifting old data over
    wifiResponse[3] = wifiResponse[2];
    wifiResponse[2] = wifiResponse[1];
    wifiResponse[1] = wifiResponse[0];
    wifiResponse[0] = value;
}

void Wifi::readBlock() {
    // Read a block of data from the selected WiFi function
    for (int i = 0; i < blockLen; i += 4) {
        uint32_t value = 0;
        for (int j = 0; j < 4 && i + j < blockLen; j++, curAddress += curInc)
            value |= ioRead(curFunc, curAddress) << (j * 8);
        pushFifo(value);
    }

    // Change to read or idle state based on blocks left and trigger a DRQ
    // The address was already advanced byte by byte above (if incrementing), so the next block just continues
    cardStatus = (cardStatus & ~0x1E00) | ((curBlock ? 0x5 : 0x4) << 9);
    core.cdmas[CDMA0].setDrq(0x4);
    core.cdmas[CDMA1].setDrq(0x4);
}

void Wifi::writeBlock() {
    // Write a block of data to the selected WiFi function
    for (int i = 0; i < blockLen; i += 4) {
        uint32_t value = popFifo();
        for (int j = 0; j < 4 && i + j < blockLen; j++, curAddress += curInc)
            ioWrite(curFunc, curAddress, value >> (j * 8));
    }

    // Change state and trigger a DRQ or end interrupt based on blocks left
    cardStatus = (cardStatus & ~0x1E00) | ((curBlock ? 0x6 : 0x4) << 9);
    if (!curBlock) return extInterrupt(2);
    core.cdmas[CDMA0].setDrq(0x4);
    core.cdmas[CDMA1].setDrq(0x4);
}

uint8_t Wifi::ioRead(uint8_t func, uint32_t address) {
    // Read from an I/O address in a WiFi function
    switch (func) {
    case 0:
        // Read from the function 0 register areas
        if (address < 0x17) {
            switch (address) {
                case 0x4: return f0IntMask;
                case 0x5: return f0IntStat;
                default: return func0Reg0[address];
            }
        }
        else if (address >= 0x100 && address < 0x112) {
            return func0Reg1[address & 0xFF];
        }

        // Read from the function 0 mirrored CIS areas
        if (address >= 0x1000 && address < 0x3000) {
            address &= 0x1FF;
            if (address < 0x45)
                return func0Cis0[address & 0xFF];
            else if (address >= 0x100 && address < 0x142)
                return func0Cis1[address & 0xFF];
        }
        return 0;

    case 1:
        // Read from the function 1 MBOX receive FIFOs
        if (address < 0x400)
            return readMbox<uint8_t>((address >> 8) + 4);
        else if (address >= 0x800 && address < 0x2800)
            return readMbox<uint8_t>((address >> 11) + 3);
        else if (address >= 0x2800 && address < 0x4000)
            return readMbox<uint8_t>(4);

        // Read from a regular function 1 register
        switch (address) {
        case 0x400: case 0x401: case 0x402: case 0x403:
            return f1IntStat >> ((address - 0x400) * 8);
        case 0x405:
            return rxLookValid;
        case 0x408: case 0x409: case 0x40A: case 0x40B:
            return readRxLookahead(0, address - 0x408);
        case 0x40C: case 0x40D: case 0x40E: case 0x40F:
            return readRxLookahead(1, address - 0x40C);
        case 0x410: case 0x411: case 0x412: case 0x413:
            return readRxLookahead(2, address - 0x410);
        case 0x414: case 0x415: case 0x416: case 0x417:
            return readRxLookahead(3, address - 0x414);
        case 0x418: case 0x419: case 0x41A: case 0x41B:
            return f1IntMask >> ((address - 0x418) * 8);
        case 0x474: case 0x475: case 0x476: case 0x477:
            return winData >> ((address - 0x474) * 8);
        }
        break;
    }

    // Catch reads from unknown function addresses
    logUnknown("Unknown func read (func,addr)", func, address);
    return 0;
}

void Wifi::ioWrite(uint8_t func, uint32_t address, uint8_t value) {
    // Write to an I/O address in a WiFi function
    switch (func) {
    case 0:
        // Ignore function 0 writes outside its interrupt mask for now
        if (address == 0x4) return writeF0IntMask(value);
        if (address == 0x12 && bootStage != 0) {
            // CCCR power control is the first write of the host's SDIO (re)initialization. NWM does this to
            // power-cycle the chip, then reloads the firmware via BMI; without a reset those BMI commands
            // would be parsed as WMI and the boot would fail (NWM retries three times, then throws a fatal error)
            NETLOG("SDIO re-initialization: resetting chip (was in stage %d)\n", bootStage);
            coldReset();
        }
        logUnknown("Unhandled func0 write (addr)", address);
        return;

    case 1:
        // Write to the function 1 MBOX send FIFOs
        if (address < 0x400)
            return writeMbox<uint8_t>(address >> 8, value, (address & 0xFF) == 0xFF);
        else if (address >= 0x800 && address < 0x2800)
            return writeMbox<uint8_t>((address >> 11) - 1, value, (address & 0x7FF) == 0x7FF);
        else if (address >= 0x2800 && address < 0x4000)
            return writeMbox<uint8_t>(0, value, address == 0x3FFF);

        // Write to a regular function 1 register
        switch (address) {
        case 0x418: case 0x419: case 0x41A: case 0x41B:
            return writeF1IntMask(address - 0x418, value);
        case 0x474: case 0x475: case 0x476: case 0x477:
            return writeWinData(address - 0x474, value);
        case 0x478: case 0x479: case 0x47A: case 0x47B:
            return writeWinWriteAddr(address - 0x478, value);
        case 0x47C: case 0x47D: case 0x47E: case 0x47F:
            return writeWinReadAddr(address - 0x47C, value);
        }
        break;
    }

    // Catch writes to unknown function addresses
    logUnknown("Unknown func write (func,addr)", func, address);
}

uint32_t Wifi::readXtensa(uint32_t address) {
    // Read a value from the internal Xtensa RAM area
    address &= 0x3FFFFF; // 4MB mirror
    if (address >= 0x100000) // RAM
        return xtensaRam[(address - 0x100000) >> 2];

    // Read a value from an internal Xtensa I/O register
    switch (address) {
        case 0x40EC: return 0xD000001; // WLAN_CHIP_ID

        case 0x40C0: { // RESET_CAUSE
            // After a reset the host polls this until it sees the cause it wants; the exact value isn't known,
            // so if it keeps polling, try other likely values in turn (the net log shows which one worked)
            static const uint8_t candidates[] = { 2, 1, 3, 4, 5, 6, 7, 0 };
            if (resetPending && ++resetPolls >= 48) {
                resetPolls = 0;
                resetTry = (resetTry + 1) % sizeof(candidates);
                resetCause = candidates[resetTry];
                NETLOG("RESET_CAUSE still polled; trying value %d\n", resetCause);
            }
            return resetCause;
        }

    default:
        // Catch reads from unknown I/O addresses
        if (address < 0xE0000) // Not ROM
            logUnknown("Unknown Xtensa read", address);
        return 0;
    }
}

void Wifi::writeXtensa(uint32_t address, uint32_t value) {
    // Write a value to the internal Xtensa RAM area
    address &= 0x3FFFFF; // 4MB mirror
    if (address >= 0x100000) { // RAM
        xtensaRam[(address - 0x100000) >> 2] = value;
        return;
    }

    // A cold reset request restarts the chip: it goes back to the BMI stage and the firmware has to be loaded again
    if (address == 0x4000 && (value & 0x100)) {
        coldReset();
        return;
    }

    // Stub writes to internal Xtensa I/O registers for now
    if (address < 0xE0000) // Not ROM
        logUnknown("Unhandled Xtensa write (addr)", address, value);
}

void Wifi::coldReset() {
    // Return the emulated chip to its power-on state; the host reloads the firmware via BMI afterwards
    NETLOG("Chip cold reset (was in stage %d)\n", bootStage);
    bootStage = 0;
    bootCycle++;
    delayedActions.clear();
    for (int j = 0; j < 8; j++)
        mboxes[j].clear();
    rxLookValid = 0;
    f1IntStat = 0;
    f0IntStat &= ~0x2;
    std::fill(std::begin(xtensaRam), std::end(xtensaRam), 0);
    for (int j = 0; j < 16; j++)
        probes[j] = ProbedSsid();
    for (int j = 0; j < 8; j++)
        epService[j] = 0;
    ctrlEp = 1;
    apConnected = false;
    linkSecured = false;
    handshakeComplete = false;

    // Report a cold reset as the cause (see the RESET_CAUSE polling logic)
    resetTry = 0;
    resetCause = 2;
    resetPolls = 0;
    resetPending = true;
}

void Wifi::bmiDone(int i) {
    // Switch to HTC mode
    bootStage = 1;
    LOG_INFO("WiFi switching to HTC mode\n");

    // Reply with an HTC ready message in a formatted data block
    writeMbox<uint16_t>(i + 4, 0x0); // Packet type
    writeMbox<uint16_t>(i + 4, 0x8); // Data length
    writeMbox<uint16_t>(i + 4, 0x0); // Extra length
    writeMbox<uint16_t>(i + 4, 0x1); // Message ID
    writeMbox<uint16_t>(i + 4, Settings::wifiCredits ? HTC_CREDIT_COUNT : 0x1); // Credit count
    writeMbox<uint16_t>(i + 4, Settings::wifiCredits ? HTC_CREDIT_SIZE : 0x1); // Credit size
    writeMbox<uint16_t>(i + 4, 0x0); // Max endpoints
    for (int j = 0xE; j < 0x80; j += 2) // Padding
        writeMbox<uint16_t>(i + 4, 0x0);
}

void Wifi::bmiReadMemory(int i) {
    // Reply with multiple values from the given Xtensa address
    uint32_t address = readMbox<uint32_t>(i);
    uint32_t length = readMbox<uint32_t>(i);
    for (uint32_t j = 0; j < length; j += 4)
        writeMbox<uint32_t>(i + 4, readXtensa(address + j));
}

void Wifi::bmiWriteMemory(int i) {
    // Write multiple values to the given Xtensa address
    uint32_t address = readMbox<uint32_t>(i);
    uint32_t length = readMbox<uint32_t>(i);
    for (uint32_t j = 0; j < length; j += 4)
        writeXtensa(address + j, readMbox<uint32_t>(i));
}

void Wifi::bmiExecute(int i) {
    // Generate basic EEPROM data for the HLE boot stub to read
    uint32_t eeprom[0xC0] = {};
    eeprom[0x0] = 0x300; // Size
    eeprom[0x2] = 0xD2408348; // Lower MAC & Country (US)
    eeprom[0x3] = 0x5634128A; // Upper MAC
    eeprom[0x4] = 0x60000002; // Capabilities
    memset(&eeprom[0xF], 0xFF, 0x1C * sizeof(uint32_t));
    memset(&eeprom[0x50], 0xFF, 0x2 * sizeof(uint32_t));

    // Calculate a 16-bit checksum for the EEPROM data
    uint16_t checksum = 0xFFFF;
    for (int j = 0; j < 0xC0; j++)
        checksum ^= (eeprom[j] >> 16) ^ eeprom[j];
    eeprom[0x1] = checksum;

    // "Execute" the boot stub by copying EEPROM to RAM and setting values
    for (int j = 0; j < 0xC0; j++)
        writeXtensa(0x500000 + (j << 2), eeprom[j]);
    writeXtensa(0x520054, 0x500000); // Data address
    writeXtensa(0x520058, 0x1); // Data inited

    // Reply with some 32-bit value
    writeMbox<uint32_t>(i + 4, 0);
}

void Wifi::bmiReadRegister(int i) {
    // Reply with a single value from the given Xtensa address
    uint32_t address = readMbox<uint32_t>(i);
    writeMbox<uint32_t>(i + 4, readXtensa(address));
}

void Wifi::bmiWriteRegister(int i) {
    // Write a single value to the given Xtensa address
    uint32_t address = readMbox<uint32_t>(i);
    writeXtensa(address, readMbox<uint32_t>(i));
}

void Wifi::bmiTargetInfo(int i) {
    // Reply with hardcoded information about the target
    writeMbox<uint32_t>(i + 4, 0xFFFFFFFF); // Extra data
    writeMbox<uint32_t>(i + 4, 0x0000000C); // Data size
    writeMbox<uint32_t>(i + 4, 0x230000B3); // ROM version
    writeMbox<uint32_t>(i + 4, 0x00000002); // Target type
}

void Wifi::htcConnectService(int i) {
    // Reply with a connect response message in a formatted data block
    uint16_t service = readMbox<uint16_t>(i);
    uint8_t eid = (service + 1) & 0xFF;
    if (eid < 8) epService[eid] = service;
    if (service == WMI_SERVICE_CONTROL) ctrlEp = eid;
    writeMbox<uint16_t>(i + 4, 0x0); // Packet type
    writeMbox<uint16_t>(i + 4, 0xA); // Data length
    writeMbox<uint16_t>(i + 4, 0x0); // Extra length
    writeMbox<uint16_t>(i + 4, 0x3); // Message ID
    writeMbox<uint16_t>(i + 4, service); // Service ID
    writeMbox<uint16_t>(i + 4, (service + 1) << 8); // Endpoint ID
    writeMbox<uint16_t>(i + 4, (service == WMI_SERVICE_CONTROL) ? 0x100 : 0x640); // Max message size (data needs whole frames)
    writeMbox<uint16_t>(i + 4, 0x1); // Metadata length
    for (int j = 0x10; j < 0x80; j += 2) // Padding
        writeMbox<uint16_t>(i + 4, 0x0);
}

void Wifi::htcSetupComplete(int i) {
    // Switch to WMI mode
    bootStage = 2;
    LOG_INFO("WiFi switching to WMI mode\n");

    // Reply with a WMI ready event in a formatted data block
    writeMbox<uint16_t>(i + 4, 0x1); // Packet type
    writeMbox<uint16_t>(i + 4, 0xE); // Data length
    writeMbox<uint16_t>(i + 4, 0x0); // Extra length
    writeMbox<uint16_t>(i + 4, 0x1001); // Event ID
    writeMbox<uint16_t>(i + 4, 0xD240); // Lower MAC
    writeMbox<uint16_t>(i + 4, 0x128A); // Middle MAC
    writeMbox<uint16_t>(i + 4, 0x5634); // Upper MAC
    writeMbox<uint16_t>(i + 4, 0x2); // Capabilities
    writeMbox<uint16_t>(i + 4, 0xB3); // Lower version
    writeMbox<uint16_t>(i + 4, 0x2300); // Upper version
    for (int j = 0x14; j < 0x80; j += 2) // Padding
        writeMbox<uint16_t>(i + 4, 0x0);

    // The real firmware follows the ready event with a regulatory domain event; NWM seems to wait for it
    // The code has the country-flag set (bit 31) and the ISO 3166 numeric country in the low bits (840 = US)
    NETLOG("HTC setup complete: sent WMI ready + regdomain (wifiBackend=%d)\n", Settings::wifiBackend);
    std::vector<uint8_t> regdomain;
    put32(regdomain, 0x80000348);
    sendEvent(i, 0x1006, regdomain);
}

void Wifi::wmiGetChanList(int i) {
    // Reply with the 2.4GHz channels 1-11 (US regulatory domain)
    std::vector<uint8_t> body;
    body.push_back(0); // Reserved
    body.push_back(11); // Channel count
    for (int j = 0; j < 11; j++)
        put16(body, 2412 + j * 5); // Frequency in MHz
    sendEvent(i, 0xE, body);
}

template <typename T> T Wifi::readMbox(int i) {
    // Pop an LSB-first value from one of the MBOX FIFOs
    // TODO: handle receive underflow errors
    T value = 0;
    for (int j = 0; j < sizeof(T); j++) {
        if (mboxes[i].empty()) break;
        value |= mboxes[i].front() << (j * 8);
        mboxes[i].pop_front();
    }

    // Update the receive FIFO state based on size if one was read from
    if (i < 4) return value;
    static bool drained[4] = {};
    if (!mboxes[i].empty()) drained[i - 4] = false;
    else if (!drained[i - 4]) { drained[i - 4] = true; NETLOG("RX FIFO %d drained by host\n", i - 4); }
    rxLookValid &= ~((mboxes[i].size() < 4) << (i - 4));
    f1IntStat &= ~(mboxes[i].empty() << (i - 4));
    f0IntStat &= ~(!f1IntStat << 1);
    return value;
}

uint8_t Wifi::readRxLookahead(int i, int j) {
    // Read a receive FIFO value without popping it if it exists
    return (mboxes[i + 4].size() > j) ? mboxes[i + 4][j] : 0;
}

void Wifi::writeF0IntMask(uint8_t value) {
    // Write to the function 0 interrupt enable register
    uint8_t old = f0IntMask;
    f0IntMask = value;

    // Trigger a card interrupt if a requested bit was newly unmasked
    if (f0IntStat & ~old & f0IntMask)
        cardInterrupt(0);
}

template <typename T> void Wifi::writeMbox(int i, T value, bool last) {
    // Push an LSB-first value to one of the MBOX FIFOs
    // TODO: handle send overflow errors
    for (int j = 0; j < sizeof(T); j++)
        mboxes[i].push_back(value >> (j * 8));

    // Process a command based on boot stage when the last byte is written
    if (!last) return;
    if (resetPending) { // The host is talking to the chip again, so the reset has finished
        NETLOG("Host resumed after reset (RESET_CAUSE=%d)\n", resetCause);
        resetPending = false;
    }
    switch (bootStage) {
    case 0: // BMI
        // Execute a BMI command
        switch (uint32_t cmd = readMbox<uint32_t>(i)) {
            case 0x1: bmiDone(i); break;
            case 0x2: bmiReadMemory(i); break;
            case 0x3: bmiWriteMemory(i); break;
            case 0x4: bmiExecute(i); break;
            case 0x6: bmiReadRegister(i); break;
            case 0x7: bmiWriteRegister(i); break;
            case 0x8: bmiTargetInfo(i); break;

        default:
            // Catch unknown BMI commands
            NETLOG("Unknown BMI command 0x%X\n", cmd);
            break;
        }
        break;

    case 1: // HTC
        // Skip the header and execute an HTC command
        // TODO: actually process the header
        readMbox<uint32_t>(i), readMbox<uint16_t>(i);
        switch (uint16_t cmd = readMbox<uint16_t>(i)) {
            case 0x2: htcConnectService(i); break;
            case 0x4: htcSetupComplete(i); break;

        default:
            // Catch unknown HTC commands
            NETLOG("Unknown HTC command 0x%X\n", cmd);
            break;
        }
        break;

    default: { // WMI
        // Parse the HTC header; packets for a data endpoint carry network frames, anything else is a command
        uint8_t eid = readMbox<uint8_t>(i);
        readMbox<uint8_t>(i); // Flags
        uint16_t length = readMbox<uint16_t>(i);
        uint16_t ctrl = readMbox<uint16_t>(i); // Control bytes
        static int hdrBudget = 300;
        if (hdrBudget-- > 0)
            NETLOG("HTC rx: mbox=%d eid=%d len=%d ctrl=0x%X (queued %d bytes)\n", i, eid, length, ctrl, (int)mboxes[i].size());
        if (length < 2) { // Not a command or frame; nothing sensible to do
            NETLOG("  ignored (too short)\n");
            break;
        }
        if (eid != ctrlEp && eid != 0 && eid < 8 && epService[eid])
            wmiData(i, eid, length);
        else
            wmiCommand(i, length);

        // Give the host back the send credits this packet used, or it stops sending once its pool is empty
        if (eid != 0 && Settings::wifiCredits)
            sendCredit(i, eid, (length + 6 + HTC_CREDIT_SIZE - 1) / HTC_CREDIT_SIZE);
        break;
    }
    }

    // Empty the send FIFO and update receive FIFO state based on size
    mboxes[i] = {};
    rxLookValid |= (mboxes[i + 4].size() >= 4) << i;
    if (!mboxes[i + 4].empty()) f1Interrupt(i);
}

void Wifi::writeF1IntMask(int i, uint8_t value) {
    // Write to part of the function 1 interrupt enable register
    uint32_t old = f1IntMask;
    f1IntMask = (f1IntMask & ~(0xFF << (i * 8))) | (value << (i * 8));

    // Trigger a function 0 interrupt if a requested bit was newly unmasked
    if (f1IntStat & ~old & f1IntMask)
        f0Interrupt(1);
}

void Wifi::writeWinData(int i, uint8_t value) {
    // Write to part of the window data register
    winData = (winData & ~(0xFF << (i * 8))) | (value << (i * 8));
}

void Wifi::writeWinWriteAddr(int i, uint8_t value) {
    // Write to the window write address and initiate a transfer on the LSB
    winWriteAddr = (winWriteAddr & ~(0xFF << (i * 8))) | (value << (i * 8));
    if (i == 0) writeXtensa(winWriteAddr, winData);
}

void Wifi::writeWinReadAddr(int i, uint8_t value) {
    // Write to the window read address and initiate a transfer on the LSB
    winReadAddr = (winReadAddr & ~(0xFF << (i * 8))) | (value << (i * 8));
    if (i == 0) winData = readXtensa(winReadAddr);
}

void Wifi::ioRwDirect() {
    // Write a single byte to a WiFi function
    if (wifiCmdParam & BIT(31)) // Write
        ioWrite((wifiCmdParam >> 28) & 0x7, (wifiCmdParam >> 9) & 0x1FFFF, wifiCmdParam & 0xFF);

    // Read a single byte from a WiFi function
    if (!(wifiCmdParam & BIT(31)) || (wifiCmdParam & BIT(27))) // Read or read-after-write
        pushResponse(ioRead((wifiCmdParam >> 28) & 0x7, (wifiCmdParam >> 9) & 0x1FFFF));
    else
        pushResponse(wifiCmdParam & 0xFF);
}

void Wifi::ioRwExtended() {
    // Set parameters for a multi-byte function read/write
    blockLen = (wifiCmdParam & BIT(27)) ? wifiData16Blklen : ((wifiCmdParam & 0x1FF) ? (wifiCmdParam & 0x1FF) : 0x200);
    curAddress = (wifiCmdParam >> 9) & 0x1FFFF;
    curBlock = (wifiCmdParam & BIT(27)) ? (wifiCmdParam & 0x1FF) : 1;
    curFunc = (wifiCmdParam >> 28) & 0x7;
    curInc = (wifiCmdParam & BIT(26));

    // Initiate the WiFi read/write
    if (wifiCmdParam & BIT(31)) // Write
        startWrite();
    else // Read
        core.schedule(WIFI_READ_BLOCK, 1);
    pushResponse(0);
}

uint16_t Wifi::readData16Fifo() {
    // Pop a value from the 16-bit FIFO and check if empty
    if (dataFifo16.empty()) return wifiData16Fifo;
    wifiData16Fifo = dataFifo16.front();
    dataFifo16.pop();
    if (!dataFifo16.empty()) return wifiData16Fifo;

    // Trigger a 16-bit FIFO empty interrupt and read another block or finish with a data end interrupt
    extInterrupt(25);
    core.cdmas[CDMA0].clearDrq(0x4);
    core.cdmas[CDMA1].clearDrq(0x4);
    (cardStatus & 0x1E00) == (0x5 << 9) ? core.schedule(WIFI_READ_BLOCK, 1) : extInterrupt(2);
    return wifiData16Fifo;
}

uint32_t Wifi::readData32Fifo() {
    // Pop a value from the 32-bit read FIFO and check if empty
    if (dataFifo32.empty()) return wifiData32Fifo;
    wifiData32Fifo = dataFifo32.front();
    dataFifo32.pop();
    wifiData32Irq &= ~BIT(8); // Not full
    if (!dataFifo32.empty()) return wifiData32Fifo;

    // Trigger a 32-bit FIFO empty interrupt if enabled
    wifiData32Irq &= ~BIT(9);
    if (wifiData32Irq & BIT(12))
        core.interrupts.sendInterrupt(ARM11, 0x40);
    core.cdmas[CDMA0].clearDrq(0x4);
    core.cdmas[CDMA1].clearDrq(0x4);

    // Read another block or finish with a data end interrupt
    (cardStatus & 0x1E00) == (0x5 << 9) ? core.schedule(WIFI_READ_BLOCK, 1) : extInterrupt(2);
    return wifiData32Fifo;
}

void Wifi::writeCmd(uint16_t mask, uint16_t value) {
    // Write to the WIFI_CMD register
    // TODO: handle response type and other bits
    wifiCmd = (wifiCmd & ~mask) | (value & mask);

    // Run the written command and send an interrupt for completion
    extInterrupt(0);
    switch (uint8_t cmd = wifiCmd & 0x3F) {
        case 52: return ioRwDirect(); // IO_RW_DIRECT
        case 53: return ioRwExtended(); // IO_RW_EXTENDED

    default:
        // Assume response R1 for unknown commands
        LOG_WARN("Unknown WiFi command: CMD%d\n", cmd);
        return pushResponse(cardStatus);
    }
}

void Wifi::writeCmdParam(uint32_t mask, uint32_t value) {
    // Write to the WIFI_CMD_PARAM parameter
    wifiCmdParam = (wifiCmdParam & ~mask) | (value & mask);
}

void Wifi::writeIrqStatus(uint32_t mask, uint32_t value) {
    // Acknowledge bits in the WIFI_IRQ_STATUS register
    mask &= ~BIT(5); // Always set
    wifiIrqStatus = (wifiIrqStatus & ~mask) | (wifiIrqStatus & value & mask);
}

void Wifi::writeIrqMask(uint32_t mask, uint32_t value) {
    // Write to the WIFI_IRQ_MASK register
    mask &= 0x8B7F031D;
    uint32_t old = wifiIrqMask;
    wifiIrqMask = (wifiIrqMask & ~mask) | (value & mask);

    // Trigger an ARM11 interrupt if a requested bit was newly unmasked
    if (wifiIrqStatus & old & ~wifiIrqMask)
        core.interrupts.sendInterrupt(ARM11, 0x40);
}

void Wifi::writeData16Blklen(uint16_t mask, uint16_t value) {
    // Write to the WIFI_DATA16_BLKLEN block length, clipping past 0x200
    mask &= 0x3FF;
    wifiData16Blklen = std::min(0x200, (wifiData16Blklen & ~mask) | (value & mask));
}

void Wifi::writeData16Fifo(uint16_t mask, uint16_t value) {
    // Push a value to the 16-bit FIFO and check if full
    uint32_t size = (dataFifo16.size() << 1);
    if (size >= 0x200) return;
    dataFifo16.push(value & mask);
    if (size + 2 < wifiData16Blklen) return;

    // Trigger a 16-bit FIFO full interrupt and write a block if in write mode
    extInterrupt(24);
    core.cdmas[CDMA0].clearDrq(0x4);
    core.cdmas[CDMA1].clearDrq(0x4);
    if ((cardStatus & 0x1E00) == (0x6 << 9))
        core.schedule(WIFI_WRITE_BLOCK, 1);
}

void Wifi::writeCardIrqStat(uint16_t mask, uint16_t value) {
    // Acknowledge bits in the WIFI_CARD_IRQ_STAT register
    if (f0IntStat & f0IntMask) mask &= ~BIT(0); // Only if condition clear
    wifiCardIrqStat = (wifiCardIrqStat & ~mask) | (wifiCardIrqStat & value & mask);
}

void Wifi::writeCardIrqMask(uint16_t mask, uint16_t value) {
    // Write to the WIFI_CARD_IRQ_MASK register
    mask &= 0xC007;
    uint32_t old = wifiCardIrqMask;
    wifiCardIrqMask = (wifiCardIrqMask & ~mask) | (value & mask);

    // Trigger an ARM11 interrupt if a requested bit was newly unmasked
    if (wifiCardIrqStat & old & ~wifiCardIrqMask)
        core.interrupts.sendInterrupt(ARM11, 0x40);
}

void Wifi::writeDataCtl(uint16_t mask, uint16_t value) {
    // Write to the WIFI_DATA_CTL register
    mask &= 0x22;
    wifiDataCtl = (wifiDataCtl & ~mask) | (value & mask);
}

void Wifi::writeData32Irq(uint16_t mask, uint16_t value) {
    // Empty the 32-bit FIFO if requested
    if (value & mask & BIT(10)) {
        wifiData32Irq &= ~(BIT(8) | BIT(9)); // Not full, empty
        dataFifo32 = {};
    }

    // Write to the WIFI_DATA32_IRQ register
    mask &= 0x1802;
    wifiData32Irq = (wifiData32Irq & ~mask) | (value & mask);
}

void Wifi::writeData32Blklen(uint16_t mask, uint16_t value) {
    // Write to the WIFI_DATA32_BLKLEN block length
    mask &= 0x3FF;
    wifiData32Blklen = (wifiData32Blklen & ~mask) | (value & mask);
}

void Wifi::writeData32Fifo(uint32_t mask, uint32_t value) {
    // Push a value to the 32-bit FIFO and check if full
    uint32_t size = (dataFifo32.size() << 2);
    if (size >= 0x200) return;
    dataFifo32.push(value & mask);
    wifiData32Irq |= BIT(9); // Not empty
    if (size + 4 < wifiData32Blklen) return;

    // Trigger a 32-bit FIFO full interrupt if enabled
    wifiData32Irq |= BIT(8);
    if (wifiData32Irq & BIT(11))
        core.interrupts.sendInterrupt(ARM11, 0x40);
    core.cdmas[CDMA0].clearDrq(0x4);
    core.cdmas[CDMA1].clearDrq(0x4);

    // Write a block if in write mode
    if ((cardStatus & 0x1E00) == (0x6 << 9))
        core.schedule(WIFI_WRITE_BLOCK, 1);
}

std::vector<uint8_t> Wifi::readBytes(int i, size_t count) {
    // Pop a number of bytes from one of the MBOX send FIFOs
    std::vector<uint8_t> data;
    for (size_t j = 0; j < count && !mboxes[i].empty(); j++) {
        data.push_back(mboxes[i].front());
        mboxes[i].pop_front();
    }
    return data;
}

void Wifi::sendHtc(int i, uint8_t eid, uint8_t flags, uint8_t ctrl0, const std::vector<uint8_t> &payload) {
    // Build an HTC packet, padded to a multiple of the 0x80-byte mailbox block size
    std::vector<uint8_t> pkt;
    pkt.push_back(eid);
    pkt.push_back(flags);
    put16(pkt, payload.size());
    pkt.push_back(ctrl0);
    pkt.push_back(0);
    pkt.insert(pkt.end(), payload.begin(), payload.end());
    pkt.resize((pkt.size() + 0x7F) & ~0x7F, 0);
    mboxes[i + 4].insert(mboxes[i + 4].end(), pkt.begin(), pkt.end());
}

void Wifi::sendEvent(int i, uint16_t id, const std::vector<uint8_t> &body) {
    // Send a WMI event on the control endpoint
    std::vector<uint8_t> payload;
    put16(payload, id);
    payload.insert(payload.end(), body.begin(), body.end());
    sendHtc(i, ctrlEp, 0, 0, payload);
}

void Wifi::sendCredit(int i, uint8_t eid, uint8_t credits) {
    // A credit report is an HTC control endpoint packet that consists of only a trailer record
    std::vector<uint8_t> trailer;
    trailer.push_back(0x1); // Credit report record
    trailer.push_back(0x2); // Record length
    trailer.push_back(eid);
    trailer.push_back(credits);
    sendHtc(i, 0, 0x2, trailer.size(), trailer); // Endpoint 0, "has trailer" flag
}

void Wifi::sendBssInfo(int i, const uint8_t *ssid, uint8_t length, bool secured, uint16_t frequency, uint32_t delayMs) {
    // Describe the virtual open access point as a beacon on channel 6
    bool shortHeader = useShortBssHeader();
    NETLOG("BSSINFO for '%.*s' (%s header, %s, %d MHz, boot cycle %d)\n", (int)length, (const char*)ssid, shortHeader ? "short" : "long", secured ? "WPA2" : "open", frequency, bootCycle);
    std::vector<uint8_t> body;
    put16(body, frequency); // Frequency
    body.push_back(0x1); // Beacon frame type
    body.push_back(55); // SNR
    if (!shortHeader) put16(body, (uint16_t)-40); // RSSI (long header only)
    body.insert(body.end(), apBssid, apBssid + 6);
    if (!shortHeader) put32(body, 0); // IE mask
    else put16(body, 0);
    for (int j = 0; j < 8; j++) body.push_back(0); // Timestamp
    put16(body, 100); // Beacon interval
    put16(body, secured ? 0x0031 : 0x0021); // Capabilities: ESS, short preamble, privacy if secured
    body.push_back(0x00); body.push_back(length); // SSID
    body.insert(body.end(), ssid, ssid + length);
    static const uint8_t rates[] = { 0x01, 0x08, 0x82, 0x84, 0x8B, 0x96, 0x0C, 0x12, 0x18, 0x24 };
    body.insert(body.end(), rates, rates + sizeof(rates)); // Supported rates
    body.push_back(0x03); body.push_back(0x01); body.push_back((frequency - 2407) / 5); // DS parameter set (channel)
    if (secured) body.insert(body.end(), Wpa2::RsnInformationElement().begin(), Wpa2::RsnInformationElement().end());
    if (!delayMs) return sendEvent(i, 0x1004, body);
    runAfter(delayMs, [this, body]() { sendEvent(0, 0x1004, body); signalRx(); });
}

void Wifi::wmiCommand(int i, uint16_t length) {
    // Read a WMI command and its body
    uint16_t cmd = readMbox<uint16_t>(i);
    std::vector<uint8_t> body = readBytes(i, length >= 2 ? length - 2 : 0);
    NETLOG("WMI command 0x%X\n", cmd);
    logHex("  body", body);

    switch (cmd) {
        case 0x1: return wmiConnect(i, body);
        case 0x3: return wmiDisconnect(i, 0x3);
        case 0x7: return wmiStartScan(i);
        case 0xA: return wmiSetProbedSsid(body);
        case 0x11: return wmiSetChannelParams(i, body);
        case 0x2E: return wmiExtension(i, body);
        case 0xE: return wmiGetChanList(i);

        case 0x49:
            // Nintendo-specific WMI_HOST_EXIT_NOTIFY: NWM sends this when it's giving up on or shutting down the chip
            NETLOG("Host exit notify (NWM is shutting down the WiFi chip)\n");
            return;

    case 0x4: case 0x5: case 0x8: case 0x9: case 0xB: case 0xC: case 0xD: case 0x16: case 0x3D: case 0x41:
        // Commands with no reply that don't matter for a virtual AP
        // (synchronize, QoS stream, scan params, BSS filter, listen interval, beacon miss, disconnect timeout,
        // cipher key, keepalive, WPS status)
        return;

    default:
        // Catch unknown WMI commands; these are logged to help extend the HLE
        NETLOG("Unknown WMI command 0x%X\n", cmd);
        return;
    }
}

void Wifi::wmiExtension(int i, const std::vector<uint8_t> &body) {
    // Extension commands carry their own ID; the one NWM uses is the heartbeat challenge, which checks that the
    // chip's firmware is still alive and expects the cookie and source echoed back
    if (body.size() < 12) return;
    uint32_t id = body[0] | (body[1] << 8) | (body[2] << 16) | (body[3] << 24);
    if (id != 0x2008) { // WMIX_HB_CHALLENGE_RESP command
        NETLOG("Unknown extension command 0x%X\n", id);
        return;
    }
    std::vector<uint8_t> reply;
    put32(reply, 0x3007); // WMIX_HB_CHALLENGE_RESP event
    reply.insert(reply.end(), body.begin() + 4, body.begin() + 12);
    sendEvent(i, 0x1010, reply); // WMI extension event
}

void Wifi::wmiSetProbedSsid(const std::vector<uint8_t> &body) {
    // Remember which SSIDs the guest is looking for so the virtual AP can answer to them
    if (body.size() < 3) return;
    ProbedSsid &probe = probes[body[0] & 0xF];
    probe.len = std::min<size_t>(std::min<size_t>(body[2], 32), body.size() - 3);
    probe.valid = (body[1] & 0x1) && probe.len; // Specific SSID flag
    memcpy(probe.ssid, &body[3], probe.len);
}

void Wifi::sendScanComplete(int i, uint32_t delayMs) {
    std::vector<uint8_t> done;
    put32(done, 0);
    if (!delayMs) return sendEvent(i, 0x100A, done);
    runAfter(delayMs, [this, done]() { sendEvent(0, 0x100A, done); signalRx(); });
}

void Wifi::runAfter(uint32_t delayMs, const std::function<void()> &action) {
    // Real scans take tens of milliseconds, and NWM seems to arm its wait only after sending a command, so results
    // delivered inside the command's own transfer can be missed. Queue the action and run it from the poll task
    uint32_t due = pollTick + delayMs;
    std::deque<std::pair<uint32_t, std::function<void()>>>::iterator it = delayedActions.begin();
    while (it != delayedActions.end() && it->first <= due) ++it;
    delayedActions.insert(it, std::make_pair(due, action));
    if (!pollScheduled) {
        pollScheduled = true;
        SCHEDULE_NET_POLL();
    }
}

bool Wifi::scanning(uint16_t frequency) const {
    // An empty channel list means all channels
    if (scanChannels.empty()) return true;
    for (size_t j = 0; j < scanChannels.size(); j++)
        if (scanChannels[j] == frequency) return true;
    return false;
}

void Wifi::wmiSetChannelParams(int i, const std::vector<uint8_t> &body) {
    // Body: reserved, scan parameter, PHY mode, channel count, then the channel frequencies
    scanChannels.clear();
    if (body.size() >= 4) {
        for (int j = 0; j < body[3] && 4 + j * 2 + 1 < (int)body.size(); j++)
            scanChannels.push_back(body[4 + j * 2] | (body[5 + j * 2] << 8));
    }
    NETLOG("Channel params: %d channel(s)%s%d MHz (passphrase %s)\n", (int)scanChannels.size(), scanChannels.empty() ? "" : ", first ", scanChannels.empty() ? 0 : scanChannels[0], Settings::wifiPassphrase.empty() ? "NOT SET" : "set");

    // A set of several channels is followed by a START_SCAN, which is answered there. A single channel is a
    // per-channel pass (the saved-profile check, or one step of the access point search) that NWM expects the chip
    // to perform on its own: answer with the networks on that channel, then a finished scan
    if (!Settings::wifiBackend || !Settings::wifiAutoScan || scanChannels.size() != 1) return;
    uint16_t frequency = scanChannels[0];

    // Remember on which channel each saved network (the SSIDs NWM probes for) lives
    for (int j = 0; j < 16; j++)
        if (probes[j].valid && probes[j].len < 32)
            homeChannels[std::string((const char*)probes[j].ssid, probes[j].len)] = frequency;

    for (std::map<std::string, uint16_t>::const_iterator it = homeChannels.begin(); it != homeChannels.end(); ++it) {
        if (it->second != frequency) continue;
        sendBssInfo(i, (const uint8_t*)it->first.c_str(), it->first.size(), !passphraseFor(it->first).empty(), frequency, Settings::wifiScanDelay / 2);
    }
    const std::string &name = Settings::wifiApName;
    if (frequency == 2437) sendBssInfo(i, (const uint8_t*)name.c_str(), std::min<size_t>(name.size(), 32), false, frequency, Settings::wifiScanDelay / 2);
    sendScanComplete(i, Settings::wifiScanDelay);
}

void Wifi::wmiStartScan(int i) {
    NETLOG("Scan (backend=%d bssFormat=%d autoScan=%d ap='%s' passphrase=%s)\n", Settings::wifiBackend, Settings::wifiBssFormat, Settings::wifiAutoScan, Settings::wifiApName.c_str(), Settings::wifiPassphrase.empty() ? "NOT SET" : "set");
    if (!Settings::wifiNetworks.empty()) NETLOG("  per-network passphrases configured\n");
    if (!Settings::wifiBackend) NETLOG("  network backend is OFF: no networks will be reported (Settings > Network)\n");

    // Report the virtual access point (channel 6) and the saved networks on the channels being scanned
    if (Settings::wifiBackend) {
        const std::string &name = Settings::wifiApName;
        if (scanning(2437)) sendBssInfo(i, (const uint8_t*)name.c_str(), std::min<size_t>(name.size(), 32), false, 2437, Settings::wifiScanDelay / 2);
        for (std::map<std::string, uint16_t>::const_iterator it = homeChannels.begin(); it != homeChannels.end(); ++it) {
            if (it->first == name || !scanning(it->second)) continue;
            sendBssInfo(i, (const uint8_t*)it->first.c_str(), it->first.size(), !passphraseFor(it->first).empty(), it->second, Settings::wifiScanDelay / 2);
        }
    }
    sendScanComplete(i, Settings::wifiScanDelay);
}

bool Wifi::startNet() {
    // Open the host side of the network on first use
    if (net) return true;
    net = createNetBackend(Settings::wifiBackend, Settings::wifiTapName);
    if (net && !net->start()) {
        delete net;
        net = nullptr;
    }
    if (!net) return false;
    if (!pollScheduled) {
        pollScheduled = true;
        SCHEDULE_NET_POLL();
    }
    return true;
}

void Wifi::wmiConnect(int i, const std::vector<uint8_t> &body) {
    // Accept a connection to any SSID once the network backend is up
    std::string ssid;
    if (body.size() > 8) ssid.assign((const char*)&body[8], std::min<size_t>(std::min<size_t>(body[7], 32), body.size() - 8));
    NETLOG("Connect to '%s' (body %d bytes)\n", ssid.c_str(), (int)body.size());
    if (body.size() < 52) { // Not a real connect command
        NETLOG("  ignored (too short for a connect command)\n");
        return;
    }
    if (!Settings::wifiBackend || !startNet())
        return wmiDisconnect(i, 0x6); // Association failed

    // Report the connection; the guest is expected to start DHCP afterwards
    apConnected = true;
    std::vector<uint8_t> event;
    put16(event, 2437); // Frequency
    event.insert(event.end(), apBssid, apBssid + 6);
    put16(event, 100); // Listen interval
    put16(event, 100); // Beacon interval
    put32(event, 0x1); // Infrastructure network
    std::string passphrase = passphraseFor(ssid);
    bool secured = !passphrase.empty() && ssid != Settings::wifiApName;
    const std::vector<uint8_t> &rsn = Wpa2::RsnInformationElement();
    event.push_back(secured ? rsn.size() : 0); // Beacon IE length
    event.push_back(0); // Association request length
    event.push_back(0); // Association response length
    if (secured) event.insert(event.end(), rsn.begin(), rsn.end()); // NWM checks message 3 against this
    uint32_t delay = Settings::wifiScanDelay / 2;
    if (delay) runAfter(delay, [this, event]() { sendEvent(0, 0x1002, event); signalRx(); });
    else sendEvent(i, 0x1002, event);

    // A saved WPA2 connection needs the 4-way handshake; NWM runs its own supplicant and waits for message 1
    linkSecured = false;
    handshakeComplete = false;
    if (secured) {
        linkSecured = true;
        NETLOG("WPA2: starting handshake for '%s'\n", ssid.c_str());
        std::vector<uint8_t> first = authenticator.Start(ssid, passphrase, apBssid, stationMac);
        if (delay) runAfter(delay * 2, [this, first]() { sendEapol(first); });
        else sendEapol(first);
    }
}

std::string Wifi::passphraseFor(const std::string &ssid) const {
    // Look for a per-network entry ("SSID=passphrase" separated by '|'), then fall back to the default passphrase
    const std::string &list = Settings::wifiNetworks;
    size_t start = 0;
    while (start <= list.size()) {
        size_t end = list.find('|', start);
        if (end == std::string::npos) end = list.size();
        size_t equals = list.find('=', start);
        if (equals != std::string::npos && equals < end && list.compare(start, equals - start, ssid) == 0)
            return list.substr(equals + 1, end - equals - 1);
        start = end + 1;
    }
    return ssid == Settings::wifiApName ? std::string() : Settings::wifiPassphrase;
}

bool Wifi::useShortBssHeader() const {
    // The long header is what the firmware sends unless told otherwise; setting 1 selects the version 2 header
    return Settings::wifiBssFormat == 1;
}

void Wifi::signalRx() {
    // Tell the host that mailbox 0 has data
    rxLookValid |= (mboxes[4].size() >= 4);
    f1Interrupt(0);
}

void Wifi::sendEapol(const std::vector<uint8_t> &eapol) {
    // Wrap an EAPOL packet in an Ethernet frame from the access point and queue it for the guest
    std::vector<uint8_t> frame(stationMac, stationMac + 6);
    frame.insert(frame.end(), apBssid, apBssid + 6);
    frame.push_back(0x88);
    frame.push_back(0x8E);
    frame.insert(frame.end(), eapol.begin(), eapol.end());
    deliverFrame(frame);
    signalRx();
}

void Wifi::wmiDisconnect(int i, uint8_t reason) {
    // Drop the connection and report why
    apConnected = false;
    linkSecured = false;
    handshakeComplete = false;
    std::vector<uint8_t> event;
    put16(event, 0); // Protocol reason
    event.insert(event.end(), apBssid, apBssid + 6);
    event.push_back(reason);
    event.push_back(0); // Association response length
    sendEvent(i, 0x1003, event);
}

void Wifi::wmiData(int i, uint8_t eid, uint16_t length) {
    // Read a data packet: the DSi/3DS firmware uses a 2-byte WMI data header (RSSI, info), then the frame.
    // Packets shorter than that are the empty ones the host sends when it changes cipher keys
    std::vector<uint8_t> data = readBytes(i, length);
    if (data.size() > 2) {
        bool dot11 = (((data[1] >> 6) & 0x3) == 1);
        std::vector<uint8_t> frame;
        if (apConnected && net && toEthernet(dot11, &data[2], data.size() - 2, frame)) {
            if (frame.size() >= 14 && frame[12] == 0x88 && frame[13] == 0x8E) {
                // EAPOL: part of the WPA2 handshake
                static int eapolBudget = 20;
                if (eapolBudget-- > 0) logHex("EAPOL from guest", frame);
                std::vector<uint8_t> reply;
                bool send = linkSecured && authenticator.HandleFrame(&frame[14], frame.size() - 14, reply);
                if (send) sendEapol(reply);
                if (linkSecured && !handshakeComplete && authenticator.IsComplete()) {
                    handshakeComplete = true;
                    NETLOG("WPA2: handshake complete\n");
                }
                else if (linkSecured && !send && !handshakeComplete)
                    NETLOG("WPA2: guest frame ignored (wrong passphrase or unexpected message)\n");
            }
            else if (!linkSecured || handshakeComplete) {
                net->send(frame.data(), frame.size());
            }
            else {
                NETLOG("Data frame dropped: waiting for the WPA2 handshake\n");
            }
        }
        else
            NETLOG("Data packet dropped (connected=%d)\n", (int)apConnected);
        static int txBudget = 80;
        logHex("TX frame", frame, &txBudget);
    }
}

void Wifi::deliverFrame(const std::vector<uint8_t> &frame) {
    // Wrap a network frame in a WMI data header and queue it on the first data endpoint
    std::vector<uint8_t> payload;
    payload.push_back(40); // RSSI (0 to 60)
    payload.push_back(Settings::wifiDot11 ? (1 << 6) : 0); // Data type
    if (!fromEthernet(Settings::wifiDot11, frame.data(), frame.size(), apBssid, payload)) return;

    uint8_t eid = ctrlEp + 1;
    for (int j = 1; j < 8; j++)
        if (epService[j] == WMI_SERVICE_DATA_BE) eid = j;
    sendHtc(0, eid, 0, 0, payload);
    static int rxBudget = 80;
    logHex("RX frame", frame, &rxBudget);
}

void Wifi::netPoll() {
    // Runs every millisecond of emulated time while there is work: delayed events and network frames
    pollTick++;
    while (!delayedActions.empty() && delayedActions.front().first <= pollTick) {
        std::function<void()> action = delayedActions.front().second;
        delayedActions.pop_front();
        action();
    }
    if (!net && delayedActions.empty()) {
        pollScheduled = false;
        return;
    }
    SCHEDULE_NET_POLL();
    if (!net) return;

    // Collect frames from the network backend and queue them for the guest
    std::vector<uint8_t> frame;
    if (!apConnected) {
        while (net->receive(frame)); // Nobody is listening yet
        return;
    }

    // Deliver a limited amount at a time so the receive FIFO can't grow without bound
    int count = 0;
    while (count < 16 && mboxes[4].size() < 0x10000 && net->receive(frame)) {
        deliverFrame(frame);
        count++;
    }
    if (!count) return;
    signalRx();
}
