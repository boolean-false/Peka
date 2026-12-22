#include "registers.hpp"

#include <llvm/ADT/BitVector.h>

#include <algorithm>
#include <deque>
#include <numeric>

namespace d2cc {

bool call(Op op) {
    return op == Op::op_call || op == Op::op_calli;
}

bool defines(Op op) {
    switch (op) {
    case Op::op_unwind:
    case Op::op_store8:
    case Op::op_store16:
    case Op::op_store32:
    case Op::op_storef64:
    case Op::op_fill:
    case Op::op_move:
    case Op::op_out:
    case Op::op_halt:
    case Op::op_trap:
    case Op::op_ret:
        return false;
    default:
        return !branch(op);
    }
}

bool isRegister(const Instruction& ins, size_t i) {
    if (ins.op == Op::op_call) return i != 1;
    if (ins.op == Op::op_calli) return i != 2;
    const auto kind = spec(ins.op).form.at(i);
    return kind == 'i' || kind == 'r' || kind == 'd';
}

namespace {

struct Flow {
    Reg def = 0;
    std::vector<int> predecessors;
    llvm::BitVector before, after;
};

std::vector<Flow> liveness(const VirtualFunction& fn) {
    const int n = static_cast<int>(fn.code.size());
    std::vector<Flow> flow(n);
    std::deque<int> work;
    std::vector<bool> queued(n, true);
    for (int pc = n - 1; pc >= 0; --pc) {
        const auto& ins = fn.code[pc];
        auto& current = flow[pc];
        current.before.resize(fn.types.size() + 1);
        current.after.resize(fn.types.size() + 1);
        if (defines(ins.op)) current.def = ins.args.at(0);
        for (size_t j = current.def ? 1 : 0; j < ins.args.size(); ++j)
            if (isRegister(ins, j)) current.before.set(ins.args[j]);
        if (!terminal(ins.op))
            flow.at(pc + 1).predecessors.push_back(pc);
        if (branch(ins.op))
            flow.at(fn.positions.at(ins.args.back())).predecessors.push_back(pc);
        work.push_back(pc);
    }

    // На обратных рёбрах повторно посещаем только команды, которым добавили живые входы
    while (!work.empty()) {
        const int pc = work.front();
        work.pop_front();
        queued[pc] = false;
        for (int prev : flow[pc].predecessors) {
            Flow& target = flow[prev];
            const auto& incoming = flow[pc].before;
            if (!incoming.test(target.after)) continue;
            target.after |= incoming;
            if (!incoming.test(target.before)) continue;
            const bool self = target.before.test(target.def);
            target.before |= incoming;
            if (!self) target.before.reset(target.def);
            if (!queued[prev]) {
                queued[prev] = true;
                work.push_back(prev);
            }
        }
    }
    return flow;
}

Coloring color(const VirtualFunction& fn, bool pinFrame) {
    const int n = static_cast<int>(fn.types.size());
    std::vector<llvm::BitVector> conflicts(n + 1, llvm::BitVector(n + 1));
    std::vector<std::vector<Reg>> prefer(n + 1);
    auto flow = liveness(fn);
    for (size_t pc = 0; pc < fn.code.size(); ++pc) {
        const auto& node = flow[pc];
        if (!node.def) continue;
        for (Reg other : node.after.set_bits()) {
            if (node.def == other) continue;
            conflicts[node.def].set(other);
            conflicts[other].set(node.def);
        }
        if (fn.code[pc].op == Op::op_mov) {
            Reg src = fn.code[pc].args[1];
            prefer[src].push_back(node.def);
            prefer[node.def].push_back(src);
        }
    }

    // Базу кадра нельзя переиспользовать на пути без ret, например в вечном цикле
    if (pinFrame) {
        for (Reg i = 1; i <= n; ++i) {
            if (i == fn.frameReg) continue;
            conflicts[fn.frameReg].set(i);
            conflicts[i].set(fn.frameReg);
        }
    }
    std::vector<unsigned> degree(n + 1);
    for (Reg i = 1; i <= n; ++i) degree[i] = conflicts[i].count();
    Coloring result{fn.types.substr(0, fn.params), std::vector<Reg>(n + 1)};
    auto& [types, slots] = result;
    for (Reg i = 1; i <= fn.params; ++i) slots[i] = i;
    std::vector<Reg> order(n - fn.params);
    std::iota(order.begin(), order.end(), fn.params + 1);
    std::stable_sort(order.begin(), order.end(), [&](Reg a, Reg b) {
        return degree[a] > degree[b];
    });
    std::vector<Reg> taken(n + 1);
    for (Reg reg : order) {
        for (Reg other : conflicts[reg].set_bits()) taken[slots[other]] = reg;
        const char type = fn.types.at(reg - 1);
        for (Reg preferred : prefer[reg]) {
            if (slots[preferred] && taken[slots[preferred]] != reg) {
                slots[reg] = slots[preferred];
                break;
            }
        }
        for (size_t i = 0; !slots[reg] && i < types.size(); ++i)
            if (types[i] == type && taken[i + 1] != reg) slots[reg] = static_cast<Reg>(i + 1);
        if (!slots[reg]) {
            types.push_back(type);
            slots[reg] = static_cast<Reg>(types.size());
        }
    }
    return result;
}

} // namespace

Function allocate(const VirtualFunction& input) {
    auto mapping = color(input, false);
    if (auto result = placeRegisters(input, mapping, false)) return std::move(*result);
    if (!input.frameReg) throw NeedFrame{};
    return std::move(*placeRegisters(input, color(input, true), true));
}

} // namespace d2cc
