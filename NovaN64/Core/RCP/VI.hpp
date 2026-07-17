#pragma once
#include <cstdint>

namespace NovaN64 {

class Bus;

class VI {
public:
    explicit VI(Bus& bus) : bus_(bus) {}

    void Step(uint32_t) {
    }

private:
    Bus& bus_;
};

}
