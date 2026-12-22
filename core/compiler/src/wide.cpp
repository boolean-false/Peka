#include "selector.hpp"

namespace d2cc {

// Внутри функции i64 занимает пару виртуальных регистров. Порядок в памяти little-endian
Pair Selector::wide(const llvm::Value* value) {
    if (!value->getType()->isIntegerTy(64)) throw std::runtime_error("Ожидался тип i64");
    if (auto* i = llvm::dyn_cast<llvm::ConstantInt>(value)) {
        const auto n = i->getZExtValue();
        return {literal(signed32(n)), literal(signed32(n >> 32))};
    }
    if (llvm::isa<llvm::UndefValue>(value)) return {literal(0), literal(0)};
    if (llvm::isa<llvm::Constant>(value)) throw std::runtime_error("Нет представления константы i64");
    auto& p = pairs[value];
    if (!p.lo) p = {out.temp(), out.temp()};
    return p;
}

Condition Selector::wideCompare(const llvm::ICmpInst& ins) {
    using Cmp = llvm::CmpInst;
    const auto pred = ins.getPredicate();
    Pair a = wide(ins.getOperand(0)), b = wide(ins.getOperand(1));
    if (ins.isEquality()) {
        const Reg x = out.temp(), y = out.temp();
        out.emit(Op::op_bxor, {x, a.lo, b.lo});
        out.emit(Op::op_bxor, {y, a.hi, b.hi});
        out.emit(Op::op_bor, {x, x, y});
        return {pred == Cmp::ICMP_EQ ? Op::op_beq : Op::op_bne, x, literal(0)};
    }
    if (pred == Cmp::ICMP_SGT || pred == Cmp::ICMP_UGT || pred == Cmp::ICMP_SLE || pred == Cmp::ICMP_ULE)
        std::swap(a, b);
    const bool less = pred == Cmp::ICMP_SLT || pred == Cmp::ICMP_ULT ||
                      pred == Cmp::ICMP_SGT || pred == Cmp::ICMP_UGT;
    const Reg bit = out.temp();
    const Label equal = out.label(), done = out.label();
    out.emit(Op::op_beq, {a.hi, b.hi, equal});
    boolean(bit, {ins.isSigned() ? Op::op_blt : Op::op_bltu, a.hi, b.hi});
    out.emit(Op::op_jmp, {done});
    out.mark(equal);
    boolean(bit, {Op::op_bltu, a.lo, b.lo});
    out.mark(done);
    return {less ? Op::op_bne : Op::op_beq, bit, literal(0)};
}

void Selector::wideShift(const llvm::BinaryOperator& ins, Pair result, Pair value) {
    const bool left = ins.getOpcode() == llvm::Instruction::Shl;
    const bool sign = ins.getOpcode() == llvm::Instruction::AShr;
    const auto high = sign ? Op::op_sar : Op::op_shr;
    const auto highImm = sign ? Op::op_sari : Op::op_shri;
    // Начинаем с половины, куда переходят биты из соседнего слова
    if (!left) {
        std::swap(value.lo, value.hi);
        std::swap(result.lo, result.hi);
    }
    auto small = [&](Reg shift, Reg tail) {
        const Reg mix = out.temp();
        out.emit(left ? Op::op_shl : Op::op_shr, {result.hi, value.hi, shift});
        out.emit(left ? Op::op_shr : Op::op_shl, {mix, value.lo, tail});
        out.emit(Op::op_bor, {result.hi, result.hi, mix});
        out.emit(left ? Op::op_shl : high, {result.lo, value.lo, shift});
    };
    auto large = [&](Reg shift) {
        // У сдвигов D2IR используются младшие 5 бит счётчика
        out.emit(left ? Op::op_shl : high, {result.hi, value.lo, shift});
        if (sign) out.emit(Op::op_sari, {result.lo, value.lo, 31});
        else out.emit(Op::op_iconst, {result.lo, 0});
    };
    if (auto* count = llvm::dyn_cast<llvm::ConstantInt>(ins.getOperand(1))) {
        const int n = count->getZExtValue() & 63;
        if (!n) {
            out.emit(Op::op_mov, {result.hi, value.hi});
            out.emit(Op::op_mov, {result.lo, value.lo});
        } else if (n >= 32) {
            out.emit(left ? Op::op_shli : highImm, {result.hi, value.lo, n - 32});
            if (sign) out.emit(Op::op_sari, {result.lo, value.lo, 31});
            else out.emit(Op::op_iconst, {result.lo, 0});
        } else {
            const Reg mix = out.temp();
            out.emit(left ? Op::op_shli : Op::op_shri, {result.hi, value.hi, n});
            out.emit(left ? Op::op_shri : Op::op_shli, {mix, value.lo, 32 - n});
            out.emit(Op::op_bor, {result.hi, result.hi, mix});
            out.emit(left ? Op::op_shli : highImm, {result.lo, value.lo, n});
        }
        return;
    }
    const Reg n = wide(ins.getOperand(1)).lo, width = literal(32), tail = out.temp();
    const Label zero = out.label(), upper = out.label(), done = out.label();
    out.emit(Op::op_beq, {n, literal(0), zero});
    out.emit(Op::op_bgeu, {n, width, upper});
    out.emit(Op::op_sub, {tail, width, n});
    small(n, tail);
    out.emit(Op::op_jmp, {done});
    out.mark(upper);
    large(n);
    out.emit(Op::op_jmp, {done});
    out.mark(zero);
    out.emit(Op::op_mov, {result.hi, value.hi});
    out.emit(Op::op_mov, {result.lo, value.lo});
    out.mark(done);
}

void Selector::wideDivide(unsigned op, Pair result, Pair numerator, Pair divisor) {
    using I = llvm::Instruction;
    const bool sign = op == I::SDiv || op == I::SRem;
    const bool remainder = op == I::SRem || op == I::URem;
    const Reg zero = literal(0);
    const Pair q{out.temp(), out.temp()}, r{out.temp(), out.temp()}, d{out.temp(), out.temp()};
    auto copy = [&](Pair dst, Pair src) {
        out.emit(Op::op_mov, {dst.lo, src.lo});
        out.emit(Op::op_mov, {dst.hi, src.hi});
    };
    auto negateIfNegative = [&](Pair value, Reg test) {
        const Label done = out.label();
        const Reg borrow = out.temp();
        out.emit(Op::op_bge, {test, zero, done});
        boolean(borrow, {Op::op_bne, value.lo, zero});
        out.emit(Op::op_sub, {value.lo, zero, value.lo});
        out.emit(Op::op_sub, {value.hi, zero, value.hi});
        out.emit(Op::op_sub, {value.hi, value.hi, borrow});
        out.mark(done);
    };
    copy(q, numerator);
    copy(d, divisor);
    Reg signBit = numerator.hi;
    if (sign) {
        if (!remainder) {
            signBit = out.temp();
            out.emit(Op::op_bxor, {signBit, numerator.hi, divisor.hi});
        }
        negateIfNegative(q, q.hi);
        negateIfNegative(d, d.hi);
    }

    // У коротких операндов используем одну инструкцию. Нулевой делитель обрабатывает VM
    const Label slow = out.label(), quick = out.label(), done = out.label();
    out.emit(Op::op_bne, {d.hi, zero, slow});
    out.emit(Op::op_beq, {d.lo, zero, quick});
    out.emit(Op::op_bne, {q.hi, zero, slow});
    out.mark(quick);
    out.emit(remainder ? Op::op_urem : Op::op_udiv, {result.lo, q.lo, d.lo});
    out.emit(Op::op_iconst, {result.hi, 0});
    out.emit(Op::op_jmp, {done});

    // При длинном делении каждую итерацию переносим один бит из числителя в остаток
    out.mark(slow);
    const Reg count = literal(64), bit = out.temp(), borrow = out.temp();
    const Label loop = out.label(), subtract = out.label(), next = out.label();
    out.emit(Op::op_iconst, {r.lo, 0});
    out.emit(Op::op_iconst, {r.hi, 0});
    out.mark(loop);
    out.emit(Op::op_shli, {r.hi, r.hi, 1});
    for (auto [dst, src] : {std::pair{r.hi, r.lo}, {r.lo, q.hi}, {q.hi, q.lo}}) {
        out.emit(Op::op_shri, {bit, src, 31});
        out.emit(Op::op_bor, {dst, dst, bit});
        out.emit(Op::op_shli, {src, src, 1});
    }
    out.emit(Op::op_bltu, {r.hi, d.hi, next});
    out.emit(Op::op_bltu, {d.hi, r.hi, subtract});
    out.emit(Op::op_bltu, {r.lo, d.lo, next});
    out.mark(subtract);
    boolean(borrow, {Op::op_bltu, r.lo, d.lo});
    out.emit(Op::op_sub, {r.lo, r.lo, d.lo});
    out.emit(Op::op_sub, {r.hi, r.hi, d.hi});
    out.emit(Op::op_sub, {r.hi, r.hi, borrow});
    out.emit(Op::op_addi, {q.lo, q.lo, 1});
    out.mark(next);
    out.emit(Op::op_addi, {count, count, -1});
    out.emit(Op::op_bne, {count, zero, loop});
    copy(result, remainder ? r : q);
    out.mark(done);
    if (sign) negateIfNegative(result, signBit);
}

void Selector::wideInstruction(const llvm::Instruction& ins) {
    using I = llvm::Instruction;
    const auto op = ins.getOpcode();
    const auto* src = ins.getOperand(0);
    if (op == I::Store || op == I::Load) {
        if (ins.isAtomic() || ins.isVolatile()) throw std::runtime_error("Неделимый доступ i64 пока недоступен");
        if (op == I::Store) {
            const auto v = wide(src);
            const Reg ptr = get(ins.getOperand(1));
            out.emit(Op::op_store32, {v.lo, ptr, 0});
            out.emit(Op::op_store32, {v.hi, ptr, 4});
        } else {
            const auto v = wide(&ins);
            const Reg ptr = get(src);
            out.emit(Op::op_load32, {v.lo, ptr, 0});
            out.emit(Op::op_load32, {v.hi, ptr, 4});
        }
        return;
    }
    if (op == I::Trunc || op == I::IntToPtr) {
        const Reg dst = reg(&ins);
        out.emit(Op::op_mov, {dst, wide(src).lo});
        narrow(dst, width(ins.getType()));
        return;
    }
    const auto r = wide(&ins);
    if (op == I::SExt || op == I::ZExt || op == I::PtrToInt) {
        out.emit(Op::op_mov, {r.lo, get(src, op == I::SExt)});
        if (op == I::SExt) out.emit(Op::op_sari, {r.hi, r.lo, 31});
        else out.emit(Op::op_iconst, {r.hi, 0});
        return;
    }
    auto copy = [&](const llvm::Value* value) {
        const auto p = wide(value);
        out.emit(Op::op_mov, {r.lo, p.lo});
        out.emit(Op::op_mov, {r.hi, p.hi});
    };
    if (op == I::Freeze) return copy(src);
    if (const auto* choice = llvm::dyn_cast<llvm::SelectInst>(&ins)) {
        const auto cond = test(choice->getCondition());
        Label yes = out.label(), done = out.label();
        out.emit(cond.op, {cond.lhs, cond.rhs, yes});
        copy(choice->getOperand(cond.negate ? 1 : 2));
        out.emit(Op::op_jmp, {done});
        out.mark(yes);
        copy(choice->getOperand(cond.negate ? 2 : 1));
        out.mark(done);
        return;
    }

    auto* bin = llvm::dyn_cast<llvm::BinaryOperator>(&ins);
    if (!bin) throw std::runtime_error("Недоступная операция i64");
    const auto a = wide(src);
    if (bin->isShift()) return wideShift(*bin, r, a);
    const auto b = wide(ins.getOperand(1));
    if (op == I::And || op == I::Or || op == I::Xor) {
        const auto logic = op == I::And ? Op::op_band : op == I::Or ? Op::op_bor : Op::op_bxor;
        out.emit(logic, {r.lo, a.lo, b.lo});
        out.emit(logic, {r.hi, a.hi, b.hi});
    } else if (op == I::Add || op == I::Sub) {
        const auto arithmetic = op == I::Add ? Op::op_add : Op::op_sub;
        const Reg carry = out.temp();
        out.emit(arithmetic, {r.lo, a.lo, b.lo});
        if (op == I::Add) boolean(carry, {Op::op_bltu, r.lo, a.lo});
        else boolean(carry, {Op::op_bltu, a.lo, b.lo});
        out.emit(arithmetic, {r.hi, a.hi, b.hi});
        out.emit(arithmetic, {r.hi, r.hi, carry});
    } else if (op == I::Mul) {
        const auto x = out.temp(), y = out.temp();
        out.emit(Op::op_mul, {r.lo, a.lo, b.lo});
        out.emit(Op::op_mulhu, {r.hi, a.lo, b.lo});
        out.emit(Op::op_mul, {x, a.hi, b.lo});
        out.emit(Op::op_mul, {y, a.lo, b.hi});
        out.emit(Op::op_add, {r.hi, r.hi, x});
        out.emit(Op::op_add, {r.hi, r.hi, y});
    } else if (op == I::UDiv || op == I::SDiv || op == I::URem || op == I::SRem) {
        wideDivide(op, r, a, b);
    } else throw std::runtime_error("Недоступная арифметика i64");
}

} // namespace d2cc
