#pragma once
#include <cstdint>
#include <vector>
#include <array>
#include <iostream>

namespace NovaN64 {

class Bus;

class RDP {
public:
    explicit RDP(Bus& bus);

    void WriteRegister(uint32_t address, uint32_t value);
    uint32_t ReadRegister(uint32_t address) const;

    void ProcessCommandList();

    void Serialize(std::ostream& out) const;
    void Deserialize(std::istream& in);

private:
    Bus& bus_;

    uint32_t dpcStart_ = 0;
    uint32_t dpcEnd_ = 0;
    uint32_t dpcCurrent_ = 0;
    uint32_t dpcStatus_ = 0;

    uint32_t colorImageAddr_ = 0;
    uint32_t colorImageWidth_ = 0;
    uint32_t colorImageFormat_ = 0;
    uint32_t colorImageSize_ = 0;

    uint32_t fillColor_ = 0;

    void ExecuteCommand(uint64_t command);
    void CmdSetColorImage(uint64_t command);
    void CmdSetFillColor(uint64_t command);
    void CmdFillRectangle(uint64_t command);
    void CmdSyncFull(uint64_t command);
    void CmdTriangle(uint64_t command, uint32_t commandId);

    uint64_t FetchNextWord();

    void WritePixel32(uint32_t x, uint32_t y, uint32_t rgba8888);

    static uint64_t GetBits(uint64_t value, int hi, int lo) {
        return (value >> lo) & ((uint64_t(1) << (hi - lo + 1)) - 1);
    }
};

}
