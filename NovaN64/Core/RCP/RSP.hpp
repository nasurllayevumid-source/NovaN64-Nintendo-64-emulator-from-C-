#pragma once
#include <cstdint>
#include <array>
#include <stdexcept>
#include <string>
#include <iostream>

namespace NovaN64 {

class Bus;

class RspException : public std::runtime_error {
public:
    RspException(const std::string& msg, uint32_t pc)
        : std::runtime_error(msg + " (RSP PC=0x" + ToHex(pc) + ")"), pc_(pc) {}
    uint32_t pc() const { return pc_; }
private:
    static std::string ToHex(uint32_t v);
    uint32_t pc_;
};

class RSP {
public:
    explicit RSP(Bus& bus);

    void Reset();
    void SetPC(uint32_t address) { pc_ = address & 0xFFC; npc_ = (pc_ + 4) & 0xFFC; }
    void Step();
    bool IsHalted() const { return halted_; }
    void SetHalted(bool h) { halted_ = h; }

    std::array<uint32_t, 32>& Registers() { return gpr_; }
    uint32_t GetPC() const { return pc_; }

    void Serialize(std::ostream& out) const;
    void Deserialize(std::istream& in);

private:
    std::array<uint32_t, 32> gpr_{};
    uint32_t pc_ = 0;
    uint32_t npc_ = 4;
    bool halted_ = true;
    Bus& bus_;

    struct VectorReg { std::array<int16_t, 8> lane{}; };
    std::array<VectorReg, 32> vpr_{};
    std::array<int64_t, 8> acc_{};
    uint16_t vco_ = 0;
    uint16_t vcc_ = 0;

    void ExecuteCop2(uint32_t instr);
    void ExecuteVectorOp(uint32_t vt, uint32_t vs, uint32_t vd, uint32_t element, uint32_t funct);
    void ExecuteLwc2(uint32_t instr);
    void ExecuteSwc2(uint32_t instr);

    static int16_t Saturate16(int64_t v);
    static void GetVtOperand(const VectorReg& vt, uint32_t element, std::array<int16_t, 8>& out);

    uint32_t Get(uint32_t r) const { return r == 0 ? 0 : gpr_[r]; }
    void Set(uint32_t r, uint32_t v) { if (r != 0) gpr_[r] = v; }

    uint32_t FetchOpcode();
    void Execute(uint32_t instr);
    void ExecuteSpecial(uint32_t instr);
    void ExecuteRegimm(uint32_t instr);

    uint32_t ReadDmem32(uint32_t addr) const;
    void WriteDmem32(uint32_t addr, uint32_t value);
    uint8_t ReadDmem8(uint32_t addr) const;
    void WriteDmem8(uint32_t addr, uint8_t value);
    uint16_t ReadDmem16(uint32_t addr) const;
    void WriteDmem16(uint32_t addr, uint16_t value);

    void DoBranch(bool taken, int16_t offset);

    static uint32_t Rs(uint32_t i) { return (i >> 21) & 0x1F; }
    static uint32_t Rt(uint32_t i) { return (i >> 16) & 0x1F; }
    static uint32_t Rd(uint32_t i) { return (i >> 11) & 0x1F; }
    static uint32_t Shamt(uint32_t i) { return (i >> 6) & 0x1F; }
    static uint32_t Func(uint32_t i) { return i & 0x3F; }
    static uint32_t Primary(uint32_t i) { return (i >> 26) & 0x3F; }
    static int16_t Imm16(uint32_t i) { return int16_t(i & 0xFFFF); }
    static uint16_t Imm16u(uint32_t i) { return uint16_t(i & 0xFFFF); }
    static uint32_t Target(uint32_t i) { return (i & 0x03FFFFFF) << 2; }
};

}
