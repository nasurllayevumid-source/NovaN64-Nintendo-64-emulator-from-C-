#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "../CPU/R4300i.hpp"
#include "../Memory/Bus.hpp"
#include "../RCP/RSP.hpp"
#include "../RCP/RDP.hpp"

namespace NovaN64 {

class N64System {
public:
    N64System();

    bool LoadRom(const std::string& path);
    void StepInstructions(int count);
    void StepRsp(int count);
    void RunRdpCommandList(uint32_t startAddr, uint32_t endAddr);

    bool SaveState(const std::string& path);
    bool LoadState(const std::string& path);

    Bus& GetBus() { return bus_; }
    R4300i& GetCpu() { return cpu_; }
    RSP& GetRsp() { return rsp_; }
    RDP& GetRdp() { return rdp_; }

private:
    Bus bus_;
    R4300i cpu_;
    RSP rsp_;
    RDP rdp_;
};

}
