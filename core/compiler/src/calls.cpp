#include "selector.hpp"

#include <llvm/IR/IntrinsicInst.h>

namespace d2cc {

void Selector::intrinsic(const llvm::CallInst& ins) {
    namespace ID = llvm::Intrinsic;
    const auto id = ins.getIntrinsicID();
    auto arg = [&](int n, bool sign = false) { return get(ins.getArgOperand(n), sign); };
    switch (id) {
    case ID::is_fpclass:
        fpClass(ins);
        return;
    case ID::stacksave:
        out.emit(Op::op_load32, {reg(&ins), literal(0), stackPointer});
        return;
    case ID::stackrestore:
        out.emit(Op::op_store32, {arg(0), literal(0), stackPointer});
        return;
    case ID::vastart:
        if (!vaBase) throw std::runtime_error("va_start вне функции с переменным числом аргументов");
        out.emit(Op::op_store32, {vaBase, arg(0), 0});
        return;
    case ID::vacopy: {
        const Reg src = out.temp();
        out.emit(Op::op_load32, {src, arg(1), 0});
        out.emit(Op::op_store32, {src, arg(0), 0});
        return;
    }
    case ID::trap:
        out.emit(Op::op_trap, {1});
        return;
    case ID::experimental_noalias_scope_decl:
    case ID::vaend:
    case ID::lifetime_start:
    case ID::lifetime_end:
    case ID::assume:
        return;
    case ID::memcpy:
    case ID::memmove:
    case ID::memset: {
        if (llvm::cast<llvm::MemIntrinsic>(&ins)->isVolatile())
            throw std::runtime_error("Групповой volatile-доступ к памяти пока недоступен");
        const auto* count = llvm::dyn_cast<llvm::ConstantInt>(ins.getArgOperand(2));
        if (count && count->isZero()) return;
        const auto length = count && count->getBitWidth() == 64 && count->getValue().isIntN(32)
                                ? literal(signed32(count->getZExtValue())) : arg(2);
        out.emit(id == ID::memset ? Op::op_fill : Op::op_move, {arg(0), arg(1), length});
        return;
    }
    case ID::fptosi_sat:
    case ID::fptoui_sat:
        toInteger(reg(&ins), ins.getArgOperand(0), width(ins.getType()), id == ID::fptosi_sat, true);
        return;
    case ID::usub_sat:
    case ID::uadd_sat: {
        const Reg dst = reg(&ins), x = arg(0), y = arg(1);
        const auto bits = width(ins.getType());
        const Label done = out.label();
        if (id == ID::usub_sat) {
            out.emit(Op::op_iconst, {dst, 0});
            out.emit(Op::op_bltu, {x, y, done});
            out.emit(Op::op_sub, {dst, x, y});
        } else {
            out.emit(Op::op_add, {dst, x, y});
            narrow(dst, bits);
            out.emit(Op::op_bgeu, {dst, x, done});
            out.emit(Op::op_iconst, {dst, signed32((1ULL << bits) - 1)});
        }
        out.mark(done);
        return;
    }
    case ID::smax:
    case ID::smin:
    case ID::umax:
    case ID::umin: {
        const bool sign = id == ID::smax || id == ID::smin;
        const bool maximum = id == ID::smax || id == ID::umax;
        const auto test = maximum ? (sign ? Op::op_bge : Op::op_bgeu) : (sign ? Op::op_blt : Op::op_bltu);
        const Reg dst = reg(&ins), x = arg(0, sign), y = arg(1, sign);
        auto done = out.label();
        out.emit(Op::op_mov, {dst, x});
        out.emit(test, {x, y, done});
        out.emit(Op::op_mov, {dst, y});
        out.mark(done);
        narrow(dst, width(ins.getType()));
        return;
    }
    case ID::abs: {
        const Reg dst = reg(&ins), x = arg(0, true), zero = literal(0);
        auto done = out.label();
        out.emit(Op::op_mov, {dst, x});
        out.emit(Op::op_bge, {x, zero, done});
        out.emit(Op::op_sub, {dst, zero, x});
        out.mark(done);
        narrow(dst, width(ins.getType()));
        return;
    }
    case ID::fshl:
    case ID::fshr: {
        const unsigned bits = width(ins.getType());
        if (bits != 8 && bits != 16 && bits != 32)
            throw std::runtime_error("Двойной сдвиг требует i8, i16 или i32");
        const bool left = id == ID::fshl;
        const Reg dst = reg(&ins), x = arg(0), y = arg(1);
        const Reg a = out.temp(), b = out.temp();
        if (const auto* c = llvm::dyn_cast<llvm::ConstantInt>(ins.getArgOperand(2))) {
            const unsigned n = c->getZExtValue() % bits;
            if (!n) {
                out.emit(Op::op_mov, {dst, left ? x : y});
                return;
            }
            out.emit(Op::op_shli, {a, x, left ? n : bits - n});
            out.emit(Op::op_shri, {b, y, left ? bits - n : n});
            out.emit(Op::op_bor, {dst, a, b});
        } else {
            const Reg n = out.temp(), other = out.temp(), zero = literal(0);
            const auto done = out.label();
            out.emit(Op::op_andi, {n, arg(2), bits - 1});
            out.emit(Op::op_mov, {dst, left ? x : y});
            out.emit(Op::op_beq, {n, zero, done});
            out.emit(Op::op_sub, {other, literal(bits), n});
            out.emit(Op::op_shl, {a, x, left ? n : other});
            out.emit(Op::op_shr, {b, y, left ? other : n});
            out.emit(Op::op_bor, {dst, a, b});
            out.mark(done);
        }
        narrow(dst, bits);
        return;
    }
    case ID::bitreverse:
    case ID::bswap: {
        int bits = width(ins.getType());
        if (bits != 8 && bits != 16 && bits != 32)
            throw std::runtime_error("Перестановка битов требует i8, i16 или i32");
        Reg x = arg(0);
        // Меняем соседние группы по 1, 2, 4, 8 и 16 бит. Для bswap начинаем с байта
        for (int step = id == ID::bswap ? 8 : 1; step < bits; step *= 2) {
            uint32_t mask = UINT32_MAX / ((1u << step) + 1);
            const Reg low = out.temp(), high = out.temp();
            out.emit(Op::op_andi, {low, x, mask});
            out.emit(Op::op_shli, {low, low, step});
            out.emit(Op::op_shri, {high, x, step});
            out.emit(Op::op_andi, {high, high, mask});
            x = out.temp();
            out.emit(Op::op_bor, {x, low, high});
        }
        out.emit(Op::op_mov, {reg(&ins), x});
        return;
    }
    case ID::fabs: {
        const Reg x = arg(0), dst = reg(&ins);
        const Reg zero = get(llvm::ConstantFP::get(ins.getType(), 0.0));
        const auto done = out.label();
        out.emit(Op::op_dadd, {dst, zero, x});
        out.emit(Op::op_bge, {x, zero, done});
        out.emit(Op::op_dsub, {dst, zero, x});
        out.mark(done);
        return;
    }
    case ID::sqrt:
        out.emit(Op::op_sqrt, {reg(&ins), arg(0)});
        if (ins.getType()->isFloatTy()) out.emit(Op::op_fround, {reg(&ins), reg(&ins)});
        return;
    case ID::fmuladd: {
        const Reg product = out.temp('d');
        out.emit(Op::op_dmul, {product, arg(0), arg(1)});
        if (ins.getType()->isFloatTy()) out.emit(Op::op_fround, {product, product});
        out.emit(Op::op_dadd, {reg(&ins), product, arg(2)});
        if (ins.getType()->isFloatTy()) out.emit(Op::op_fround, {reg(&ins), reg(&ins)});
        return;
    }
    default:
        throw std::runtime_error("Не поддержана встроенная функция LLVM " +
                                 ins.getCalledFunction()->getName().str());
    }
}

void Selector::call(const llvm::CallInst& ins) {
    if (ins.isInlineAsm() || ins.hasOperandBundles() || ins.isMustTailCall())
        throw std::runtime_error("Не поддержана форма вызова");
    const auto* callee = ins.getCalledFunction();
    if (callee && callee->isIntrinsic()) return intrinsic(ins);
    auto* type = ins.getFunctionType();
    if (callee && callee->isDeclaration()) {
        auto name = callee->getName();
        auto check = [&](bool result, unsigned n) {
            if (ins.arg_size() != n || !(result ? ins.getType()->isIntegerTy(32) : ins.getType()->isVoidTy()))
                throw std::runtime_error("Неверная сигнатура вызова SDK");
            for (const auto& a : ins.args())
                if (!a->getType()->isIntegerTy(32)) throw std::runtime_error("Ожидается аргумент i32");
        };
        if (name == "__d2_heap_base" || name == "__d2_heap_size") {
            check(true, 0);
            auto value = name == "__d2_heap_base" ? info.heapBase : info.stackBase - info.heapBase;
            out.emit(Op::op_iconst, {reg(&ins), value});
            return;
        }
        if (name == "__d2_capture") {
            check(true, 1);
            // Указатель стека гостевого C возвращаем вместе с виртуальным кадром
            const auto saved = out.temp();
            out.emit(Op::op_load32, {saved, literal(0), stackPointer});
            out.emit(Op::op_capture, {reg(&ins), get(ins.getArgOperand(0))});
            out.emit(Op::op_store32, {saved, literal(0), stackPointer});
            return;
        }
        if (name == "__d2_unwind") {
            check(false, 2);
            out.emit(Op::op_unwind, {get(ins.getArgOperand(0)), get(ins.getArgOperand(1))});
            return;
        }
        if (name.starts_with("__d2_math_")) {
            static const std::pair<llvm::StringRef, Op> functions[] = {
                {"sin", Op::op_sin}, {"cos", Op::op_cos}, {"tan", Op::op_tan},
                {"atan", Op::op_atan}, {"floor", Op::op_floor}, {"ceil", Op::op_ceil},
                {"atan2", Op::op_atan2}, {"pow", Op::op_pow}
            };
            for (const auto& [suffix, op] : functions) {
                if (name.drop_front(10) != suffix) continue;
                const bool pair = op == Op::op_atan2 || op == Op::op_pow;
                if (!ins.getType()->isDoubleTy() || ins.arg_size() != (pair ? 2 : 1))
                    throw std::runtime_error("Ошибочная сигнатура " + name.str());
                for (auto& a : ins.args())
                    if (!a->getType()->isDoubleTy()) throw std::runtime_error("Ожидается double");
                if (pair) out.emit(op, {reg(&ins), get(ins.getArgOperand(0)), get(ins.getArgOperand(1))});
                else out.emit(op, {reg(&ins), get(ins.getArgOperand(0))});
                return;
            }
        }
        if (name == "__d2_exit") {
            check(false, 1);
            out.emit(Op::op_halt, {get(ins.getArgOperand(0))});
            return;
        }
        if (name == "d2_sys" || name == "d2_sys_buffer") {
            check(true, name == "d2_sys" ? 2 : 3);
            auto* port = llvm::dyn_cast<llvm::ConstantInt>(ins.getArgOperand(0));
            if (!port || port->getZExtValue() > 65535)
                throw std::runtime_error("Порт должен быть константой в диапазоне 0-65535");
            out.emit(Op::op_sys, {reg(&ins), static_cast<int64_t>(port->getZExtValue()), get(ins.getArgOperand(1))});
            return;
        }
        if (name == "d2_fill" || name == "d2_move") {
            check(false, 3);
            out.emit(name == "d2_fill" ? Op::op_fill : Op::op_move,
                     {get(ins.getArgOperand(0)), get(ins.getArgOperand(1)), get(ins.getArgOperand(2))});
            return;
        }
        throw std::runtime_error("Неизвестный вызов " + name.str());
    }
    const bool big = ins.getType()->isIntegerTy(64);
    const Reg dst = big ? out.temp() : reg(&ins);
    Args args = {dst};
    if (callee) {
        args.push_back(info.address(callee));
    } else {
        // В полностью связанном образе для необязательного драйвера может не быть
        // ни одной реализации. Ошибка возникает лишь при попытке его вызвать
        const int calleeType = info.prototype(type);
        if (!calleeType) {
            out.emit(Op::op_trap, {2});
            return;
        }
        args.push_back(get(ins.getCalledOperand()));
        args.push_back(calleeType);
    }
    if (big) {
        if (!frame) throw std::logic_error("Не зарезервирован буфер результата i64");
        args.push_back(frame);
    }
    // i386 va_list указывает на последовательность аргументов с шагом в одно или два слова
    const unsigned first = big ? 8 : 0;
    unsigned offset = first;
    for (unsigned i = 0; i < ins.arg_size(); ++i) {
        if (ins.paramHasAttr(i, llvm::Attribute::ByVal) || ins.paramHasAttr(i, llvm::Attribute::InAlloca))
            throw std::runtime_error("Передача агрегата по значению пока недоступна");
        const auto* arg = ins.getArgOperand(i);
        if (i >= type->getNumParams()) {
            if (!frame) throw std::logic_error("Не зарезервирована область переменных аргументов");
            if (arg->getType()->isIntegerTy(64)) {
                const auto v = wide(arg);
                out.emit(Op::op_store32, {v.lo, frame, offset});
                out.emit(Op::op_store32, {v.hi, frame, offset + 4});
                offset += 8;
            } else {
                const bool fp = arg->getType()->isDoubleTy();
                out.emit(fp ? Op::op_storef64 : Op::op_store32, {get(arg), frame, offset});
                offset += fp ? 8 : 4;
            }
        } else if (arg->getType()->isIntegerTy(64)) {
            const auto v = wide(arg);
            args.push_back(v.lo);
            args.push_back(v.hi);
        } else args.push_back(get(arg));
    }
    if (type->isVarArg()) {
        Reg extras = frame;
        if (offset == first) extras = literal(0);
        else if (first) {
            extras = out.temp();
            out.emit(Op::op_addi, {extras, frame, first});
        }
        args.push_back(extras);
    }
    out.emit(callee ? Op::op_call : Op::op_calli, std::move(args));
    if (big) {
        const auto v = wide(&ins);
        out.emit(Op::op_load32, {v.lo, dst, 0});
        out.emit(Op::op_load32, {v.hi, dst, 4});
    }
}

} // namespace d2cc
