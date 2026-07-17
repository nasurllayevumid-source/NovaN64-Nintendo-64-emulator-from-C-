#pragma once
#include <cstdint>
#include <vector>
#include <array>
#include <iostream>

namespace NovaN64 {

class Bus {
public:
    static constexpr size_t RdramSize = 0x800000;
    static constexpr size_t SpMemSize = 0x1000;
    static constexpr size_t PifRamSize = 0x40;

    Bus();

    void LoadRom(const std::vector<uint8_t>& data);
    void SimulatePifBoot();

    uint32_t Read32(uint32_t physicalAddress) const;
    void Write32(uint32_t physicalAddress, uint32_t value);
    uint8_t Read8(uint32_t physicalAddress) const;
    void Write8(uint32_t physicalAddress, uint8_t value);
    uint16_t Read16(uint32_t physicalAddress) const;
    void Write16(uint32_t physicalAddress, uint16_t value);

    static uint32_t TranslateAddress(uint64_t virtualAddress, bool& ok);

    bool PollAndClearInterrupt(uint32_t mask);
    uint32_t GetPendingInterrupts() const { return miIntrFlags_; }

    void Serialize(std::ostream& out) const;
    void Deserialize(std::istream& in);

private:
    std::vector<uint8_t> rdram_;
    std::vector<uint8_t> spDmem_;
    std::vector<uint8_t> spImem_;
    std::vector<uint8_t> rom_;
    std::vector<uint8_t> pifRam_;

    std::array<uint32_t, 8> miRegs_{};
    std::array<uint32_t, 16> viRegs_{};
    std::array<uint32_t, 4> aiRegs_{};
    std::array<uint32_t, 16> piRegs_{};
    std::array<uint32_t, 4> siRegs_{};
    std::array<uint32_t, 16> spRegs_{};

    uint32_t miIntrFlags_ = 0;
    uint32_t miIntrMask_ = 0;

    void RunPiDma(uint32_t cartAddr, uint32_t dramAddr, uint32_t length, bool cartToDram);
    void RaiseInterrupt(uint32_t mask);
};

}
