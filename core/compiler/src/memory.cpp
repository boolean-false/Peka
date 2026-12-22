#include "selector.hpp"

#include <llvm/ADT/MapVector.h>
#include <llvm/IR/Operator.h>

namespace d2cc {

void Selector::reserveFrame(bool force) {
    std::vector<std::pair<Reg, uint32_t>> offsets;
    // Все вложенные вызовы могут переиспользовать область результата i64 и аргументов
    uint64_t size = info.outgoingBytes.lookup(&function);
    for (const auto& bb : function) {
        for (const auto& ins : bb) {
            const auto* slot = llvm::dyn_cast<llvm::AllocaInst>(&ins);
            if (!slot) continue;
            if (slot->getAlign().value() > 16)
                throw std::runtime_error("Для локального объекта требуется выравнивание больше 16 байт");
            if (slot->getAddressSpace() != 0 || info.dl.getTypeAllocSize(slot->getAllocatedType()).isScalable())
                throw std::runtime_error("Неподдерживаемый тип alloca\n" + describe(ins));
            if (!slot->isStaticAlloca()) {
                force = true;
                continue;
            }
            const auto bytes = slot->getAllocationSize(info.dl);
            if (!bytes) throw std::runtime_error("Слишком большой объект alloca");
            size = llvm::alignTo(size, slot->getAlign());
            if (bytes->getFixedValue() > maxRam || size + bytes->getFixedValue() > maxRam)
                throw std::runtime_error("Локальный объект больше ОЗУ");
            offsets.emplace_back(reg(slot), size);
            size += std::max<uint64_t>(1, bytes->getFixedValue());
        }
    }
    if (!size && !force) return;
    if (info.stackBase >= info.stackEnd) throw std::runtime_error("Нет памяти под стек C");
    out.stackCapacity = info.stackEnd - info.stackBase;
    out.localBytes = size;
    size = llvm::alignTo(std::max<uint64_t>(1, size), 16u);
    if (size > out.stackCapacity) throw std::runtime_error("Кадр C не помещается в стек");
    out.frameBytes = size;
    Reg zero = literal(0);
    frame = out.temp();
    out.frameReg = frame;
    out.emit(Op::op_load32, {frame, zero, stackPointer});
    const Reg top = out.temp();
    out.framePatch = out.code.size();
    out.emit(Op::op_addi, {top, frame, static_cast<int64_t>(size)});
    // До изменения указателя проверяем последний байт кадра обычным доступом VM
    out.emit(Op::op_load8, {out.temp(), top, -1});
    out.emit(Op::op_store32, {top, zero, stackPointer});
    out.frameReady = out.code.size();
    for (auto [dst, offset] : offsets) {
        if (offset) out.emit(Op::op_addi, {dst, frame, offset});
        else out.emit(Op::op_mov, {dst, frame});
    }
}

void Selector::dynamicAlloc(const llvm::AllocaInst& slot) {
    auto stride = info.dl.getTypeAllocSize(slot.getAllocatedType()).getFixedValue();
    if (stride > maxRam || !slot.getArraySize()->getType()->isIntegerTy(32))
        throw std::runtime_error("Динамический alloca требует размер i32 и элемент в пределах ОЗУ");
    const Reg ptr = reg(&slot), zero = literal(0);
    out.emit(Op::op_load32, {ptr, zero, stackPointer});
    if (stride == 0) return;
    const Reg count = get(slot.getArraySize());
    const Label valid = out.label();
    // Проверяем число элементов до умножения, иначе большой размер может превратиться в малый
    out.emit(Op::op_bgeu, {literal(out.stackCapacity / stride), count, valid});
    out.emit(Op::op_load8, {out.temp(), zero, -1});
    out.mark(valid);
    const Reg size = out.temp(), top = out.temp();
    out.emit(Op::op_muli, {size, count, static_cast<int64_t>(stride)});
    out.emit(Op::op_addi, {size, size, 15});
    out.emit(Op::op_andi, {size, size, -16});
    out.emit(Op::op_add, {top, ptr, size});
    out.emit(Op::op_load8, {out.temp(), top, -1});
    out.emit(Op::op_store32, {top, zero, stackPointer});
}

// Указатель со смещением потребляет единственная загрузка или запись.
// Ограниченный диапазон исключает перенос через 2^32 в допустимую ОЗУ
bool Selector::displacement(const llvm::GetElementPtrInst& ins, int64_t& offset) const {
    if (!ins.hasOneUse() || ins.getPointerAddressSpace() || !ins.hasAllConstantIndices()) return false;
    auto* user = *ins.user_begin();
    if (auto* st = llvm::dyn_cast<llvm::StoreInst>(user)) {
        if (st->getPointerOperand() != &ins || st->getValueOperand()->getType()->isIntegerTy(64)) return false;
    } else if (!llvm::isa<llvm::LoadInst>(user) || user->getType()->isIntegerTy(64)) return false;
    llvm::APInt delta(32, 0);
    if (!ins.accumulateConstantOffset(info.dl, delta)) return false;
    offset = delta.getSExtValue();
    return delta.isSignedIntN(30);
}

const llvm::SExtInst* Selector::signedRead(const llvm::Value* value) {
    if (!llvm::isa<llvm::LoadInst>(value) || !value->hasOneUse() ||
        !(value->getType()->isIntegerTy(8) || value->getType()->isIntegerTy(16))) return nullptr;
    auto* cast = llvm::dyn_cast<llvm::SExtInst>(*value->user_begin());
    return cast && cast->getType()->isIntegerTy(32) ? cast : nullptr;
}

void Selector::gep(const llvm::GetElementPtrInst& ins) {
    int64_t offset;
    if (displacement(ins, offset)) return;
    llvm::SmallMapVector<llvm::Value*, llvm::APInt, 4> variables;
    llvm::APInt constant(32, 0);
    if (ins.getPointerAddressSpace() || !ins.collectOffset(info.dl, 32, variables, constant))
        throw std::runtime_error("Не удалось вычислить адрес элемента");

    Reg base = 0;
    if (const auto* c = llvm::dyn_cast<llvm::Constant>(ins.getPointerOperand()))
        constant += info.constant(c);
    else base = get(ins.getPointerOperand());
    for (const auto& item : variables) {
        const auto* index = item.first;
        const auto stride = item.second.getSExtValue();
        Reg offset = index->getType()->isIntegerTy(64) ? wide(index).lo : get(index, true);
        if (stride != 1) {
            auto multiple = out.temp();
            out.emit(Op::op_muli, {multiple, offset, stride});
            offset = multiple;
        }
        if (base) {
            auto sum = out.temp();
            out.emit(Op::op_add, {sum, base, offset});
            base = sum;
        } else base = offset;
    }
    const Reg dst = reg(&ins);
    if (!base) out.emit(Op::op_iconst, {dst, constant.getSExtValue()});
    else if (constant.isZero()) out.emit(Op::op_mov, {dst, base});
    else out.emit(Op::op_addi, {dst, base, constant.getSExtValue()});
}

void Selector::access(const llvm::Instruction& ins) {
    const auto* store = llvm::dyn_cast<llvm::StoreInst>(&ins);
    if (ins.isAtomic()) throw std::runtime_error("Атомарная память пока недоступна");
    auto* type = store ? store->getValueOperand()->getType() : ins.getType();
    auto* ptr = store ? store->getPointerOperand() : ins.getOperand(0);
    int64_t offset = 0;
    if (auto* index = llvm::dyn_cast<llvm::GetElementPtrInst>(ptr)) {
        int64_t delta;
        if (displacement(*index, delta)) {
            ptr = index->getPointerOperand();
            offset = delta;
        }
    }
    const Reg address = get(ptr);
    if (type->isFloatTy()) {
        const Reg word = out.temp();
        if (store) {
            out.emit(Op::op_fbits, {word, get(store->getValueOperand())});
            out.emit(Op::op_store32, {word, address, offset});
        } else {
            out.emit(Op::op_load32, {word, address, offset});
            out.emit(Op::op_fvalue, {reg(&ins), word});
        }
        return;
    }
    if (type->isDoubleTy()) {
        Reg value = store ? get(store->getValueOperand()) : reg(&ins);
        out.emit(store ? Op::op_storef64 : Op::op_loadf64, {value, address, offset});
        return;
    }
    const int bits = width(type);
    Op op;
    switch (bits) {
    case 1:
    case 8: op = store ? Op::op_store8 : Op::op_load8; break;
    case 16: op = store ? Op::op_store16 : Op::op_load16; break;
    case 32: op = store ? Op::op_store32 : Op::op_load32; break;
    default: throw std::runtime_error("Недоступная ширина доступа к памяти");
    }
    if (auto* cast = signedRead(&ins)) {
        out.emit(bits == 8 ? Op::op_load8s : Op::op_load16s, {reg(cast), address, offset});
        return;
    }
    Reg value = store ? get(store->getValueOperand()) : reg(&ins);
    out.emit(op, {value, address, offset});
    if (bits == 1 && !store) narrow(value, 1);
}

} // namespace d2cc
