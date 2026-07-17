#include "R4300i.hpp"
#include "../Memory/Bus.hpp"
#include <sstream>
#include <iomanip>
#include <cmath>
#include <cstring>

namespace NovaN64 {

std::string EmulationException::ToHex(uint64_t v) {
    std::ostringstream ss;
    ss << std::hex << std::setw(16) << std::setfill('0') << v;
    return ss.str();
}

R4300i::R4300i(Bus& bus) : bus_(bus) { Reset(); }

void R4300i::Reset() { regs_.Reset(); }

static int64_t SignExtend32(uint32_t v) { return int64_t(int32_t(v)); }

uint32_t R4300i::ReadPhysical32(uint64_t va) {
    bool ok;
    uint32_t pa = Bus::TranslateAddress(va, ok);
    if (!ok) {
        if (!TranslateWithTlb(va, pa)) {
            RaiseException(EXC_TLBL, true, uint32_t(va));
        }
    }
    return bus_.Read32(pa);
}
void R4300i::WritePhysical32(uint64_t va, uint32_t value) {
    bool ok;
    uint32_t pa = Bus::TranslateAddress(va, ok);
    if (!ok) {
        if (!TranslateWithTlb(va, pa)) {
            RaiseException(EXC_TLBS, true, uint32_t(va));
        }
    }
    bus_.Write32(pa, value);
}
uint64_t R4300i::ReadPhysical64(uint64_t va) {
    uint32_t hi = ReadPhysical32(va);
    uint32_t lo = ReadPhysical32(va + 4);
    return (uint64_t(hi) << 32) | uint64_t(lo);
}
void R4300i::WritePhysical64(uint64_t va, uint64_t value) {
    WritePhysical32(va, uint32_t(value >> 32));
    WritePhysical32(va + 4, uint32_t(value));
}
uint8_t R4300i::ReadPhysical8(uint64_t va) {
    bool ok;
    uint32_t pa = Bus::TranslateAddress(va, ok);
    if (!ok) {
        if (!TranslateWithTlb(va, pa)) {
            RaiseException(EXC_TLBL, true, uint32_t(va));
        }
    }
    return bus_.Read8(pa);
}
void R4300i::WritePhysical8(uint64_t va, uint8_t value) {
    bool ok;
    uint32_t pa = Bus::TranslateAddress(va, ok);
    if (!ok) {
        if (!TranslateWithTlb(va, pa)) {
            RaiseException(EXC_TLBS, true, uint32_t(va));
        }
    }
    bus_.Write8(pa, value);
}
uint16_t R4300i::ReadPhysical16(uint64_t va) {
    bool ok;
    uint32_t pa = Bus::TranslateAddress(va, ok);
    if (!ok) {
        if (!TranslateWithTlb(va, pa)) {
            RaiseException(EXC_TLBL, true, uint32_t(va));
        }
    }
    return bus_.Read16(pa);
}
void R4300i::WritePhysical16(uint64_t va, uint16_t value) {
    bool ok;
    uint32_t pa = Bus::TranslateAddress(va, ok);
    if (!ok) {
        if (!TranslateWithTlb(va, pa)) {
            RaiseException(EXC_TLBS, true, uint32_t(va));
        }
    }
    bus_.Write16(pa, value);
}

void R4300i::RaiseException(uint32_t excCode, bool isTlbRefill, uint32_t badVAddr) {
    bool inDelaySlot = (regs_.npc != regs_.pc + 4) && (regs_.pc != regs_.npc);
    uint32_t epcValue = uint32_t(regs_.pc);

    uint32_t cause = regs_.cop0[COP0_CAUSE];
    cause &= ~uint32_t(0x7C);
    cause |= (excCode << 2);
    if (inDelaySlot) cause |= 0x80000000;
    else cause &= ~uint32_t(0x80000000);
    regs_.cop0[COP0_CAUSE] = cause;

    regs_.cop0[COP0_EPC] = inDelaySlot ? epcValue - 4 : epcValue;
    regs_.cop0[COP0_BADVADDR] = badVAddr;
    regs_.cop0[COP0_STATUS] |= 0x2;

    uint64_t vector = (isTlbRefill && !(regs_.cop0[COP0_STATUS] & 0x2))
        ? 0xFFFFFFFF80000000ULL
        : 0xFFFFFFFF80000180ULL;

    regs_.pc = vector;
    regs_.npc = vector + 4;

    throw CpuExceptionTaken();
}

void R4300i::CheckPendingInterrupts() {
    uint32_t status = regs_.cop0[COP0_STATUS];
    bool ie = (status & 0x1) != 0;
    bool exl = (status & 0x2) != 0;
    if (!ie || exl) return;

    uint32_t pending = bus_.GetPendingInterrupts() != 0 ? 0x0400 : 0;
    uint32_t cause = regs_.cop0[COP0_CAUSE];
    cause = (cause & ~uint32_t(0x0400)) | pending;
    regs_.cop0[COP0_CAUSE] = cause;

    uint32_t im = (status >> 8) & 0xFF;
    uint32_t ip = (cause >> 8) & 0xFF;
    if ((im & ip) != 0) {
        RaiseException(EXC_INT, false, 0);
    }
}

uint32_t R4300i::FetchOpcode() {
    uint64_t fetchAddr = regs_.pc;
    uint32_t instr = ReadPhysical32(fetchAddr);
    regs_.pc = regs_.npc;
    regs_.npc = regs_.pc + 4;
    return instr;
}

void R4300i::DoBranch(bool taken, int32_t offsetWords) {
    if (taken) {
        regs_.npc = uint64_t(int64_t(regs_.pc) + (int64_t(offsetWords) << 2));
    }
}

void R4300i::DoBranchLikely(bool taken, int32_t offsetWords) {
    if (taken) {
        regs_.npc = uint64_t(int64_t(regs_.pc) + (int64_t(offsetWords) << 2));
    } else {
        regs_.pc = regs_.npc;
        regs_.npc = regs_.pc + 4;
    }
}

uint32_t R4300i::Step() {
    try {
        CheckPendingInterrupts();
        uint32_t opcode = FetchOpcode();
        Execute(opcode);
    } catch (const CpuExceptionTaken&) {
    }
    return 1;
}

void R4300i::Execute(uint32_t instr) {
    uint32_t primary = Primary(instr);
    uint32_t rs = Rs(instr), rt = Rt(instr);
    int16_t imm = Imm16(instr);
    uint16_t immu = Imm16u(instr);

    switch (primary) {
        case 0x00: ExecuteSpecial(instr); return;
        case 0x01: ExecuteRegimm(instr); return;
        case 0x02: regs_.npc = uint64_t((regs_.pc & ~uint64_t(0x0FFFFFFF)) | Target(instr)); return;
        case 0x03: regs_.Set(31, regs_.pc + 4); regs_.npc = uint64_t((regs_.pc & ~uint64_t(0x0FFFFFFF)) | Target(instr)); return;
        case 0x04: DoBranch(regs_.Get(rs) == regs_.Get(rt), imm); return;
        case 0x05: DoBranch(regs_.Get(rs) != regs_.Get(rt), imm); return;
        case 0x06: DoBranch(int64_t(regs_.Get(rs)) <= 0, imm); return;
        case 0x07: DoBranch(int64_t(regs_.Get(rs)) > 0, imm); return;
        case 0x08: {
            int64_t a = int64_t(int32_t(regs_.Get(rs)));
            int64_t result = a + imm;
            if (result > INT32_MAX || result < INT32_MIN)
                RaiseException(EXC_OV, false, 0);
            regs_.Set(rt, uint64_t(SignExtend32(uint32_t(result))));
            return;
        }
        case 0x09: regs_.Set(rt, uint64_t(SignExtend32(uint32_t(int32_t(regs_.Get(rs)) + imm)))); return;
        case 0x0A: regs_.Set(rt, uint64_t(int64_t(regs_.Get(rs)) < int64_t(imm) ? 1 : 0)); return;
        case 0x0B: regs_.Set(rt, regs_.Get(rs) < uint64_t(int64_t(imm)) ? 1 : 0); return;
        case 0x0C: regs_.Set(rt, regs_.Get(rs) & uint64_t(immu)); return;
        case 0x0D: regs_.Set(rt, regs_.Get(rs) | uint64_t(immu)); return;
        case 0x0E: regs_.Set(rt, regs_.Get(rs) ^ uint64_t(immu)); return;
        case 0x0F: regs_.Set(rt, uint64_t(SignExtend32(uint32_t(immu) << 16))); return;
        case 0x10: ExecuteCop0(instr); return;
        case 0x11: ExecuteCop1(instr); return;
        case 0x14: DoBranchLikely(regs_.Get(rs) == regs_.Get(rt), imm); return;
        case 0x15: DoBranchLikely(regs_.Get(rs) != regs_.Get(rt), imm); return;
        case 0x16: DoBranchLikely(int64_t(regs_.Get(rs)) <= 0, imm); return;
        case 0x17: DoBranchLikely(int64_t(regs_.Get(rs)) > 0, imm); return;
        case 0x18: {
            int64_t a = int64_t(regs_.Get(rs));
            __int128 result = __int128(a) + __int128(imm);
            if (result > INT64_MAX || result < INT64_MIN)
                RaiseException(EXC_OV, false, 0);
            regs_.Set(rt, uint64_t(int64_t(result)));
            return;
        }
        case 0x19: regs_.Set(rt, regs_.Get(rs) + uint64_t(int64_t(imm))); return;
        case 0x1A: ExecuteLdl(rt, regs_.Get(rs) + uint64_t(int64_t(imm))); return;
        case 0x1B: ExecuteLdr(rt, regs_.Get(rs) + uint64_t(int64_t(imm))); return;
        case 0x20: regs_.Set(rt, uint64_t(int64_t(int8_t(ReadPhysical8(regs_.Get(rs) + uint64_t(int64_t(imm))))))); return;
        case 0x21: regs_.Set(rt, uint64_t(int64_t(int16_t(ReadPhysical16(regs_.Get(rs) + uint64_t(int64_t(imm))))))); return;
        case 0x22: ExecuteLwl(rt, regs_.Get(rs) + uint64_t(int64_t(imm))); return;
        case 0x26: ExecuteLwr(rt, regs_.Get(rs) + uint64_t(int64_t(imm))); return;
        case 0x23: regs_.Set(rt, uint64_t(SignExtend32(ReadPhysical32(regs_.Get(rs) + uint64_t(int64_t(imm)))))); return;
        case 0x24: regs_.Set(rt, uint64_t(ReadPhysical8(regs_.Get(rs) + uint64_t(int64_t(imm))))); return;
        case 0x25: regs_.Set(rt, uint64_t(ReadPhysical16(regs_.Get(rs) + uint64_t(int64_t(imm))))); return;
        case 0x27: regs_.Set(rt, uint64_t(ReadPhysical32(regs_.Get(rs) + uint64_t(int64_t(imm))))); return;
        case 0x28: WritePhysical8(regs_.Get(rs) + uint64_t(int64_t(imm)), uint8_t(regs_.Get(rt))); return;
        case 0x29: WritePhysical16(regs_.Get(rs) + uint64_t(int64_t(imm)), uint16_t(regs_.Get(rt))); return;
        case 0x2A: ExecuteSwl(rt, regs_.Get(rs) + uint64_t(int64_t(imm))); return;
        case 0x2E: ExecuteSwr(rt, regs_.Get(rs) + uint64_t(int64_t(imm))); return;
        case 0x2B: WritePhysical32(regs_.Get(rs) + uint64_t(int64_t(imm)), uint32_t(regs_.Get(rt))); return;
        case 0x2C: ExecuteSdl(rt, regs_.Get(rs) + uint64_t(int64_t(imm))); return;
        case 0x2D: ExecuteSdr(rt, regs_.Get(rs) + uint64_t(int64_t(imm))); return;
        case 0x2F: return;
        case 0x30: regs_.Set(rt, uint64_t(SignExtend32(ReadPhysical32(regs_.Get(rs) + uint64_t(int64_t(imm)))))); return;
        case 0x31: fpr_[rt] = ReadPhysical32(regs_.Get(rs) + uint64_t(int64_t(imm))); return;
        case 0x35: {
            uint64_t v = ReadPhysical64(regs_.Get(rs) + uint64_t(int64_t(imm)));
            fpr_[rt] = uint32_t(v);
            fpr_[rt + 1] = uint32_t(v >> 32);
            return;
        }
        case 0x39: WritePhysical32(regs_.Get(rs) + uint64_t(int64_t(imm)), fpr_[rt]); return;
        case 0x3D: {
            uint64_t v = (uint64_t(fpr_[rt + 1]) << 32) | uint64_t(fpr_[rt]);
            WritePhysical64(regs_.Get(rs) + uint64_t(int64_t(imm)), v);
            return;
        }
        case 0x34: regs_.Set(rt, ReadPhysical64(regs_.Get(rs) + uint64_t(int64_t(imm)))); return;
        case 0x37: regs_.Set(rt, ReadPhysical64(regs_.Get(rs) + uint64_t(int64_t(imm)))); return;
        case 0x38: WritePhysical32(regs_.Get(rs) + uint64_t(int64_t(imm)), uint32_t(regs_.Get(rt))); regs_.Set(rt, 1); return;
        case 0x3F: WritePhysical64(regs_.Get(rs) + uint64_t(int64_t(imm)), regs_.Get(rt)); return;
        default:
            throw EmulationException("Unknown primary opcode 0x" + std::to_string(primary), regs_.pc);
    }
}

void R4300i::ExecuteSpecial(uint32_t instr) {
    uint32_t rs = Rs(instr), rt = Rt(instr), rd = Rd(instr), shamt = Shamt(instr);
    uint32_t func = Func(instr);

    switch (func) {
        case 0x00: regs_.Set(rd, uint64_t(SignExtend32(uint32_t(regs_.Get(rt)) << shamt))); return;
        case 0x02: regs_.Set(rd, uint64_t(SignExtend32(uint32_t(regs_.Get(rt)) >> shamt))); return;
        case 0x03: regs_.Set(rd, uint64_t(SignExtend32(uint32_t(int32_t(regs_.Get(rt)) >> shamt)))); return;
        case 0x04: regs_.Set(rd, uint64_t(SignExtend32(uint32_t(regs_.Get(rt)) << (regs_.Get(rs) & 0x1F)))); return;
        case 0x06: regs_.Set(rd, uint64_t(SignExtend32(uint32_t(regs_.Get(rt)) >> (regs_.Get(rs) & 0x1F)))); return;
        case 0x07: regs_.Set(rd, uint64_t(SignExtend32(uint32_t(int32_t(regs_.Get(rt)) >> (regs_.Get(rs) & 0x1F))))); return;
        case 0x08: regs_.npc = regs_.Get(rs); return;
        case 0x09: { uint64_t target = regs_.Get(rs); regs_.Set(rd, regs_.pc + 4); regs_.npc = target; return; }
        case 0x0C: throw EmulationException("SYSCALL not implemented (no HLE OS layer yet)", regs_.pc);
        case 0x0D: throw EmulationException("BREAK not implemented", regs_.pc);
        case 0x0F: return;
        case 0x10: regs_.Set(rd, regs_.hi); return;
        case 0x11: regs_.hi = regs_.Get(rs); return;
        case 0x12: regs_.Set(rd, regs_.lo); return;
        case 0x13: regs_.lo = regs_.Get(rs); return;
        case 0x14: regs_.Set(rd, regs_.Get(rt) << (regs_.Get(rs) & 0x3F)); return;
        case 0x16: regs_.Set(rd, regs_.Get(rt) >> (regs_.Get(rs) & 0x3F)); return;
        case 0x17: regs_.Set(rd, uint64_t(int64_t(regs_.Get(rt)) >> (regs_.Get(rs) & 0x3F))); return;
        case 0x18: {
            int64_t product = int64_t(int32_t(regs_.Get(rs))) * int64_t(int32_t(regs_.Get(rt)));
            regs_.lo = uint64_t(SignExtend32(uint32_t(product)));
            regs_.hi = uint64_t(SignExtend32(uint32_t(product >> 32)));
            return;
        }
        case 0x19: {
            uint64_t product = uint64_t(uint32_t(regs_.Get(rs))) * uint64_t(uint32_t(regs_.Get(rt)));
            regs_.lo = uint64_t(SignExtend32(uint32_t(product)));
            regs_.hi = uint64_t(SignExtend32(uint32_t(product >> 32)));
            return;
        }
        case 0x1A: {
            int32_t a = int32_t(regs_.Get(rs)), b = int32_t(regs_.Get(rt));
            if (b == 0) { regs_.lo = 0; regs_.hi = uint64_t(SignExtend32(uint32_t(a))); return; }
            regs_.lo = uint64_t(SignExtend32(uint32_t(a / b)));
            regs_.hi = uint64_t(SignExtend32(uint32_t(a % b)));
            return;
        }
        case 0x1B: {
            uint32_t a = uint32_t(regs_.Get(rs)), b = uint32_t(regs_.Get(rt));
            if (b == 0) { regs_.lo = 0xFFFFFFFFFFFFFFFFull; regs_.hi = uint64_t(SignExtend32(a)); return; }
            regs_.lo = uint64_t(SignExtend32(a / b));
            regs_.hi = uint64_t(SignExtend32(a % b));
            return;
        }
        case 0x1C: {
            __int128 product = __int128(int64_t(regs_.Get(rs))) * __int128(int64_t(regs_.Get(rt)));
            regs_.lo = uint64_t(product);
            regs_.hi = uint64_t(product >> 64);
            return;
        }
        case 0x1D: {
            unsigned __int128 product = (unsigned __int128)(regs_.Get(rs)) * (unsigned __int128)(regs_.Get(rt));
            regs_.lo = uint64_t(product);
            regs_.hi = uint64_t(product >> 64);
            return;
        }
        case 0x1E: {
            int64_t a = int64_t(regs_.Get(rs)), b = int64_t(regs_.Get(rt));
            if (b == 0) { regs_.lo = 0; regs_.hi = uint64_t(a); return; }
            regs_.lo = uint64_t(a / b);
            regs_.hi = uint64_t(a % b);
            return;
        }
        case 0x1F: {
            uint64_t a = regs_.Get(rs), b = regs_.Get(rt);
            if (b == 0) { regs_.lo = 0xFFFFFFFFFFFFFFFFull; regs_.hi = a; return; }
            regs_.lo = a / b;
            regs_.hi = a % b;
            return;
        }
        case 0x20: {
            int64_t a = int64_t(int32_t(regs_.Get(rs))), b = int64_t(int32_t(regs_.Get(rt)));
            int64_t result = a + b;
            if (result > INT32_MAX || result < INT32_MIN)
                RaiseException(EXC_OV, false, 0);
            regs_.Set(rd, uint64_t(SignExtend32(uint32_t(result))));
            return;
        }
        case 0x21: regs_.Set(rd, uint64_t(SignExtend32(uint32_t(regs_.Get(rs)) + uint32_t(regs_.Get(rt))))); return;
        case 0x22: {
            int64_t a = int64_t(int32_t(regs_.Get(rs))), b = int64_t(int32_t(regs_.Get(rt)));
            int64_t result = a - b;
            if (result > INT32_MAX || result < INT32_MIN)
                RaiseException(EXC_OV, false, 0);
            regs_.Set(rd, uint64_t(SignExtend32(uint32_t(result))));
            return;
        }
        case 0x23: regs_.Set(rd, uint64_t(SignExtend32(uint32_t(regs_.Get(rs)) - uint32_t(regs_.Get(rt))))); return;
        case 0x24: regs_.Set(rd, regs_.Get(rs) & regs_.Get(rt)); return;
        case 0x25: regs_.Set(rd, regs_.Get(rs) | regs_.Get(rt)); return;
        case 0x26: regs_.Set(rd, regs_.Get(rs) ^ regs_.Get(rt)); return;
        case 0x27: regs_.Set(rd, ~(regs_.Get(rs) | regs_.Get(rt))); return;
        case 0x2A: regs_.Set(rd, int64_t(regs_.Get(rs)) < int64_t(regs_.Get(rt)) ? 1 : 0); return;
        case 0x2B: regs_.Set(rd, regs_.Get(rs) < regs_.Get(rt) ? 1 : 0); return;
        case 0x2C: {
            int64_t a = int64_t(regs_.Get(rs)), b = int64_t(regs_.Get(rt));
            __int128 result = __int128(a) + __int128(b);
            if (result > INT64_MAX || result < INT64_MIN)
                RaiseException(EXC_OV, false, 0);
            regs_.Set(rd, uint64_t(int64_t(result)));
            return;
        }
        case 0x2D: regs_.Set(rd, regs_.Get(rs) + regs_.Get(rt)); return;
        case 0x2E: {
            int64_t a = int64_t(regs_.Get(rs)), b = int64_t(regs_.Get(rt));
            __int128 result = __int128(a) - __int128(b);
            if (result > INT64_MAX || result < INT64_MIN)
                RaiseException(EXC_OV, false, 0);
            regs_.Set(rd, uint64_t(int64_t(result)));
            return;
        }
        case 0x2F: regs_.Set(rd, regs_.Get(rs) - regs_.Get(rt)); return;
        case 0x38: regs_.Set(rd, regs_.Get(rt) << shamt); return;
        case 0x3A: regs_.Set(rd, regs_.Get(rt) >> shamt); return;
        case 0x3B: regs_.Set(rd, uint64_t(int64_t(regs_.Get(rt)) >> shamt)); return;
        case 0x3C: regs_.Set(rd, regs_.Get(rt) << (shamt + 32)); return;
        case 0x3E: regs_.Set(rd, regs_.Get(rt) >> (shamt + 32)); return;
        case 0x3F: regs_.Set(rd, uint64_t(int64_t(regs_.Get(rt)) >> (shamt + 32))); return;
        default:
            throw EmulationException("Unknown SPECIAL func 0x" + std::to_string(func), regs_.pc);
    }
}

void R4300i::ExecuteRegimm(uint32_t instr) {
    uint32_t rs = Rs(instr), rt = Rt(instr);
    int16_t imm = Imm16(instr);
    int64_t sVal = int64_t(regs_.Get(rs));

    switch (rt) {
        case 0x00: DoBranch(sVal < 0, imm); return;
        case 0x01: DoBranch(sVal >= 0, imm); return;
        case 0x02: DoBranchLikely(sVal < 0, imm); return;
        case 0x03: DoBranchLikely(sVal >= 0, imm); return;
        case 0x10: regs_.Set(31, regs_.pc + 4); DoBranch(sVal < 0, imm); return;
        case 0x11: regs_.Set(31, regs_.pc + 4); DoBranch(sVal >= 0, imm); return;
        case 0x12: regs_.Set(31, regs_.pc + 4); DoBranchLikely(sVal < 0, imm); return;
        case 0x13: regs_.Set(31, regs_.pc + 4); DoBranchLikely(sVal >= 0, imm); return;
        default:
            throw EmulationException("Unknown REGIMM rt 0x" + std::to_string(rt), regs_.pc);
    }
}

void R4300i::ExecuteCop0(uint32_t instr) {
    uint32_t rs = Rs(instr), rt = Rt(instr), rd = Rd(instr);
    switch (rs) {
        case 0x00: regs_.Set(rt, uint64_t(SignExtend32(regs_.cop0[rd]))); return;
        case 0x04: regs_.cop0[rd] = uint32_t(regs_.Get(rt)); return;
        default: {
            uint32_t funct = Func(instr);
            switch (funct) {
                case 0x01: ExecuteTlbr(); return;
                case 0x02: ExecuteTlbwi(); return;
                case 0x06: ExecuteTlbwr(); return;
                case 0x08: ExecuteTlbp(); return;
                case 0x18: {
                    regs_.cop0[COP0_STATUS] &= ~uint32_t(0x2);
                    uint64_t returnAddr = uint64_t(regs_.cop0[COP0_EPC]);
                    regs_.pc = returnAddr;
                    regs_.npc = returnAddr + 4;
                    return;
                }
                default: throw EmulationException("Unknown COP0 CO-group funct 0x" + std::to_string(funct), regs_.pc);
            }
        }
    }
}

void R4300i::Serialize(std::ostream& out) const {
    out.write(reinterpret_cast<const char*>(regs_.gpr.data()), std::streamsize(regs_.gpr.size() * sizeof(uint64_t)));
    out.write(reinterpret_cast<const char*>(&regs_.pc), sizeof(regs_.pc));
    out.write(reinterpret_cast<const char*>(&regs_.npc), sizeof(regs_.npc));
    out.write(reinterpret_cast<const char*>(&regs_.hi), sizeof(regs_.hi));
    out.write(reinterpret_cast<const char*>(&regs_.lo), sizeof(regs_.lo));
    out.write(reinterpret_cast<const char*>(regs_.cop0.data()), std::streamsize(regs_.cop0.size() * sizeof(uint32_t)));
    out.write(reinterpret_cast<const char*>(fpr_.data()), std::streamsize(fpr_.size() * sizeof(uint32_t)));
    out.write(reinterpret_cast<const char*>(&fcr31_), sizeof(fcr31_));
    out.write(reinterpret_cast<const char*>(tlb_.data()), std::streamsize(tlb_.size() * sizeof(TlbEntry)));
}

void R4300i::Deserialize(std::istream& in) {
    in.read(reinterpret_cast<char*>(regs_.gpr.data()), std::streamsize(regs_.gpr.size() * sizeof(uint64_t)));
    in.read(reinterpret_cast<char*>(&regs_.pc), sizeof(regs_.pc));
    in.read(reinterpret_cast<char*>(&regs_.npc), sizeof(regs_.npc));
    in.read(reinterpret_cast<char*>(&regs_.hi), sizeof(regs_.hi));
    in.read(reinterpret_cast<char*>(&regs_.lo), sizeof(regs_.lo));
    in.read(reinterpret_cast<char*>(regs_.cop0.data()), std::streamsize(regs_.cop0.size() * sizeof(uint32_t)));
    in.read(reinterpret_cast<char*>(fpr_.data()), std::streamsize(fpr_.size() * sizeof(uint32_t)));
    in.read(reinterpret_cast<char*>(&fcr31_), sizeof(fcr31_));
    in.read(reinterpret_cast<char*>(tlb_.data()), std::streamsize(tlb_.size() * sizeof(TlbEntry)));
}

float R4300i::GetFprSingle(int reg) const {
    uint32_t bits = fpr_[reg];
    float f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

void R4300i::SetFprSingle(int reg, float value) {
    uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    fpr_[reg] = bits;
}

double R4300i::GetFprDouble(int reg) const {
    uint64_t bits = (uint64_t(fpr_[reg + 1]) << 32) | uint64_t(fpr_[reg]);
    double d;
    std::memcpy(&d, &bits, sizeof(d));
    return d;
}

void R4300i::SetFprDouble(int reg, double value) {
    uint64_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    fpr_[reg] = uint32_t(bits);
    fpr_[reg + 1] = uint32_t(bits >> 32);
}

void R4300i::ExecuteCop1(uint32_t instr) {
    uint32_t rs = Rs(instr), rt = Rt(instr), rd = Rd(instr);
    uint32_t fmt = rs;

    if (fmt == 0x00) { regs_.Set(rt, uint64_t(int64_t(int32_t(fpr_[rd])))); return; }
    if (fmt == 0x02) { regs_.Set(rt, uint64_t(int64_t(int32_t(fcr31_)))); return; }
    if (fmt == 0x04) { fpr_[rd] = uint32_t(regs_.Get(rt)); return; }
    if (fmt == 0x06) { fcr31_ = uint32_t(regs_.Get(rt)); return; }
    if (fmt == 0x08) {
        bool condTrue = (fcr31_ & 0x800000) != 0;
        bool likely = (rt & 0x2) != 0;
        bool wantTrue = (rt & 0x1) != 0;
        bool taken = (wantTrue == condTrue);
        int16_t imm = Imm16(instr);
        if (likely) DoBranchLikely(taken, imm);
        else DoBranch(taken, imm);
        return;
    }

    uint32_t funct = Func(instr);
    uint32_t fs = rd;
    uint32_t ft = rt;
    uint32_t fd = Shamt(instr);

    if (fmt == 0x10) {
        float a = GetFprSingle(fs), b = GetFprSingle(ft);
        switch (funct) {
            case 0x00: SetFprSingle(fd, a + b); return;
            case 0x01: SetFprSingle(fd, a - b); return;
            case 0x02: SetFprSingle(fd, a * b); return;
            case 0x03: SetFprSingle(fd, a / b); return;
            case 0x04: SetFprSingle(fd, std::sqrt(a)); return;
            case 0x05: SetFprSingle(fd, std::fabs(a)); return;
            case 0x06: SetFprSingle(fd, a); return;
            case 0x07: SetFprSingle(fd, -a); return;
            case 0x0C: fpr_[fd] = uint32_t(int32_t(a)); return;
            case 0x21: SetFprDouble(fd, double(a)); return;
            case 0x24: fpr_[fd] = uint32_t(int32_t(a)); return;
            default:
                if (funct >= 0x30) {
                    bool result = false;
                    switch (funct & 0xF) {
                        case 0x2: result = (a == b); break;
                        case 0x4: result = (a < b); break;
                        case 0x6: result = (a <= b); break;
                        case 0x1: result = std::isunordered(a, b); break;
                        default: result = false; break;
                    }
                    if (result) fcr31_ |= 0x800000; else fcr31_ &= ~0x800000u;
                    return;
                }
                throw EmulationException("Unimplemented COP1.S funct 0x" + std::to_string(funct), regs_.pc);
        }
    }

    if (fmt == 0x11) {
        double a = GetFprDouble(fs), b = GetFprDouble(ft);
        switch (funct) {
            case 0x00: SetFprDouble(fd, a + b); return;
            case 0x01: SetFprDouble(fd, a - b); return;
            case 0x02: SetFprDouble(fd, a * b); return;
            case 0x03: SetFprDouble(fd, a / b); return;
            case 0x04: SetFprDouble(fd, std::sqrt(a)); return;
            case 0x05: SetFprDouble(fd, std::fabs(a)); return;
            case 0x06: SetFprDouble(fd, a); return;
            case 0x07: SetFprDouble(fd, -a); return;
            case 0x0C: { int32_t v = int32_t(a); fpr_[fd] = uint32_t(v); return; }
            case 0x20: SetFprSingle(fd, float(a)); return;
            case 0x24: { int32_t v = int32_t(a); fpr_[fd] = uint32_t(v); return; }
            default:
                if (funct >= 0x30) {
                    bool result = false;
                    switch (funct & 0xF) {
                        case 0x2: result = (a == b); break;
                        case 0x4: result = (a < b); break;
                        case 0x6: result = (a <= b); break;
                        case 0x1: result = std::isunordered(a, b); break;
                        default: result = false; break;
                    }
                    if (result) fcr31_ |= 0x800000; else fcr31_ &= ~0x800000u;
                    return;
                }
                throw EmulationException("Unimplemented COP1.D funct 0x" + std::to_string(funct), regs_.pc);
        }
    }

    if (fmt == 0x14) {
        int32_t iv = int32_t(fpr_[fs]);
        switch (funct) {
            case 0x20: SetFprSingle(fd, float(iv)); return;
            case 0x21: SetFprDouble(fd, double(iv)); return;
            default: throw EmulationException("Unimplemented COP1.W funct 0x" + std::to_string(funct), regs_.pc);
        }
    }

    throw EmulationException("Unimplemented COP1 fmt 0x" + std::to_string(fmt), regs_.pc);
}

}

namespace NovaN64 {

void R4300i::ExecuteLwl(uint32_t rt, uint64_t addr) {
    uint64_t aligned = addr & ~uint64_t(3);
    uint32_t byte = uint32_t(addr & 3);
    uint32_t word = ReadPhysical32(aligned);
    uint32_t shift = byte * 8;
    uint32_t loaded = word << shift;
    uint32_t keepMask = (1u << shift) - 1u;
    uint32_t oldVal = uint32_t(regs_.Get(rt));
    uint32_t result = (oldVal & keepMask) | loaded;
    regs_.Set(rt, uint64_t(SignExtend32(result)));
}

void R4300i::ExecuteLwr(uint32_t rt, uint64_t addr) {
    uint64_t aligned = addr & ~uint64_t(3);
    uint32_t byte = uint32_t(addr & 3);
    uint32_t word = ReadPhysical32(aligned);
    uint32_t shift = (3 - byte) * 8;
    uint32_t loaded = word >> shift;
    uint32_t keepMask = (byte == 3) ? 0u : (0xFFFFFFFFu << ((byte + 1) * 8));
    uint32_t oldVal = uint32_t(regs_.Get(rt));
    uint32_t result = (oldVal & keepMask) | loaded;
    regs_.Set(rt, uint64_t(SignExtend32(result)));
}

void R4300i::ExecuteSwl(uint32_t rt, uint64_t addr) {
    uint64_t aligned = addr & ~uint64_t(3);
    uint32_t byte = uint32_t(addr & 3);
    uint32_t existing = ReadPhysical32(aligned);
    uint32_t shift = byte * 8;
    uint32_t rtVal = uint32_t(regs_.Get(rt));
    uint32_t keepMask = (byte == 0) ? 0u : (0xFFFFFFFFu << ((4 - byte) * 8));
    uint32_t newWord = (existing & keepMask) | ((rtVal >> shift) & ~keepMask);
    WritePhysical32(aligned, newWord);
}

void R4300i::ExecuteSwr(uint32_t rt, uint64_t addr) {
    uint64_t aligned = addr & ~uint64_t(3);
    uint32_t byte = uint32_t(addr & 3);
    uint32_t existing = ReadPhysical32(aligned);
    uint32_t shift = (3 - byte) * 8;
    uint32_t rtVal = uint32_t(regs_.Get(rt));
    uint32_t keepMask = (byte == 3) ? 0u : (0xFFFFFFFFu >> ((byte + 1) * 8));
    uint32_t newWord = (existing & keepMask) | ((rtVal << shift) & ~keepMask);
    WritePhysical32(aligned, newWord);
}

void R4300i::ExecuteLdl(uint32_t rt, uint64_t addr) {
    uint64_t aligned = addr & ~uint64_t(7);
    uint32_t byte = uint32_t(addr & 7);
    uint64_t word = ReadPhysical64(aligned);
    uint32_t shift = byte * 8;
    uint64_t loaded = word << shift;
    uint64_t keepMask = (uint64_t(1) << shift) - 1u;
    uint64_t oldVal = regs_.Get(rt);
    regs_.Set(rt, (oldVal & keepMask) | loaded);
}

void R4300i::ExecuteLdr(uint32_t rt, uint64_t addr) {
    uint64_t aligned = addr & ~uint64_t(7);
    uint32_t byte = uint32_t(addr & 7);
    uint64_t word = ReadPhysical64(aligned);
    uint32_t shift = (7 - byte) * 8;
    uint64_t loaded = word >> shift;
    uint64_t keepMask = (byte == 7) ? 0ull : (0xFFFFFFFFFFFFFFFFull << ((byte + 1) * 8));
    uint64_t oldVal = regs_.Get(rt);
    regs_.Set(rt, (oldVal & keepMask) | loaded);
}

void R4300i::ExecuteSdl(uint32_t rt, uint64_t addr) {
    uint64_t aligned = addr & ~uint64_t(7);
    uint32_t byte = uint32_t(addr & 7);
    uint64_t existing = ReadPhysical64(aligned);
    uint32_t shift = byte * 8;
    uint64_t rtVal = regs_.Get(rt);
    uint64_t keepMask = (byte == 0) ? 0ull : (0xFFFFFFFFFFFFFFFFull << ((8 - byte) * 8));
    uint64_t newWord = (existing & keepMask) | ((rtVal >> shift) & ~keepMask);
    WritePhysical64(aligned, newWord);
}

void R4300i::ExecuteSdr(uint32_t rt, uint64_t addr) {
    uint64_t aligned = addr & ~uint64_t(7);
    uint32_t byte = uint32_t(addr & 7);
    uint64_t existing = ReadPhysical64(aligned);
    uint32_t shift = (7 - byte) * 8;
    uint64_t rtVal = regs_.Get(rt);
    uint64_t keepMask = (byte == 7) ? 0ull : (0xFFFFFFFFFFFFFFFFull >> ((byte + 1) * 8));
    uint64_t newWord = (existing & keepMask) | ((rtVal << shift) & ~keepMask);
    WritePhysical64(aligned, newWord);
}

}

namespace NovaN64 {

static constexpr int COP0_INDEX = 0;
static constexpr int COP0_RANDOM = 1;
static constexpr int COP0_ENTRYLO0 = 2;
static constexpr int COP0_ENTRYLO1 = 3;
static constexpr int COP0_PAGEMASK = 5;
static constexpr int COP0_WIRED = 6;
static constexpr int COP0_ENTRYHI = 10;

bool R4300i::TranslateWithTlb(uint64_t va, uint32_t& physicalOut) {
    uint32_t va32 = uint32_t(va);
    uint32_t pageNum = va32 >> 12;
    uint32_t vpn2 = pageNum >> 1;
    bool oddPage = (pageNum & 1) != 0;
    uint32_t asid = regs_.cop0[COP0_ENTRYHI] & 0xFF;

    for (const auto& entry : tlb_) {
        if (!entry.valid) continue;
        uint32_t entryVpn2 = entry.entryHi >> 13;
        uint32_t entryAsid = entry.entryHi & 0xFF;
        bool global = ((entry.entryLo0 & 0x1) != 0) && ((entry.entryLo1 & 0x1) != 0);
        if (entryVpn2 != vpn2) continue;
        if (!global && entryAsid != asid) continue;

        uint32_t lo = oddPage ? entry.entryLo1 : entry.entryLo0;
        bool loValid = (lo & 0x2) != 0;
        if (!loValid) return false;

        uint32_t pfn = (lo >> 6) & 0xFFFFF;
        uint32_t pageOffset = va32 & 0xFFF;
        physicalOut = ((pfn << 12) | pageOffset) & 0x1FFFFFFF;
        return true;
    }
    return false;
}

void R4300i::ExecuteTlbwi() {
    uint32_t index = regs_.cop0[COP0_INDEX] & 0x1F;
    tlb_[index].entryHi = regs_.cop0[COP0_ENTRYHI];
    tlb_[index].entryLo0 = regs_.cop0[COP0_ENTRYLO0];
    tlb_[index].entryLo1 = regs_.cop0[COP0_ENTRYLO1];
    tlb_[index].pageMask = regs_.cop0[COP0_PAGEMASK];
    tlb_[index].valid = true;
}

void R4300i::ExecuteTlbwr() {
    uint32_t wired = regs_.cop0[COP0_WIRED] & 0x1F;
    uint32_t range = 32 - wired;
    uint32_t index = wired + (range > 0 ? (regs_.cop0[COP0_RANDOM] % range) : 0);
    index &= 0x1F;
    tlb_[index].entryHi = regs_.cop0[COP0_ENTRYHI];
    tlb_[index].entryLo0 = regs_.cop0[COP0_ENTRYLO0];
    tlb_[index].entryLo1 = regs_.cop0[COP0_ENTRYLO1];
    tlb_[index].pageMask = regs_.cop0[COP0_PAGEMASK];
    tlb_[index].valid = true;
}

void R4300i::ExecuteTlbr() {
    uint32_t index = regs_.cop0[COP0_INDEX] & 0x1F;
    regs_.cop0[COP0_ENTRYHI] = tlb_[index].entryHi;
    regs_.cop0[COP0_ENTRYLO0] = tlb_[index].entryLo0;
    regs_.cop0[COP0_ENTRYLO1] = tlb_[index].entryLo1;
    regs_.cop0[COP0_PAGEMASK] = tlb_[index].pageMask;
}

void R4300i::ExecuteTlbp() {
    uint32_t vpn2 = regs_.cop0[COP0_ENTRYHI] >> 13;
    uint32_t asid = regs_.cop0[COP0_ENTRYHI] & 0xFF;
    for (uint32_t i = 0; i < tlb_.size(); i++) {
        if (!tlb_[i].valid) continue;
        uint32_t entryVpn2 = tlb_[i].entryHi >> 13;
        uint32_t entryAsid = tlb_[i].entryHi & 0xFF;
        bool global = ((tlb_[i].entryLo0 & 0x1) != 0) && ((tlb_[i].entryLo1 & 0x1) != 0);
        if (entryVpn2 == vpn2 && (global || entryAsid == asid)) {
            regs_.cop0[COP0_INDEX] = i;
            return;
        }
    }
    regs_.cop0[COP0_INDEX] = 0x80000000;
}

}
