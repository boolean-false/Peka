#include "module.hpp"

#include <llvm/IR/Instructions.h>
#include <llvm/IR/Operator.h>

#include <algorithm>

namespace d2cc {

int64_t signed32(uint64_t value) {
    return llvm::APInt(32, static_cast<uint32_t>(value)).getSExtValue();
}

uint32_t ModuleInfo::address(const llvm::GlobalValue* symbol) const {
    auto entry = addresses.find(symbol);
    if (entry == addresses.end())
        throw std::runtime_error("Не определён символ " + symbol->getName().str());
    return entry->second;
}

uint32_t ModuleInfo::constant(const llvm::Constant* v) const {
    if (auto* i = llvm::dyn_cast<llvm::ConstantInt>(v)) {
        if (i->getBitWidth() <= 32) return static_cast<uint32_t>(i->getZExtValue());
    }
    if (llvm::isa<llvm::ConstantPointerNull>(v)) return 0;
    if (auto* g = llvm::dyn_cast<llvm::GlobalValue>(v)) return address(g);
    if (auto* gep = llvm::dyn_cast<llvm::GEPOperator>(v)) {
        llvm::APInt offset(32, 0);
        if (gep->getPointerAddressSpace() == 0 && gep->accumulateConstantOffset(dl, offset))
            return constant(llvm::cast<llvm::Constant>(gep->getPointerOperand())) + offset.getZExtValue();
    }
    if (auto* expr = llvm::dyn_cast<llvm::ConstantExpr>(v)) {
        switch (expr->getOpcode()) {
        case llvm::Instruction::IntToPtr:
        case llvm::Instruction::PtrToInt:
        case llvm::Instruction::BitCast:
            return constant(expr->getOperand(0));
        case llvm::Instruction::Add:
            return constant(expr->getOperand(0)) + constant(expr->getOperand(1));
        case llvm::Instruction::Sub:
            return constant(expr->getOperand(0)) - constant(expr->getOperand(1));
        default: break;
        }
    }
    throw std::runtime_error("Неизвестная константа  " + describe(*v));
}

namespace {

uint64_t sizeOf(const llvm::DataLayout& dl, llvm::Type* type) {
    if (!type->isSized() || dl.getTypeAllocSize(type).isScalable())
        throw std::runtime_error("Объект не имеет постоянного размера");
    return dl.getTypeAllocSize(type).getFixedValue();
}

void put(std::vector<uint8_t>& data, uint32_t address, uint64_t value, unsigned bytes) {
    for (unsigned i = 0; i < bytes; ++i) {
        data.at(address + i) = static_cast<uint8_t>(value);
        value >>= 8;
    }
}

void initialize(const ModuleInfo& info, const llvm::Constant* c, std::vector<uint8_t>& data, uint32_t dst) {
    if (c->isNullValue() || llvm::isa<llvm::UndefValue>(c)) return;
    llvm::Type* type = c->getType();
    if (auto* array = llvm::dyn_cast<llvm::ArrayType>(type)) {
        auto stride = sizeOf(info.dl, array->getElementType());
        if (!stride) return;
        if (auto* raw = llvm::dyn_cast<llvm::ConstantDataArray>(c); raw && raw->isString()) {
            auto str = raw->getAsString();
            std::copy(str.begin(), str.end(), data.begin() + dst);
            return;
        }
        for (unsigned i = 0; i < array->getNumElements(); ++i)
            initialize(info, c->getAggregateElement(i), data, dst + i * stride);
    } else if (auto* structure = llvm::dyn_cast<llvm::StructType>(type)) {
        const auto* record = info.dl.getStructLayout(structure);
        for (unsigned i = 0; i < structure->getNumElements(); ++i)
            initialize(info, c->getAggregateElement(i), data, dst + record->getElementOffset(i));
    } else if (auto* fp = llvm::dyn_cast<llvm::ConstantFP>(c); fp && (type->isDoubleTy() || type->isFloatTy())) {
        put(data, dst, fp->getValueAPF().bitcastToAPInt().getZExtValue(), type->isFloatTy() ? 4 : 8);
    } else if (auto* i = llvm::dyn_cast<llvm::ConstantInt>(c); i && type->isIntegerTy(64)) {
        put(data, dst, i->getZExtValue(), 8);
    } else {
        const unsigned bits = width(type);
        put(data, dst, info.constant(c), (bits + 7) / 8);
    }
}

using Region = std::pair<uint32_t, uint32_t>;

std::vector<Region> usage(ModuleInfo& info, uint32_t ram) {
    std::vector<Region> buffers;
    for (const auto* f : info.functions) {
        for (const auto& bb : *f) {
            for (const auto& ins : bb) {
                const auto* call = llvm::dyn_cast<llvm::CallInst>(&ins);
                if (call && !call->getIntrinsicID()) {
                    uint64_t bytes = call->getType()->isIntegerTy(64) ? 8 : 0;
                    for (unsigned i = call->getFunctionType()->getNumParams(); i < call->arg_size(); ++i) {
                        auto* t = call->getArgOperand(i)->getType();
                        bytes += t->isIntegerTy(64) || t->isDoubleTy() ? 8 : 4;
                    }
                    if (bytes > maxRam) throw std::runtime_error("Слишком много аргументов вызова");
                    if (bytes) info.outgoingBytes[f] = std::max(info.outgoingBytes.lookup(f), uint32_t(bytes));
                }
                if (!call || !call->getCalledFunction() || call->getCalledFunction()->getName() != "d2_sys_buffer"
                    || call->arg_size() != 3) continue;
                auto* addr = llvm::dyn_cast<llvm::ConstantInt>(call->getArgOperand(1));
                auto* length = llvm::dyn_cast<llvm::ConstantInt>(call->getArgOperand(2));
                if (!addr || !length || !addr->getType()->isIntegerTy(32) || !length->getType()->isIntegerTy(32))
                    throw std::runtime_error("Адрес и размер буфера должны быть 32-битными константами");
                const auto begin = addr->getZExtValue();
                const auto end = begin + length->getZExtValue();
                if (begin < globalsBase || begin == end || end > ram)
                    throw std::runtime_error("Неверные границы буфера в ОЗУ");
                buffers.emplace_back(begin, end);
            }
        }
    }
    std::sort(buffers.begin(), buffers.end());
    buffers.erase(std::unique(buffers.begin(), buffers.end()), buffers.end());
    return buffers;
}

} // namespace

void layout(llvm::Module& module, ModuleInfo& info, Program& program, uint32_t stack) {
    const auto buffers = usage(info, program.ram);
    auto buffer = buffers.begin();
    uint64_t next = 0;
    // Нулевые объекты в конце ОЗУ не увеличивают размер образа
    std::vector<llvm::GlobalVariable*> objects;
    for (auto& var : module.globals()) {
        if (var.isDeclaration()) {
            if (var.use_empty()) continue;
            throw std::runtime_error("Нет определения переменной " + var.getName().str());
        }
        if (var.isThreadLocal() || var.getAddressSpace() != 0 || var.hasAppendingLinkage())
            throw std::runtime_error("Неподдерживаемое размещение " + var.getName().str());
        objects.push_back(&var);
    }
    std::stable_partition(objects.begin(), objects.end(), [](const auto* var) {
        return !var->getInitializer()->isNullValue();
    });
    // Первый проход назначает адреса. Указатели могут ссылаться на последующие объекты
    uint32_t initialized = 0;
    for (const auto* object : objects) {
        const auto& var = *object;
        auto* type = var.getValueType();
        const auto size = sizeOf(info.dl, type);
        const auto alignment = var.getAlign().value_or(info.dl.getABITypeAlign(type));
        next = llvm::alignTo(std::max<uint64_t>(next, globalsBase), alignment);
        // Адреса растут. Занятые хостом области пропускаем по порядку
        while (buffer != buffers.end() && (next >= buffer->first || size > buffer->first - next)) {
            if (next < buffer->second) next = llvm::alignTo(buffer->second, alignment);
            ++buffer;
        }
        if (next > program.ram || size > program.ram - next)
            throw std::runtime_error("Данные не помещаются в ОЗУ  " + var.getName().str());
        info.addresses[&var] = static_cast<uint32_t>(next);
        next += size;
        if (!var.getInitializer()->isNullValue()) initialized = next;
    }
    program.dataEnd = next;
    program.data.resize(initialized, 0);
    uint32_t freeStart = std::max(program.dataEnd, globalsBase);
    for (; buffer != buffers.end(); ++buffer) freeStart = std::max(freeStart, buffer->second);
    info.heapBase = llvm::alignTo(freeStart, 16u);
    const uint32_t base = std::max(info.heapBase, program.ram > stack ? program.ram - stack : 0u);
    info.stackBase = llvm::alignTo(base, 16u);
    info.stackEnd = program.ram;
    for (auto& var : module.globals()) {
        if (!var.hasInitializer()) continue;
        initialize(info, var.getInitializer(), program.data, info.address(&var));
    }
}

void initializeStack(const ModuleInfo& info, Program& program) {
    // Только после распределения регистров известно, нужен ли стек хотя бы одной функции
    for (const auto& fn : program.functions) {
        if (!fn.frameBytes) continue;
        if (program.data.size() < 8) program.data.resize(8, 0);
        put(program.data, stackPointer, info.stackBase, 4);
        program.dataEnd = std::max<uint32_t>(program.dataEnd, 8);
        break;
    }
    while (!program.data.empty() && program.data.back() == 0) program.data.pop_back();
}

} // namespace d2cc
