#include "registers.hpp"

#include <algorithm>
#include <array>
#include <numeric>

namespace d2cc {
namespace {

struct Slot {
    char type = 'i';
    Reg physical = 0;
    uint32_t offset = 0;
};

struct Plan {
    std::string types;
    std::vector<Slot> slots;
    std::array<Reg, 2> scratch{};
    std::vector<Reg> windows;
    uint32_t frameBytes = 0;
    uint32_t spills = 0;
};

size_t prefix(const Instruction& ins) {
    if (ins.op == Op::op_call) return 2;
    if (ins.op == Op::op_calli) return 3;
    return ins.args.size();
}

// Одно место в памяти можно переиспользовать для непересекающихся диапазонов жизни.
// Цена учитывает только операции, которым действительно понадобится запись или чтение
std::vector<Reg> spillOrder(const VirtualFunction& fn, const Coloring& colors) {
    std::vector<int64_t> cost(colors.types.size() + 1);
    std::vector<bool> fixed(cost.size());
    for (Reg r = 1; r <= fn.params; ++r) fixed[colors.slots[r]] = true;
    fixed[colors.slots[fn.frameReg]] = true;
    std::vector<int> nesting(fn.code.size() + 1);
    for (size_t pc = 0; pc < fn.code.size(); ++pc) {
        const auto& ins = fn.code[pc];
        if (!branch(ins.op)) continue;
        const size_t target = fn.positions.at(ins.args.back());
        if (target <= pc) {
            ++nesting[target];
            --nesting[pc + 1];
        }
    }
    int depth = 0;
    for (size_t pc = 0; pc < fn.code.size(); ++pc) {
        depth += nesting[pc];
        const auto& ins = fn.code[pc];
        if (ins.op == Op::op_mov && colors.slots[ins.args[0]] == colors.slots[ins.args[1]]) continue;
        for (size_t j = 0; j < ins.args.size(); ++j) {
            if (!isRegister(ins, j)) continue;
            const auto group = colors.slots[ins.args[j]];
            if (pc < fn.frameReady) fixed[group] = true;
            cost[group] += 1 << (2 * std::min(depth, 4));
        }
    }
    std::vector<Reg> order;
    for (size_t group = 1; group < fixed.size(); ++group)
        if (!fixed[group]) order.push_back(static_cast<Reg>(group));
    std::stable_sort(order.begin(), order.end(), [&](Reg a, Reg b) { return cost[a] < cost[b]; });
    return order;
}

// Все вызовы переиспользуют хвост кадра. Соседние аргументы не требуют копирования
Reg window(std::string& types, size_t locals, const std::string& signature) {
    size_t pos = types.find(signature, locals);
    if (pos == std::string::npos) {
        size_t overlap = std::min(signature.size(), types.size() - locals);
        while (overlap && types.compare(types.size() - overlap, overlap, signature, 0, overlap)) --overlap;
        pos = types.size() - overlap;
        types += signature.substr(overlap);
    }
    return static_cast<Reg>(pos + 1);
}

Plan plan(const VirtualFunction& fn, const Coloring& colors, const std::vector<bool>& spilled) {
    Plan p;
    p.slots.resize(colors.types.size() + 1);
    p.windows.resize(fn.code.size());
    uint32_t bytes = fn.localBytes;
    for (size_t i = 1; i < p.slots.size(); ++i) {
        auto& slot = p.slots[i];
        slot.type = colors.types[i - 1];
        if (!spilled[i]) {
            p.types.push_back(slot.type);
            slot.physical = static_cast<Reg>(p.types.size());
        } else {
            const unsigned size = slot.type == 'i' ? 4 : 8;
            bytes = (bytes + size - 1) & ~(size - 1);
            slot.offset = bytes;
            bytes += size;
            ++p.spills;
        }
    }
    p.frameBytes = std::max(fn.frameBytes, (bytes + 15) & ~15u);
    auto slot = [&](Reg v) -> const Slot& { return p.slots[colors.slots[v]]; };

    // Для аргументов вызова загрузка производится сразу в окно. Для других операций
    // результат может использовать первый временный регистр своего типа
    if (p.spills) {
        std::array<int, 2> needed{};
        for (const auto& ins : fn.code) {
            std::array<int, 2> reads{};
            for (size_t j = 0; j < prefix(ins); ++j) {
                if (!isRegister(ins, j)) continue;
                const auto& item = slot(ins.args[j]);
                if (item.physical) continue;
                const int t = item.type == 'd';
                int count = (j == 0 && defines(ins.op)) ? 1 : ++reads[t];
                needed[t] = std::max(needed[t], count);
            }
        }
        for (int t = 0; t < 2; ++t) {
            p.scratch[t] = static_cast<Reg>(p.types.size() + 1);
            p.types.append(needed[t], t ? 'd' : 'i');
        }
    }

    const size_t locals = p.types.size();
    for (size_t pc = 0; pc < fn.code.size(); ++pc) {
        const auto& ins = fn.code[pc];
        if (!call(ins.op)) continue;
        const size_t start = prefix(ins);
        if (start == ins.args.size()) {
            p.windows[pc] = 1;
            continue;
        }
        const Reg first = slot(ins.args[start]).physical;
        bool sequential = first != 0;
        std::string signature;
        for (size_t j = start; j < ins.args.size(); ++j) {
            const auto& item = slot(ins.args[j]);
            signature.push_back(item.type);
            if (item.physical != first + static_cast<Reg>(j - start)) sequential = false;
        }
        p.windows[pc] = sequential ? first : window(p.types, locals, signature);
    }
    return p;
}

Function materialize(const VirtualFunction& fn, const Coloring& colors, const Plan& p) {
    if (p.frameBytes > fn.stackCapacity)
        throw std::runtime_error("Кадр с вытесненными значениями не помещается в стек C");
    Function result{fn.name, fn.params, fn.result, p.types, {}, p.frameBytes, p.spills};
    auto slot = [&](Reg v) -> const Slot& { return p.slots[colors.slots[v]]; };
    const Reg frame = fn.frameReg ? slot(fn.frameReg).physical : 0;
    std::vector<int> starts(fn.code.size());
    for (size_t pc = 0; pc < fn.code.size(); ++pc) {
        starts[pc] = static_cast<int>(result.code.size() + 1);
        Instruction ins = fn.code[pc];
        auto& a = ins.args;
        if (ins.op == Op::op_mov && colors.slots[a[0]] == colors.slots[a[1]]) continue;
        if (ins.op == Op::op_jmp && fn.positions.at(a[0]) == static_cast<int>(pc + 1)) continue;
        if (fn.frameReg && pc == fn.framePatch) a[2] = p.frameBytes;
        auto load = [&](const Slot& s, Reg dst) {
            result.code.push_back({s.type == 'i' ? Op::op_load32 : Op::op_loadf64,
                                   {dst, frame, s.offset}, ins.source});
        };
        auto next = p.scratch;
        const Slot* save = nullptr;
        for (size_t j = 0; j < prefix(ins); ++j) {
            if (!isRegister(ins, j)) continue;
            const auto& s = slot(a[j]);
            if (s.physical) a[j] = s.physical;
            else if (!j && defines(ins.op)) {
                save = &s;
                a[j] = p.scratch[s.type == 'd'];
            } else {
                a[j] = next[s.type == 'd']++;
                load(s, static_cast<Reg>(a[j]));
            }
        }
        if (call(ins.op)) {
            const auto start = prefix(ins);
            const Reg first = p.windows[pc];
            for (size_t j = start; j < a.size(); ++j) {
                const auto& s = slot(a[j]);
                const Reg dst = first + static_cast<Reg>(j - start);
                if (!s.physical) load(s, dst);
                else if (s.physical != dst) result.code.push_back({Op::op_mov, {dst, s.physical}, ins.source});
            }
            a.resize(start);
            a.insert(a.begin() + 2, first);
        }
        const auto dst = a[0];
        if (ins.op != Op::op_mov || dst != a[1]) result.code.push_back(std::move(ins));
        if (save)
            result.code.push_back({save->type == 'i' ? Op::op_store32 : Op::op_storef64,
                                   {dst, frame, save->offset}, fn.code[pc].source});
    }
    // Переход на операцию должен попасть до первой подгрузки её операндов
    for (auto& ins : result.code)
        if (branch(ins.op)) ins.args.back() = starts.at(fn.positions.at(ins.args.back()));
    return result;
}

} // namespace

std::optional<Function> placeRegisters(const VirtualFunction& fn, const Coloring& colors, bool allowSpill) {
    std::vector<bool> spilled(colors.types.size() + 1);
    auto p = plan(fn, colors, spilled);
    if (!allowSpill && p.types.size() > maxRegisters) return std::nullopt;
    if (p.types.size() > maxRegisters) {
        const auto order = spillOrder(fn, colors);
        size_t i = 0;
        do {
            size_t extra = p.types.size() - maxRegisters;
            // После вытеснения могут потребоваться временные регистры или новое окно
            if (i == order.size()) throw std::runtime_error("Нет места для аргументов и окна вызова в 64 регистрах");
            for (; extra && i < order.size(); --extra) spilled[order[i++]] = true;
            p = plan(fn, colors, spilled);
        } while (p.types.size() > maxRegisters);
    }
    return materialize(fn, colors, p);
}

} // namespace d2cc
