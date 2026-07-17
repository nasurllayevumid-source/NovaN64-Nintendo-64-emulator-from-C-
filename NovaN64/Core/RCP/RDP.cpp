#include "RDP.hpp"
#include "../Memory/Bus.hpp"
#include <algorithm>

namespace NovaN64 {

RDP::RDP(Bus& bus) : bus_(bus) {}

void RDP::WriteRegister(uint32_t address, uint32_t value) {
    switch (address) {
        case 0x04100000: dpcStart_ = value; dpcCurrent_ = value; return;
        case 0x04100004: dpcEnd_ = value; return;
        case 0x04100008: dpcCurrent_ = value; return;
        case 0x0410000C: return;
        default: return;
    }
}

uint32_t RDP::ReadRegister(uint32_t address) const {
    switch (address) {
        case 0x04100000: return dpcStart_;
        case 0x04100004: return dpcEnd_;
        case 0x04100008: return dpcCurrent_;
        case 0x0410000C: return dpcStatus_;
        default: return 0;
    }
}

void RDP::WritePixel32(uint32_t x, uint32_t y, uint32_t rgba8888) {
    if (colorImageWidth_ == 0) return;
    uint32_t addr = colorImageAddr_ + (y * colorImageWidth_ + x) * 4;
    bus_.Write32(addr, rgba8888);
}

void RDP::CmdSetColorImage(uint64_t command) {
    colorImageFormat_ = uint32_t(GetBits(command, 55, 53));
    colorImageSize_ = uint32_t(GetBits(command, 52, 51));
    colorImageWidth_ = uint32_t(GetBits(command, 41, 32)) + 1;
    colorImageAddr_ = uint32_t(GetBits(command, 24, 0));
}

void RDP::CmdSetFillColor(uint64_t command) {
    fillColor_ = uint32_t(GetBits(command, 31, 0));
}

void RDP::CmdFillRectangle(uint64_t command) {
    uint32_t right = uint32_t(GetBits(command, 55, 46));
    uint32_t bottom = uint32_t(GetBits(command, 43, 34));
    uint32_t left = uint32_t(GetBits(command, 23, 14));
    uint32_t top = uint32_t(GetBits(command, 11, 2));

    for (uint32_t y = top; y < bottom; y++) {
        for (uint32_t x = left; x < right; x++) {
            WritePixel32(x, y, fillColor_);
        }
    }
}

void RDP::CmdSyncFull(uint64_t) {
    dpcStatus_ &= ~uint32_t(0x1);
}

uint64_t RDP::FetchNextWord() {
    uint32_t hi = bus_.Read32(dpcCurrent_);
    uint32_t lo = bus_.Read32(dpcCurrent_ + 4);
    dpcCurrent_ += 8;
    return (uint64_t(hi) << 32) | uint64_t(lo);
}

static int32_t SignExtend14(uint32_t v) {
    if (v & 0x2000) return int32_t(v | 0xFFFFC000);
    return int32_t(v);
}

void RDP::CmdTriangle(uint64_t command, uint32_t commandId) {
    bool hasShade = (commandId & 0x4) != 0;
    bool hasTexture = (commandId & 0x2) != 0;
    bool hasZBuffer = (commandId & 0x1) != 0;

    bool leftMajor = GetBits(command, 55, 55) != 0;
    int32_t yl = SignExtend14(uint32_t(GetBits(command, 45, 32)));
    int32_t ym = SignExtend14(uint32_t(GetBits(command, 29, 16)));
    int32_t yh = SignExtend14(uint32_t(GetBits(command, 13, 0)));

    uint64_t edge1 = FetchNextWord();
    int32_t xl = int32_t(GetBits(edge1, 63, 32));
    int32_t dxldy = int32_t(GetBits(edge1, 31, 0));

    uint64_t edge2 = FetchNextWord();
    int32_t xh = int32_t(GetBits(edge2, 63, 32));
    int32_t dxhdy = int32_t(GetBits(edge2, 31, 0));

    uint64_t edge3 = FetchNextWord();
    int32_t xm = int32_t(GetBits(edge3, 63, 32));
    int32_t dxmdy = int32_t(GetBits(edge3, 31, 0));

    if (hasShade) {
        for (int i = 0; i < 8; i++) FetchNextWord();
    }
    if (hasTexture) {
        for (int i = 0; i < 8; i++) FetchNextWord();
    }
    if (hasZBuffer) {
        FetchNextWord();
    }

    int yhPixel = yh >> 2;
    int ymPixel = ym >> 2;
    int ylPixel = yl >> 2;

    for (int y = yhPixel; y < ylPixel; y++) {
        if (y < 0) continue;
        int32_t dy = (y - yhPixel) << 16;
        int64_t xhCur = int64_t(xh) + (int64_t(dxhdy) * dy >> 16);

        int64_t xOtherCur;
        if (y < ymPixel) {
            int32_t dyM = (y - yhPixel) << 16;
            xOtherCur = int64_t(xm) + (int64_t(dxmdy) * dyM >> 16);
        } else {
            int32_t dyL = (y - ymPixel) << 16;
            xOtherCur = int64_t(xl) + (int64_t(dxldy) * dyL >> 16);
        }

        int32_t xhPixel = int32_t(xhCur >> 16);
        int32_t xOtherPixel = int32_t(xOtherCur >> 16);

        int32_t left = leftMajor ? xhPixel : xOtherPixel;
        int32_t right = leftMajor ? xOtherPixel : xhPixel;
        if (left > right) std::swap(left, right);

        for (int32_t x = left; x < right; x++) {
            if (x < 0) continue;
            WritePixel32(uint32_t(x), uint32_t(y), fillColor_);
        }
    }
}

void RDP::ExecuteCommand(uint64_t command) {
    uint32_t commandId = uint32_t(GetBits(command, 61, 56));

    if (commandId >= 0x08 && commandId <= 0x0F) {
        CmdTriangle(command, commandId);
        return;
    }

    switch (commandId) {
        case 0x29: CmdSyncFull(command); return;
        case 0x36: CmdFillRectangle(command); return;
        case 0x37: CmdSetFillColor(command); return;
        case 0x3F: CmdSetColorImage(command); return;
        default: return;
    }
}

void RDP::ProcessCommandList() {
    dpcStatus_ |= 0x1;
    while (dpcCurrent_ < dpcEnd_) {
        uint32_t hi = bus_.Read32(dpcCurrent_);
        uint32_t lo = bus_.Read32(dpcCurrent_ + 4);
        uint64_t command = (uint64_t(hi) << 32) | uint64_t(lo);
        dpcCurrent_ += 8;
        ExecuteCommand(command);
    }
}

void RDP::Serialize(std::ostream& out) const {
    out.write(reinterpret_cast<const char*>(&dpcStart_), sizeof(dpcStart_));
    out.write(reinterpret_cast<const char*>(&dpcEnd_), sizeof(dpcEnd_));
    out.write(reinterpret_cast<const char*>(&dpcCurrent_), sizeof(dpcCurrent_));
    out.write(reinterpret_cast<const char*>(&dpcStatus_), sizeof(dpcStatus_));
    out.write(reinterpret_cast<const char*>(&colorImageAddr_), sizeof(colorImageAddr_));
    out.write(reinterpret_cast<const char*>(&colorImageWidth_), sizeof(colorImageWidth_));
    out.write(reinterpret_cast<const char*>(&colorImageFormat_), sizeof(colorImageFormat_));
    out.write(reinterpret_cast<const char*>(&colorImageSize_), sizeof(colorImageSize_));
    out.write(reinterpret_cast<const char*>(&fillColor_), sizeof(fillColor_));
}

void RDP::Deserialize(std::istream& in) {
    in.read(reinterpret_cast<char*>(&dpcStart_), sizeof(dpcStart_));
    in.read(reinterpret_cast<char*>(&dpcEnd_), sizeof(dpcEnd_));
    in.read(reinterpret_cast<char*>(&dpcCurrent_), sizeof(dpcCurrent_));
    in.read(reinterpret_cast<char*>(&dpcStatus_), sizeof(dpcStatus_));
    in.read(reinterpret_cast<char*>(&colorImageAddr_), sizeof(colorImageAddr_));
    in.read(reinterpret_cast<char*>(&colorImageWidth_), sizeof(colorImageWidth_));
    in.read(reinterpret_cast<char*>(&colorImageFormat_), sizeof(colorImageFormat_));
    in.read(reinterpret_cast<char*>(&colorImageSize_), sizeof(colorImageSize_));
    in.read(reinterpret_cast<char*>(&fillColor_), sizeof(fillColor_));
}

}
