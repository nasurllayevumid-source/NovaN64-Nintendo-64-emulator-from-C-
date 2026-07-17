#pragma once
#include <cstdint>
#include <array>

namespace NovaN64 {

class Registers {
public:
    std::array<uint64_t, 32> gpr{};
    uint64_t pc = 0;
    uint64_t npc = 4;
    uint64_t hi = 0;
    uint64_t lo = 0;
    std::array<uint32_t, 32> cop0{};

    uint64_t Get(uint32_t index) const { return index == 0 ? 0 : gpr[index]; }
    void Set(uint32_t index, uint64_t value) { if (index != 0) gpr[index] = value; }

    void SetEntryPoint(uint64_t address) {
        pc = address;
        npc = address + 4;
    }

    void Reset() {
        gpr.fill(0);
        cop0.fill(0);
        pc = 0;
        npc = 4;
        hi = 0;
        lo = 0;
    }
};

}
