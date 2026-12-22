#pragma once

#include "d2cc/backend.hpp"

#include <initializer_list>
#include <stdexcept>
#include <string_view>

namespace d2cc {

constexpr int maxRegisters = 64;
constexpr int maxFunctions = 4096;
constexpr int maxCode = 4096;
constexpr int maxInstructions = 262144;
constexpr int maxFile = 4194304;
constexpr int maxRam = 67108864;

enum class Op : uint8_t {
    invalid,
#define D2_OP(name, form) op_##name,
#include "opcodes.inc"
#undef D2_OP
};

struct Spec {
    std::string_view name, form;
};

inline Spec spec(Op op) {
    static constexpr Spec entries[] = {
        {"invalid", ""},
#define D2_OP(name, form) {#name, form},
#include "opcodes.inc"
#undef D2_OP
    };
    return entries[static_cast<unsigned>(op)];
}

inline bool terminal(Op op) {
    return op == Op::op_ret || op == Op::op_jmp || op == Op::op_halt || op == Op::op_trap;
}

using Operand = int64_t;
using Args = std::vector<Operand>;
using Reg = int;
using Label = int;

struct Instruction {
    Op op;
    Args args;
    std::string source;
};

struct Function {
    std::string name;
    int params = 0;
    char result = 'i';
    std::string types;
    std::vector<Instruction> code;
    uint32_t frameBytes = 0;
    uint32_t spillSlots = 0;
};

struct NeedFrame {};

// До распределения операнды call имеют вид dst, target, args...
// У calli перед аргументами также хранится номер прототипа
struct VirtualFunction : Function {
    std::vector<int> positions;
    std::string source;
    Reg frameReg = 0;
    size_t framePatch = 0;
    size_t frameReady = 0;
    uint32_t localBytes = 0;
    uint32_t stackCapacity = 0;

    Label label() {
        positions.push_back(-1);
        return static_cast<int>(positions.size()) - 1;
    }

    void mark(Label id) {
        if (positions.at(id) != -1) throw std::logic_error("Повтор метки");
        positions[id] = static_cast<int>(code.size());
    }

    Reg temp(char type = 'i') {
        types.push_back(type);
        return static_cast<int>(types.size());
    }

    void emit(Op op, Args args) {
        if (code.size() >= 16384) throw std::runtime_error("Слишком большая функция до распределения регистров");
        code.push_back({op, std::move(args), source});
    }
};

inline bool branch(Op op) {
    return op == Op::op_jmp || spec(op).form.back() == 'p';
}

struct Program {
    uint32_t ram = 0;
    int entry = 0;
    uint32_t dataEnd = 0;
    std::vector<uint8_t> data;
    std::vector<Function> functions;
};

Function allocate(const VirtualFunction& input);
Artifact encode(const Program& program);

} // namespace d2cc
