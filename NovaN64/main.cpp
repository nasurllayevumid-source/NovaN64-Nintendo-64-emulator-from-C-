#include "Core/System/N64System.hpp"
#include <iostream>
#include <cstring>

using namespace NovaN64;

static uint32_t Itype(uint32_t op, uint32_t rs, uint32_t rt, uint16_t imm) {
    return (op << 26) | (rs << 21) | (rt << 16) | imm;
}

static const uint32_t ZERO = 0, T0 = 8, T1 = 9, T2 = 10, T3 = 11;

static void RunDemo() {
    N64System sys;
    Bus& bus = sys.GetBus();

    uint64_t base = 0xA0100000ULL;
    uint32_t program[] = {
        Itype(0x09, ZERO, T0, 3),
        Itype(0x09, ZERO, T1, 0),
        Itype(0x09, T1, T1, 1),
        Itype(0x15, T1, T0, uint16_t(-2)),
        Itype(0x09, T2, T2, 1),
        Itype(0x09, ZERO, T3, 99),
    };
    for (size_t i = 0; i < sizeof(program) / sizeof(program[0]); i++) {
        bus.Write32(uint32_t((base + i * 4) & 0x1FFFFFFF), program[i]);
    }
    sys.GetCpu().SetEntryPoint(base);
    sys.StepInstructions(20);

    auto& regs = sys.GetCpu().Registers_();
    std::cout << "--- Branch-likely (BNEL) demo ---\n";
    std::cout << "t1 (loop counter) = " << regs.Get(T1) << " (expected 3)\n";
    std::cout << "t2 (delay-slot hits) = " << regs.Get(T2)
               << " (expected 2 - delay slot must NOT run on the non-taken exit)\n";
    std::cout << "t3 (reached after loop) = " << regs.Get(T3) << " (expected 99)\n";
}

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--demo") == 0) {
        RunDemo();
        return 0;
    }

    if (argc < 2) {
        std::cout << "Usage: " << argv[0] << " <rom.z64>\n";
        std::cout << "       " << argv[0] << " --demo\n";
        return 1;
    }

    N64System sys;
    if (!sys.LoadRom(argv[1])) {
        std::cerr << "Failed to load ROM: " << argv[1] << "\n";
        return 1;
    }

    try {
        sys.StepInstructions(1000000);
    } catch (const EmulationException& ex) {
        std::cerr << "Emulation stopped: " << ex.what() << "\n";
        return 1;
    }

    std::cout << "Ran 1,000,000 instructions without faulting.\n";
    return 0;
}
