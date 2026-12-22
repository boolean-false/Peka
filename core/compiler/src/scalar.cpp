#include "selector.hpp"

#include <llvm/ADT/FloatingPointMode.h>
#include <limits>

namespace d2cc {

Reg Selector::extend(Reg src, int bits) {
    if (bits == 32) return src;
    auto dst = out.temp();
    out.emit(Op::op_shli, {dst, src, 32 - bits});
    out.emit(Op::op_sari, {dst, dst, 32 - bits});
    return dst;
}

void Selector::narrow(Reg dst, int bits) {
    if (bits < 32) out.emit(Op::op_andi, {dst, dst, (1LL << bits) - 1});
}

void Selector::integer(const llvm::BinaryOperator& ins) {
    using I = llvm::Instruction;
    const auto op = ins.getOpcode();
    const auto bits = width(ins.getType());
    const bool sign = op == I::SDiv || op == I::SRem || op == I::AShr;
    Reg dst = reg(&ins);
    const auto* a = ins.getOperand(0);
    const auto* b = ins.getOperand(1);
    if (ins.isCommutative() && llvm::isa<llvm::ConstantInt>(a)) std::swap(a, b);
    const Reg lhs = get(a, sign);
    const auto* imm = llvm::dyn_cast<llvm::ConstantInt>(b);
    const auto literal = imm ? signed32(imm->getZExtValue()) : 0;
    Op base, immediate = Op::invalid;
    switch (op) {
    case I::Add: base = Op::op_add; immediate = Op::op_addi; break;
    case I::Sub: base = Op::op_sub; immediate = Op::op_addi; break;
    case I::Mul: base = Op::op_mul; immediate = Op::op_muli; break;
    case I::And: base = Op::op_band; immediate = Op::op_andi; break;
    case I::Or: base = Op::op_bor; break;
    case I::Xor: base = Op::op_bxor; break;
    case I::Shl: base = Op::op_shl; immediate = Op::op_shli; break;
    case I::AShr: base = Op::op_sar; immediate = Op::op_sari; break;
    case I::LShr: base = Op::op_shr; immediate = Op::op_shri; break;
    case I::SDiv: base = Op::op_div; break;
    case I::UDiv: base = Op::op_udiv; break;
    case I::SRem: base = Op::op_rem; break;
    case I::URem: base = Op::op_urem; break;
    default: throw std::runtime_error("Неизвестная целочисленная операция");
    }
    if (imm && immediate != Op::invalid)
        out.emit(immediate, {dst, lhs, op == I::Sub ? signed32(-literal) : literal});
    else
        out.emit(base, {dst, lhs, get(b, sign)});
    narrow(dst, bits);
}

void Selector::convert(const llvm::CastInst& ins) {
    using I = llvm::Instruction;
    const auto dst = reg(&ins);
    const auto* src = ins.getOperand(0);
    auto* type = ins.getType();
    if (signedRead(src) == &ins) return;
    switch (ins.getOpcode()) {
    case I::BitCast:
        if (type->isFloatTy() && src->getType()->isIntegerTy(32))
            out.emit(Op::op_fvalue, {dst, get(src)});
        else if (type->isIntegerTy(32) && src->getType()->isFloatTy())
            out.emit(Op::op_fbits, {dst, get(src)});
        else throw std::runtime_error("Не поддержано битовое преобразование");
        break;
    case I::FPTrunc:
    case I::FPExt:
        out.emit(type->isFloatTy() ? Op::op_fround : Op::op_mov, {dst, get(src)});
        break;
    case I::Trunc:
    case I::SExt:
    case I::ZExt:
    case I::IntToPtr:
    case I::PtrToInt:
        out.emit(Op::op_mov, {dst, get(src, ins.getOpcode() == I::SExt)});
        narrow(dst, width(type));
        break;
    case I::SIToFP:
    case I::UIToFP: {
        const auto value = get(src, ins.getOpcode() == I::SIToFP);
        out.emit(Op::op_itod, {dst, value});
        if (ins.getOpcode() == I::UIToFP && width(src->getType()) == 32) {
            Label done = out.label();
            out.emit(Op::op_bge, {value, literal(0), done});
            out.emit(Op::op_dadd, {dst, dst, get(llvm::ConstantFP::get(type, 4294967296.0))});
            out.mark(done);
        }
        if (type->isFloatTy()) out.emit(Op::op_fround, {dst, dst});
        break;
    }
    case I::FPToSI:
    case I::FPToUI:
        toInteger(dst, src, width(type), ins.getOpcode() == I::FPToSI, false);
        break;
    default: throw std::runtime_error("Не поддержано преобразование типов");
    }
}

void Selector::toInteger(Reg dst, const llvm::Value* src, int bits, bool sign, bool saturate) {
    const Reg x = get(src);
    const auto constant = [&](double value) { return get(llvm::ConstantFP::get(src->getType(), value)); };
    const Label done = out.label();
    if (saturate) {
        // NaN даёт 0. Верхняя граница исключается и точно представима даже в float
        const int64_t end = 1LL << (bits - (sign ? 1 : 0));
        out.emit(Op::op_iconst, {dst, 0});
        out.emit(Op::op_bne, {x, x, done});
        if (sign) out.emit(Op::op_iconst, {dst, -end});
        out.emit(Op::op_blt, {x, constant(sign ? -end : 0), done});
        out.emit(Op::op_iconst, {dst, signed32(end - 1)});
        out.emit(Op::op_bge, {x, constant(end), done});
    }
    if (!sign && bits == 32) {
        const Reg split = constant(2147483648.0);
        const Label low = out.label();
        out.emit(Op::op_blt, {x, split, low});
        const Reg adjusted = out.temp('d');
        out.emit(Op::op_dsub, {adjusted, x, split});
        out.emit(Op::op_dtoi, {dst, adjusted});
        out.emit(Op::op_addi, {dst, dst, INT32_MIN});
        out.emit(Op::op_jmp, {done});
        out.mark(low);
    }
    out.emit(Op::op_dtoi, {dst, x});
    out.mark(done);
    narrow(dst, bits);
}

void Selector::floating(const llvm::BinaryOperator& ins) {
    Op op;
    switch (ins.getOpcode()) {
    case llvm::Instruction::FAdd: op = Op::op_dadd; break;
    case llvm::Instruction::FSub: op = Op::op_dsub; break;
    case llvm::Instruction::FMul: op = Op::op_dmul; break;
    case llvm::Instruction::FDiv: op = Op::op_ddiv; break;
    default: throw std::runtime_error("Нет операции f64");
    }
    const auto dst = reg(&ins);
    out.emit(op, {dst, get(ins.getOperand(0)), get(ins.getOperand(1))});
    if (ins.getType()->isFloatTy()) out.emit(Op::op_fround, {dst, dst});
}

// Clang превращает даже сравнение битов с -0 в llvm.is.fpclass.
// Пропускаем границы соседних диапазонов с одинаковым результатом
void Selector::fpClass(const llvm::CallInst& ins) {
    const auto* src = ins.getArgOperand(0);
    auto* type = src->getType();
    const auto* bits = llvm::dyn_cast<llvm::ConstantInt>(ins.getArgOperand(1));
    if (!bits || (!type->isFloatTy() && !type->isDoubleTy()))
        throw std::runtime_error("Для llvm.is.fpclass требуется float или double и постоянная маска");
    const unsigned mask = bits->getZExtValue();
    const Reg x = get(src), dst = reg(&ins);
    const bool single = type->isFloatTy();
    const unsigned target = (mask & llvm::fcQNan) ? (mask ^ llvm::fcAllFlags) : mask;
    if (single && (target == llvm::fcPosZero || target == llvm::fcNegZero)) {
        const Reg word = out.temp();
        out.emit(Op::op_fbits, {word, x});
        boolean(dst, {Op::op_beq, word, literal(target == llvm::fcPosZero ? 0 : INT32_MIN), target != mask});
        return;
    }
    const double min = single ? std::numeric_limits<float>::min() : std::numeric_limits<double>::min();
    const double max = single ? std::numeric_limits<float>::max() : std::numeric_limits<double>::max();
    const auto number = [&](double n) { return get(llvm::ConstantFP::get(type, n)); };
    const Label flip = out.label(), done = out.label();
    const bool last = mask & llvm::fcPosInf;
    const auto result = [&](unsigned bit) { return bool(mask & bit) == last ? done : flip; };
    out.emit(Op::op_iconst, {dst, last});
    // У D2IR одно каноническое представление NaN
    out.emit(Op::op_bne, {x, x, result(llvm::fcQNan)});
    if (result(llvm::fcNegInf) != result(llvm::fcNegNormal))
        out.emit(Op::op_blt, {x, number(-max), result(llvm::fcNegInf)});
    if (result(llvm::fcNegNormal) != result(llvm::fcNegSubnormal))
        out.emit(Op::op_bge, {number(-min), x, result(llvm::fcNegNormal)});
    const Reg zero = number(0);
    out.emit(Op::op_blt, {x, zero, result(llvm::fcNegSubnormal)});
    if (result(llvm::fcNegZero) == result(llvm::fcPosZero)) {
        out.emit(Op::op_beq, {x, zero, result(llvm::fcPosZero)});
    } else {
        const Label positive = out.label();
        out.emit(Op::op_bne, {x, zero, positive});
        const Reg inv = out.temp('d');
        out.emit(Op::op_ddiv, {inv, number(1), x});
        out.emit(Op::op_blt, {inv, zero, result(llvm::fcNegZero)});
        out.emit(Op::op_jmp, {result(llvm::fcPosZero)});
        out.mark(positive);
    }
    if (result(llvm::fcPosSubnormal) != result(llvm::fcPosNormal))
        out.emit(Op::op_blt, {x, number(min), result(llvm::fcPosSubnormal)});
    if (result(llvm::fcPosNormal) != done)
        out.emit(Op::op_bge, {number(max), x, result(llvm::fcPosNormal)});
    out.emit(Op::op_jmp, {done});
    out.mark(flip);
    out.emit(Op::op_iconst, {dst, !last});
    out.mark(done);
}

void Selector::fcmp(const llvm::FCmpInst& ins) {
    using Cmp = llvm::CmpInst;
    const auto dst = reg(&ins);
    const auto pred = ins.getPredicate();
    if (pred == Cmp::FCMP_TRUE || pred == Cmp::FCMP_FALSE) {
        out.emit(Op::op_iconst, {dst, pred == Cmp::FCMP_TRUE});
        return;
    }
    Reg x = get(ins.getOperand(0)), y = get(ins.getOperand(1));
    Label done = out.label();
    // В LLVM сравнения с NaN задаются предикатом отдельно
    out.emit(Op::op_iconst, {dst, Cmp::isUnordered(pred)});
    out.emit(Op::op_bne, {x, x, done});
    out.emit(Op::op_bne, {y, y, done});
    switch (pred) {
    case Cmp::FCMP_UEQ: boolean(dst, {Op::op_beq, x, y}); break;
    case Cmp::FCMP_ONE: boolean(dst, {Op::op_bne, x, y}); break;
    case Cmp::FCMP_ORD: case Cmp::FCMP_UNO:
        out.emit(Op::op_iconst, {dst, pred == Cmp::FCMP_ORD});
        break;
    default: throw std::runtime_error("Не поддержано сравнение f64");
    }
    out.mark(done);
}

} // namespace d2cc
