#include "RSP.hpp"
#include "../Memory/Bus.hpp"
#include <sstream>
#include <iomanip>
#include <cmath>

namespace NovaN64 {

std::string RspException::ToHex(uint32_t v) {
    std::ostringstream ss;
    ss << std::hex << std::setw(4) << std::setfill('0') << v;
    return ss.str();
}

static constexpr uint32_t DMEM_BASE = 0x04000000;
static constexpr uint32_t IMEM_BASE = 0x04001000;

RSP::RSP(Bus& bus) : bus_(bus) { Reset(); }

void RSP::Reset() {
    gpr_.fill(0);
    pc_ = 0;
    npc_ = 4;
    halted_ = true;
}

uint32_t RSP::ReadDmem32(uint32_t addr) const { return bus_.Read32(DMEM_BASE + (addr & 0xFFC)); }
void RSP::WriteDmem32(uint32_t addr, uint32_t value) { bus_.Write32(DMEM_BASE + (addr & 0xFFC), value); }
uint8_t RSP::ReadDmem8(uint32_t addr) const { return bus_.Read8(DMEM_BASE + (addr & 0xFFF)); }
void RSP::WriteDmem8(uint32_t addr, uint8_t value) { bus_.Write8(DMEM_BASE + (addr & 0xFFF), value); }
uint16_t RSP::ReadDmem16(uint32_t addr) const { return bus_.Read16(DMEM_BASE + (addr & 0xFFE)); }
void RSP::WriteDmem16(uint32_t addr, uint16_t value) { bus_.Write16(DMEM_BASE + (addr & 0xFFE), value); }

uint32_t RSP::FetchOpcode() {
    uint32_t fetchAddr = pc_;
    uint32_t instr = bus_.Read32(IMEM_BASE + fetchAddr);
    pc_ = npc_ & 0xFFC;
    npc_ = (pc_ + 4) & 0xFFC;
    return instr;
}

void RSP::DoBranch(bool taken, int16_t offset) {
    if (taken) {
        npc_ = (pc_ + uint32_t(int32_t(offset) << 2)) & 0xFFC;
    }
}

void RSP::Step() {
    if (halted_) return;
    uint32_t instr = FetchOpcode();
    Execute(instr);
}

void RSP::Execute(uint32_t instr) {
    uint32_t primary = Primary(instr);
    uint32_t rs = Rs(instr), rt = Rt(instr);
    int16_t imm = Imm16(instr);
    uint16_t immu = Imm16u(instr);

    switch (primary) {
        case 0x00: ExecuteSpecial(instr); return;
        case 0x01: ExecuteRegimm(instr); return;
        case 0x02: npc_ = Target(instr) & 0xFFC; return;
        case 0x03: Set(31, pc_ + 4); npc_ = Target(instr) & 0xFFC; return;
        case 0x04: DoBranch(Get(rs) == Get(rt), imm); return;
        case 0x05: DoBranch(Get(rs) != Get(rt), imm); return;
        case 0x06: DoBranch(int32_t(Get(rs)) <= 0, imm); return;
        case 0x07: DoBranch(int32_t(Get(rs)) > 0, imm); return;
        case 0x08: case 0x09: Set(rt, Get(rs) + uint32_t(int32_t(imm))); return;
        case 0x0A: Set(rt, int32_t(Get(rs)) < int32_t(imm) ? 1 : 0); return;
        case 0x0B: Set(rt, Get(rs) < uint32_t(int32_t(imm)) ? 1 : 0); return;
        case 0x0C: Set(rt, Get(rs) & uint32_t(immu)); return;
        case 0x0D: Set(rt, Get(rs) | uint32_t(immu)); return;
        case 0x0E: Set(rt, Get(rs) ^ uint32_t(immu)); return;
        case 0x0F: Set(rt, uint32_t(immu) << 16); return;
        case 0x12: ExecuteCop2(instr); return;
        case 0x20: Set(rt, uint32_t(int32_t(int8_t(ReadDmem8(Get(rs) + uint32_t(imm)))))); return;
        case 0x21: Set(rt, uint32_t(int32_t(int16_t(ReadDmem16(Get(rs) + uint32_t(imm)))))); return;
        case 0x23: Set(rt, ReadDmem32(Get(rs) + uint32_t(imm))); return;
        case 0x24: Set(rt, ReadDmem8(Get(rs) + uint32_t(imm))); return;
        case 0x25: Set(rt, ReadDmem16(Get(rs) + uint32_t(imm))); return;
        case 0x28: WriteDmem8(Get(rs) + uint32_t(imm), uint8_t(Get(rt))); return;
        case 0x29: WriteDmem16(Get(rs) + uint32_t(imm), uint16_t(Get(rt))); return;
        case 0x2B: WriteDmem32(Get(rs) + uint32_t(imm), Get(rt)); return;
        case 0x32: ExecuteLwc2(instr); return;
        case 0x3A: ExecuteSwc2(instr); return;
        default:
            throw RspException("Unknown primary opcode 0x" + std::to_string(primary), pc_);
    }
}

void RSP::ExecuteSpecial(uint32_t instr) {
    uint32_t rs = Rs(instr), rt = Rt(instr), rd = Rd(instr), shamt = Shamt(instr);
    uint32_t func = Func(instr);

    switch (func) {
        case 0x00: Set(rd, Get(rt) << shamt); return;
        case 0x02: Set(rd, Get(rt) >> shamt); return;
        case 0x03: Set(rd, uint32_t(int32_t(Get(rt)) >> shamt)); return;
        case 0x04: Set(rd, Get(rt) << (Get(rs) & 0x1F)); return;
        case 0x06: Set(rd, Get(rt) >> (Get(rs) & 0x1F)); return;
        case 0x07: Set(rd, uint32_t(int32_t(Get(rt)) >> (Get(rs) & 0x1F))); return;
        case 0x08: npc_ = Get(rs) & 0xFFC; return;
        case 0x09: Set(rd, pc_ + 4); npc_ = Get(rs) & 0xFFC; return;
        case 0x0D: halted_ = true; return;
        case 0x20: case 0x21: Set(rd, Get(rs) + Get(rt)); return;
        case 0x22: case 0x23: Set(rd, Get(rs) - Get(rt)); return;
        case 0x24: Set(rd, Get(rs) & Get(rt)); return;
        case 0x25: Set(rd, Get(rs) | Get(rt)); return;
        case 0x26: Set(rd, Get(rs) ^ Get(rt)); return;
        case 0x27: Set(rd, ~(Get(rs) | Get(rt))); return;
        case 0x2A: Set(rd, int32_t(Get(rs)) < int32_t(Get(rt)) ? 1 : 0); return;
        case 0x2B: Set(rd, Get(rs) < Get(rt) ? 1 : 0); return;
        default:
            throw RspException("Unknown SPECIAL func 0x" + std::to_string(func), pc_);
    }
}

void RSP::ExecuteRegimm(uint32_t instr) {
    uint32_t rs = Rs(instr), rt = Rt(instr);
    int16_t imm = Imm16(instr);
    int32_t sVal = int32_t(Get(rs));

    switch (rt) {
        case 0x00: DoBranch(sVal < 0, imm); return;
        case 0x01: DoBranch(sVal >= 0, imm); return;
        default:
            throw RspException("Unknown REGIMM rt 0x" + std::to_string(rt), pc_);
    }
}

void RSP::Serialize(std::ostream& out) const {
    out.write(reinterpret_cast<const char*>(gpr_.data()), std::streamsize(gpr_.size() * sizeof(uint32_t)));
    out.write(reinterpret_cast<const char*>(&pc_), sizeof(pc_));
    out.write(reinterpret_cast<const char*>(&npc_), sizeof(npc_));
    out.write(reinterpret_cast<const char*>(&halted_), sizeof(halted_));
    out.write(reinterpret_cast<const char*>(vpr_.data()), std::streamsize(vpr_.size() * sizeof(VectorReg)));
    out.write(reinterpret_cast<const char*>(acc_.data()), std::streamsize(acc_.size() * sizeof(int64_t)));
    out.write(reinterpret_cast<const char*>(&vco_), sizeof(vco_));
    out.write(reinterpret_cast<const char*>(&vcc_), sizeof(vcc_));
}

void RSP::Deserialize(std::istream& in) {
    in.read(reinterpret_cast<char*>(gpr_.data()), std::streamsize(gpr_.size() * sizeof(uint32_t)));
    in.read(reinterpret_cast<char*>(&pc_), sizeof(pc_));
    in.read(reinterpret_cast<char*>(&npc_), sizeof(npc_));
    in.read(reinterpret_cast<char*>(&halted_), sizeof(halted_));
    in.read(reinterpret_cast<char*>(vpr_.data()), std::streamsize(vpr_.size() * sizeof(VectorReg)));
    in.read(reinterpret_cast<char*>(acc_.data()), std::streamsize(acc_.size() * sizeof(int64_t)));
    in.read(reinterpret_cast<char*>(&vco_), sizeof(vco_));
    in.read(reinterpret_cast<char*>(&vcc_), sizeof(vcc_));
}

}

