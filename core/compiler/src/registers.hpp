#pragma once

#include "code.hpp"

#include <optional>

namespace d2cc {

struct Coloring {
    std::string types;
    std::vector<Reg> slots;
};

bool call(Op op);
bool defines(Op op);
bool isRegister(const Instruction& ins, size_t i);

std::optional<Function> placeRegisters(const VirtualFunction& input, const Coloring& mapping, bool allowSpill);

} // namespace d2cc
