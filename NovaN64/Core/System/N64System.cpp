#include "N64System.hpp"
#include <fstream>

namespace NovaN64 {

N64System::N64System() : cpu_(bus_), rsp_(bus_), rdp_(bus_) {}

bool N64System::LoadRom(const std::string& path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return false;
    auto size = static_cast<size_t>(f.tellg());
    f.seekg(0);
    std::vector<uint8_t> data(size);
    f.read(reinterpret_cast<char*>(data.data()), std::streamsize(size));
    bus_.LoadRom(data);
    bus_.SimulatePifBoot();
    cpu_.SetEntryPoint(0xA4000040ULL);
    return true;
}

void N64System::StepInstructions(int count) {
    for (int i = 0; i < count; i++) {
        cpu_.Step();
    }
}

void N64System::StepRsp(int count) {
    for (int i = 0; i < count && !rsp_.IsHalted(); i++) {
        rsp_.Step();
    }
}

void N64System::RunRdpCommandList(uint32_t startAddr, uint32_t endAddr) {
    rdp_.WriteRegister(0x04100000, startAddr);
    rdp_.WriteRegister(0x04100004, endAddr);
    rdp_.ProcessCommandList();
}

bool N64System::SaveState(const std::string& path) {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    const uint32_t magic = 0x4E475336;
    const uint32_t version = 3;
    f.write(reinterpret_cast<const char*>(&magic), sizeof(magic));
    f.write(reinterpret_cast<const char*>(&version), sizeof(version));
    bus_.Serialize(f);
    cpu_.Serialize(f);
    rsp_.Serialize(f);
    rdp_.Serialize(f);
    return bool(f);
}

bool N64System::LoadState(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    uint32_t magic = 0, version = 0;
    f.read(reinterpret_cast<char*>(&magic), sizeof(magic));
    f.read(reinterpret_cast<char*>(&version), sizeof(version));
    if (magic != 0x4E475336 || version != 3) return false;
    bus_.Deserialize(f);
    cpu_.Deserialize(f);
    rsp_.Deserialize(f);
    rdp_.Deserialize(f);
    return bool(f);
}

}
