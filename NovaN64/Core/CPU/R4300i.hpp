#pragma once
#include <cstdint>
#include <stdexcept>
#include <string>
#include <iostream>
#include <array>
#include "Registers.hpp"

namespace NovaN64 {

class Bus;

class EmulationException : public std::runtime_error {
public:
    EmulationException(const std::string& msg, uint64_t pc)
        : std::runtime_error(msg + " (PC=0x" + ToHex(pc) + ")"), pc_(pc) {}
    uint64_t pc() const { return pc_; }
private:
    static std::string ToHex(uint64_t v);
    uint64_t pc_;
};

class CpuExceptionTaken : public std::exception {
public:
    const char* what() const noexcept override { return "CPU exception taken"; }
};

struct TlbEntry {
    uint32_t vpn2 = 0;
    uint8_t asid = 0;
    bool global = false;
    uint32_t pfn0 = 0;
    bool valid0 = false;
    bool dirty0 = false;
    uint32_t pfn1 = 0;
    bool valid1 = false;
    bool dirty1 = false;
};

class R4300i {
public:
    explicit R4300i(Bus& bus);

    void Reset();
    void SetEntryPoint(uint64_t address) { regs_.SetEntryPoint(address); }
    uint32_t Step();

    Registers& Registers_() { return regs_; }
    const class Registers& Registers_() const { return regs_; }

    void Serialize(std::ostream& out) const;
    void Deserialize(std::istream& in);

private:
    NovaN64::Registers regs_;
    Bus& bus_;
    std::array<uint32_t, 32> fpr_{};
    uint32_t fcr31_ = 0;

    struct TlbEntry {
        uint32_t entryHi = 0;
        uint32_t entryLo0 = 0;
        uint32_t entryLo1 = 0;
        uint32_t pageMask = 0;
        bool valid = false;
    };
    std::array<TlbEntry, 32> tlb_{};

    bool TranslateWithTlb(uint64_t virtualAddress, uint32_t& physicalOut);
    void ExecuteTlbwi();
    void ExecuteTlbwr();
    void ExecuteTlbr();
    void ExecuteTlbp();

    uint32_t FetchOpcode();
    uint32_t ReadPhysical32(uint64_t virtualAddress);
    void WritePhysical32(uint64_t virtualAddress, uint32_t value);
    uint64_t ReadPhysical64(uint64_t virtualAddress);
    void WritePhysical64(uint64_t virtualAddress, uint64_t value);
    uint8_t ReadPhysical8(uint64_t virtualAddress);
    void WritePhysical8(uint64_t virtualAddress, uint8_t value);
    uint16_t ReadPhysical16(uint64_t virtualAddress);
    void WritePhysical16(uint64_t virtualAddress, uint16_t value);

    void Execute(uint32_t instr);
    void ExecuteSpecial(uint32_t instr);
    void ExecuteRegimm(uint32_t instr);
    void ExecuteCop0(uint32_t instr);
    void ExecuteCop1(uint32_t instr);

    void RaiseException(uint32_t excCode, bool isTlbRefill, uint32_t badVAddr);
    void CheckPendingInterrupts();

    static constexpr uint32_t EXC_INT = 0;
    static constexpr uint32_t EXC_TLBL = 2;
    static constexpr uint32_t EXC_TLBS = 3;
    static constexpr uint32_t EXC_SYS = 8;
    static constexpr uint32_t EXC_BP = 9;
    static constexpr uint32_t EXC_RI = 10;
    static constexpr uint32_t EXC_OV = 12;

    static constexpr int COP0_STATUS = 12;
    static constexpr int COP0_CAUSE = 13;
    static constexpr int COP0_EPC = 14;
    static constexpr int COP0_BADVADDR = 8;

    float GetFprSingle(int reg) const;
    void SetFprSingle(int reg, float value);
    double GetFprDouble(int reg) const;
    void SetFprDouble(int reg, double value);

    static uint32_t Rs(uint32_t i) { return (i >> 21) & 0x1F; }
    static uint32_t Rt(uint32_t i) { return (i >> 16) & 0x1F; }
    static uint32_t Rd(uint32_t i) { return (i >> 11) & 0x1F; }
    static uint32_t Shamt(uint32_t i) { return (i >> 6) & 0x1F; }
    static uint32_t Func(uint32_t i) { return i & 0x3F; }
    static uint32_t Primary(uint32_t i) { return (i >> 26) & 0x3F; }
    static int16_t Imm16(uint32_t i) { return int16_t(i & 0xFFFF); }
    static uint16_t Imm16u(uint32_t i) { return uint16_t(i & 0xFFFF); }
    static uint32_t Target(uint32_t i) { return (i & 0x03FFFFFF) << 2; }

    void DoBranch(bool taken, int32_t offset);
    void DoBranchLikely(bool taken, int32_t offset);

    void ExecuteLwl(uint32_t rt, uint64_t addr);
    void ExecuteLwr(uint32_t rt, uint64_t addr);
    void ExecuteSwl(uint32_t rt, uint64_t addr);
    void ExecuteSwr(uint32_t rt, uint64_t addr);
    void ExecuteLdl(uint32_t rt, uint64_t addr);
    void ExecuteLdr(uint32_t rt, uint64_t addr);
    void ExecuteSdl(uint32_t rt, uint64_t addr);
    void ExecuteSdr(uint32_t rt, uint64_t addr);
};

}