namespace NovaN64 {

int16_t RSP::Saturate16(int64_t v) {
    if (v > 32767) return 32767;
    if (v < -32768) return -32768;
    return int16_t(v);
}

void RSP::GetVtOperand(const VectorReg& vt, uint32_t element, std::array<int16_t, 8>& out) {
    if (element >= 8) {
        out = vt.lane;
        return;
    }
    int16_t broadcastValue = vt.lane[element];
    out.fill(broadcastValue);
}

void RSP::ExecuteCop2(uint32_t instr) {
    uint32_t vt = (instr >> 16) & 0x1F;
    uint32_t vs = (instr >> 11) & 0x1F;
    uint32_t vd = (instr >> 6) & 0x1F;
    uint32_t element = (instr >> 21) & 0xF;
    uint32_t funct = instr & 0x3F;
    ExecuteVectorOp(vt, vs, vd, element, funct);
}

void RSP::ExecuteVectorOp(uint32_t vtIdx, uint32_t vs, uint32_t vd, uint32_t element, uint32_t funct) {
    std::array<int16_t, 8> vt{};
    GetVtOperand(vpr_[vtIdx], element, vt);

    switch (funct) {
        case 0x00:
            for (int i = 0; i < 8; i++) {
                acc_[i] = int64_t(vpr_[vs].lane[i]) * int64_t(vt[i]) * 2;
                vpr_[vd].lane[i] = Saturate16(acc_[i] >> 16);
            }
            return;
        case 0x01:
            for (int i = 0; i < 8; i++) {
                acc_[i] = int64_t(uint16_t(vpr_[vs].lane[i])) * int64_t(uint16_t(vt[i]));
                vpr_[vd].lane[i] = Saturate16(acc_[i] >> 16);
            }
            return;
        case 0x04:
            for (int i = 0; i < 8; i++) {
                acc_[i] = int64_t(uint16_t(vpr_[vs].lane[i])) * int64_t(uint16_t(vt[i]));
                vpr_[vd].lane[i] = Saturate16(acc_[i]);
            }
            return;
        case 0x05:
            for (int i = 0; i < 8; i++) {
                acc_[i] = int64_t(vpr_[vs].lane[i]) * int64_t(uint16_t(vt[i]));
                vpr_[vd].lane[i] = Saturate16(acc_[i] >> 16);
            }
            return;
        case 0x06:
            for (int i = 0; i < 8; i++) {
                acc_[i] = int64_t(vpr_[vs].lane[i]) * int64_t(vt[i]);
                vpr_[vd].lane[i] = Saturate16(acc_[i] >> 16);
            }
            return;
        case 0x0C: {
            uint16_t newVco = 0;
            for (int i = 0; i < 8; i++) {
                int carryIn = (vco_ >> i) & 1;
                int32_t sum = int32_t(vpr_[vs].lane[i]) + int32_t(vt[i]) + carryIn;
                acc_[i] = sum;
                vpr_[vd].lane[i] = Saturate16(sum);
                if (sum > 32767 || sum < -32768) newVco |= uint16_t(1 << i);
            }
            vco_ = newVco;
            return;
        }
        case 0x0D: {
            uint16_t newVco = 0;
            for (int i = 0; i < 8; i++) {
                int borrowIn = (vco_ >> i) & 1;
                int32_t diff = int32_t(vpr_[vs].lane[i]) - int32_t(vt[i]) - borrowIn;
                acc_[i] = diff;
                vpr_[vd].lane[i] = Saturate16(diff);
                if (diff > 32767 || diff < -32768) newVco |= uint16_t(1 << i);
            }
            vco_ = newVco;
            return;
        }
        case 0x10:
            for (int i = 0; i < 8; i++) {
                int16_t v = vpr_[vs].lane[i];
                vpr_[vd].lane[i] = (v == -32768) ? int16_t(32767) : int16_t(v < 0 ? -v : v);
            }
            return;
        case 0x11:
            for (int i = 0; i < 8; i++) vpr_[vd].lane[i] = int16_t(uint16_t(vpr_[vs].lane[i]) & uint16_t(vt[i]));
            return;
        case 0x12:
            for (int i = 0; i < 8; i++) vpr_[vd].lane[i] = int16_t(uint16_t(vpr_[vs].lane[i]) | uint16_t(vt[i]));
            return;
        case 0x13:
            for (int i = 0; i < 8; i++) vpr_[vd].lane[i] = int16_t(uint16_t(vpr_[vs].lane[i]) ^ uint16_t(vt[i]));
            return;
        case 0x14:
            for (int i = 0; i < 8; i++) vpr_[vd].lane[i] = int16_t(~(uint16_t(vpr_[vs].lane[i]) | uint16_t(vt[i])));
            return;
        case 0x1D: {
            float f = float(int32_t(vpr_[vs].lane[0]));
            float r = (f != 0.0f) ? (1.0f / f) : 0.0f;
            int32_t result = int32_t(r * 65536.0f);
            vpr_[vd].lane[0] = int16_t(result & 0xFFFF);
            acc_[0] = result;
            return;
        }
        case 0x1E: {
            float f = float(int32_t(vpr_[vs].lane[0]));
            float r = (f > 0.0f) ? (1.0f / std::sqrt(f)) : 0.0f;
            int32_t result = int32_t(r * 65536.0f);
            vpr_[vd].lane[0] = int16_t(result & 0xFFFF);
            acc_[0] = result;
            return;
        }
        case 0x20: {
            uint16_t newVcc = 0;
            for (int i = 0; i < 8; i++) if (vpr_[vs].lane[i] == vt[i]) newVcc |= uint16_t(1 << i);
            vcc_ = newVcc;
            return;
        }
        case 0x21: {
            uint16_t newVcc = 0;
            for (int i = 0; i < 8; i++) if (vpr_[vs].lane[i] != vt[i]) newVcc |= uint16_t(1 << i);
            vcc_ = newVcc;
            return;
        }
        case 0x22: {
            uint16_t newVcc = 0;
            for (int i = 0; i < 8; i++) if (vpr_[vs].lane[i] < vt[i]) newVcc |= uint16_t(1 << i);
            vcc_ = newVcc;
            return;
        }
        case 0x23: {
            uint16_t newVcc = 0;
            for (int i = 0; i < 8; i++) if (vpr_[vs].lane[i] >= vt[i]) newVcc |= uint16_t(1 << i);
            vcc_ = newVcc;
            return;
        }
        case 0x2C:
            for (int i = 0; i < 8; i++) vpr_[vd].lane[i] = vpr_[vs].lane[i];
            return;
        case 0x2D:
            for (int i = 0; i < 8; i++) {
                bool sel = (vcc_ >> i) & 1;
                vpr_[vd].lane[i] = sel ? vpr_[vs].lane[i] : vt[i];
            }
            return;
        case 0x30:
            for (int i = 0; i < 8; i++) vpr_[vd].lane[i] = Saturate16(acc_[i]);
            return;
        default:
            throw RspException("Unimplemented vector op funct 0x" + std::to_string(funct), pc_);
    }
}

void RSP::ExecuteLwc2(uint32_t instr) {
    uint32_t rs = Rs(instr);
    uint32_t vt = Rt(instr);
    int16_t imm = Imm16(instr);
    uint32_t addr = Get(rs) + uint32_t(imm);
    for (int i = 0; i < 8; i++) {
        uint16_t lane = ReadDmem16(addr + uint32_t(i * 2));
        vpr_[vt].lane[i] = int16_t(lane);
    }
}

void RSP::ExecuteSwc2(uint32_t instr) {
    uint32_t rs = Rs(instr);
    uint32_t vt = Rt(instr);
    int16_t imm = Imm16(instr);
    uint32_t addr = Get(rs) + uint32_t(imm);
    for (int i = 0; i < 8; i++) {
        WriteDmem16(addr + uint32_t(i * 2), uint16_t(vpr_[vt].lane[i]));
    }
}

}
