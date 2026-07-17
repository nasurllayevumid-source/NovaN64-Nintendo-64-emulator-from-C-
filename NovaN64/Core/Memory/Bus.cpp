#include "Bus.hpp"
#include <algorithm>

namespace NovaN64 {

Bus::Bus()
    : rdram_(RdramSize, 0),
      spDmem_(SpMemSize, 0),
      spImem_(SpMemSize, 0),
      pifRam_(PifRamSize, 0) {
}

void Bus::LoadRom(const std::vector<uint8_t>& data) {
    rom_ = data;
    if (rom_.size() < 4) return;

    if (rom_[0] == 0x80 && rom_[1] == 0x37 && rom_[2] == 0x12 && rom_[3] == 0x40) {
        return;
    }

    if (rom_[0] == 0x37 && rom_[1] == 0x80 && rom_[2] == 0x40 && rom_[3] == 0x12) {
        for (size_t i = 0; i + 1 < rom_.size(); i += 2) {
            std::swap(rom_[i], rom_[i + 1]);
        }
        return;
    }

    if (rom_[0] == 0x40 && rom_[1] == 0x12 && rom_[2] == 0x37 && rom_[3] == 0x80) {
        for (size_t i = 0; i + 3 < rom_.size(); i += 4) {
            std::swap(rom_[i], rom_[i + 3]);
            std::swap(rom_[i + 1], rom_[i + 2]);
        }
        return;
    }
}

void Bus::SimulatePifBoot() {
    size_t copyLen = std::min(rom_.size(), SpMemSize);
    std::copy(rom_.begin(), rom_.begin() + copyLen, spDmem_.begin());
}

uint32_t Bus::TranslateAddress(uint64_t virtualAddress, bool& ok) {
    uint32_t va32 = uint32_t(virtualAddress);
    if (va32 >= 0x80000000 && va32 <= 0x9FFFFFFF) {
        ok = true;
        return va32 & 0x1FFFFFFF;
    }
    if (va32 >= 0xA0000000 && va32 <= 0xBFFFFFFF) {
        ok = true;
        return va32 & 0x1FFFFFFF;
    }
    ok = false;
    return 0;
}

uint8_t Bus::Read8(uint32_t addr) const {
    if (addr < RdramSize) return rdram_[addr];
    if (addr >= 0x04000000 && addr < 0x04001000) return spDmem_[addr - 0x04000000];
    if (addr >= 0x04001000 && addr < 0x04002000) return spImem_[addr - 0x04001000];
    if (addr >= 0x10000000 && addr < 0x10000000 + rom_.size()) return rom_[addr - 0x10000000];
    if (addr >= 0x1FC007C0 && addr < 0x1FC007C0 + PifRamSize) return pifRam_[addr - 0x1FC007C0];
    return 0;
}

void Bus::Write8(uint32_t addr, uint8_t value) {
    if (addr < RdramSize) { rdram_[addr] = value; return; }
    if (addr >= 0x04000000 && addr < 0x04001000) { spDmem_[addr - 0x04000000] = value; return; }
    if (addr >= 0x04001000 && addr < 0x04002000) { spImem_[addr - 0x04001000] = value; return; }
    if (addr >= 0x1FC007C0 && addr < 0x1FC007C0 + PifRamSize) { pifRam_[addr - 0x1FC007C0] = value; return; }
}

uint16_t Bus::Read16(uint32_t addr) const {
    return uint16_t((uint16_t(Read8(addr)) << 8) | Read8(addr + 1));
}

void Bus::Write16(uint32_t addr, uint16_t value) {
    Write8(addr, uint8_t(value >> 8));
    Write8(addr + 1, uint8_t(value));
}

uint32_t Bus::Read32(uint32_t addr) const {
    if (addr == 0x04300008) return miIntrFlags_;
    if (addr == 0x0430000C) return miIntrMask_;
    if (addr >= 0x04300000 && addr < 0x04300020) return miRegs_[(addr - 0x04300000) / 4];
    if (addr == 0x04600010) return piRegs_[4];
    if (addr >= 0x04400000 && addr < 0x04400040) return viRegs_[(addr - 0x04400000) / 4];
    if (addr >= 0x04500000 && addr < 0x04500010) return aiRegs_[(addr - 0x04500000) / 4];
    if (addr >= 0x04600000 && addr < 0x04600040) return piRegs_[(addr - 0x04600000) / 4];
    if (addr >= 0x04800000 && addr < 0x04800010) return siRegs_[(addr - 0x04800000) / 4];
    if (addr >= 0x04040000 && addr < 0x04040040) return spRegs_[(addr - 0x04040000) / 4];

    return uint32_t(
        (uint32_t(Read8(addr)) << 24) |
        (uint32_t(Read8(addr + 1)) << 16) |
        (uint32_t(Read8(addr + 2)) << 8) |
        uint32_t(Read8(addr + 3))
    );
}

void Bus::RaiseInterrupt(uint32_t mask) {
    miIntrFlags_ |= mask;
}

bool Bus::PollAndClearInterrupt(uint32_t mask) {
    uint32_t active = miIntrFlags_ & miIntrMask_ & mask;
    if (active == 0) return false;
    miIntrFlags_ &= ~active;
    return true;
}

void Bus::RunPiDma(uint32_t cartAddr, uint32_t dramAddr, uint32_t length, bool cartToDram) {
    uint32_t romOffset = cartAddr - 0x10000000;
    for (uint32_t i = 0; i < length; i++) {
        if (dramAddr + i >= RdramSize) break;
        if (cartToDram) {
            uint8_t value = (romOffset + i < rom_.size()) ? rom_[romOffset + i] : uint8_t(0);
            rdram_[dramAddr + i] = value;
        } else {
            if (romOffset + i < rom_.size()) rom_[romOffset + i] = rdram_[dramAddr + i];
        }
    }
    piRegs_[4] = 0;
    RaiseInterrupt(0x10);
}

void Bus::Write32(uint32_t addr, uint32_t value) {
    if (addr == 0x0430000C) {
        auto applyPair = [this, value](uint32_t bitIndex, uint32_t flagBit) {
            bool clearBit = (value >> (bitIndex * 2)) & 1;
            bool setBit = (value >> (bitIndex * 2 + 1)) & 1;
            if (clearBit) miIntrMask_ &= ~flagBit;
            if (setBit) miIntrMask_ |= flagBit;
        };
        applyPair(0, 0x01);
        applyPair(1, 0x02);
        applyPair(2, 0x04);
        applyPair(3, 0x08);
        applyPair(4, 0x10);
        applyPair(5, 0x20);
        return;
    }
    if (addr >= 0x04300000 && addr < 0x04300020) { miRegs_[(addr - 0x04300000) / 4] = value; return; }
    if (addr >= 0x04400000 && addr < 0x04400040) { viRegs_[(addr - 0x04400000) / 4] = value; return; }
    if (addr >= 0x04500000 && addr < 0x04500010) { aiRegs_[(addr - 0x04500000) / 4] = value; return; }
    if (addr == 0x0460000C) {
        piRegs_[3] = value;
        piRegs_[4] = 1;
        RunPiDma(piRegs_[1], piRegs_[0], value + 1, true);
        return;
    }
    if (addr == 0x04600008) {
        piRegs_[2] = value;
        piRegs_[4] = 1;
        RunPiDma(piRegs_[1], piRegs_[0], value + 1, false);
        return;
    }
    if (addr == 0x04600010) {
        if (value & 0x2) miIntrFlags_ &= ~uint32_t(0x10);
        return;
    }
    if (addr >= 0x04600000 && addr < 0x04600040) { piRegs_[(addr - 0x04600000) / 4] = value; return; }
    if (addr >= 0x04800000 && addr < 0x04800010) { siRegs_[(addr - 0x04800000) / 4] = value; return; }
    if (addr >= 0x04040000 && addr < 0x04040040) { spRegs_[(addr - 0x04040000) / 4] = value; return; }

    Write8(addr, uint8_t(value >> 24));
    Write8(addr + 1, uint8_t(value >> 16));
    Write8(addr + 2, uint8_t(value >> 8));
    Write8(addr + 3, uint8_t(value));
}

void Bus::Serialize(std::ostream& out) const {
    out.write(reinterpret_cast<const char*>(rdram_.data()), std::streamsize(rdram_.size()));
    out.write(reinterpret_cast<const char*>(spDmem_.data()), std::streamsize(spDmem_.size()));
    out.write(reinterpret_cast<const char*>(spImem_.data()), std::streamsize(spImem_.size()));
    out.write(reinterpret_cast<const char*>(pifRam_.data()), std::streamsize(pifRam_.size()));
    out.write(reinterpret_cast<const char*>(&miIntrFlags_), sizeof(miIntrFlags_));
    out.write(reinterpret_cast<const char*>(&miIntrMask_), sizeof(miIntrMask_));
}

void Bus::Deserialize(std::istream& in) {
    in.read(reinterpret_cast<char*>(rdram_.data()), std::streamsize(rdram_.size()));
    in.read(reinterpret_cast<char*>(spDmem_.data()), std::streamsize(spDmem_.size()));
    in.read(reinterpret_cast<char*>(spImem_.data()), std::streamsize(spImem_.size()));
    in.read(reinterpret_cast<char*>(pifRam_.data()), std::streamsize(pifRam_.size()));
    in.read(reinterpret_cast<char*>(&miIntrFlags_), sizeof(miIntrFlags_));
    in.read(reinterpret_cast<char*>(&miIntrMask_), sizeof(miIntrMask_));
}

}
