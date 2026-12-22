#include "module.hpp"

#include <llvm/IR/Dominators.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Transforms/Utils/BasicBlockUtils.h>
#include <llvm/Transforms/Utils/Local.h>
#include <llvm/Transforms/Utils/PromoteMemToReg.h>

namespace d2cc {

std::string describe(const llvm::Value& v) {
    std::string text;
    llvm::raw_string_ostream out(text);
    v.print(out);
    return text;
}

int width(llvm::Type* type) {
    if (type->isPointerTy() && type->getPointerAddressSpace() == 0) return 32;
    if (type->isIntegerTy() && type->getIntegerBitWidth() <= 32)
        return static_cast<int>(type->getIntegerBitWidth());
    std::string text;
    llvm::raw_string_ostream out(text);
    type->print(out);
    throw std::runtime_error("Не поддержан тип " + text);
}

char regType(llvm::Type* type) {
    if (type->isVoidTy()) return 'i';
    if (type->isDoubleTy() || type->isFloatTy()) return 'd';
    width(type);
    return 'i';
}

int ModuleInfo::prototype(llvm::FunctionType* type) const {
    for (auto* f : functions)
        if (f->getFunctionType() == type) return static_cast<int>(address(f));
    return 0;
}

namespace {

// Локальные скаляры без наблюдаемого адреса живут в регистрах даже при -O0
void simplify(llvm::Function& f) {
    llvm::EliminateUnreachableBlocks(f);
    llvm::DominatorTree dom(f);
    for (;;) {
        llvm::SmallVector<llvm::AllocaInst*, 16> candidates;
        for (auto& ins : f.getEntryBlock()) {
            auto* slot = llvm::dyn_cast<llvm::AllocaInst>(&ins);
            if (slot && llvm::isAllocaPromotable(slot)) candidates.push_back(slot);
        }
        if (candidates.empty()) break;
        llvm::PromoteMemToReg(candidates, dom);
    }
    // Clang при -O0 оставляет лишние расширения даже для простого тернарного выражения
    llvm::SmallVector<llvm::WeakTrackingVH, 16> unused;
    for (auto& block : f)
        for (auto& ins : block)
            if (llvm::isInstructionTriviallyDead(&ins)) unused.push_back(&ins);
    llvm::RecursivelyDeleteTriviallyDeadInstructions(unused);
}

void checkFunction(llvm::Function& f) {
    if (f.arg_size() > maxRegisters) throw std::runtime_error("Больше 64 параметров у " + f.getName().str());
    if (f.hasPersonalityFn()) throw std::runtime_error("Обработка исключений пока недоступна");
    unsigned slots = f.getReturnType()->isIntegerTy(64) ? 1 : 0;
    if (!slots) regType(f.getReturnType());
    if (f.isVarArg()) ++slots;
    for (auto& arg : f.args()) {
        if (arg.getType()->isIntegerTy(64)) slots += 2;
        else {
            regType(arg.getType());
            ++slots;
        }
        if (arg.hasByValAttr() || arg.hasInAllocaAttr())
            throw std::runtime_error("Передача агрегата по значению в " + f.getName().str());
    }
    if (slots > maxRegisters) throw std::runtime_error("Аргументам нужно больше 64 регистров у " + f.getName().str());
}

} // namespace

void checkLayout(const llvm::Module& module) {
    const auto& layout = module.getDataLayout();
    if (!layout.isLittleEndian() || layout.getPointerSizeInBits() != 32 || layout.getIndexSizeInBits(0) != 32)
        throw std::runtime_error("Требуется LLVM IR с 32-битными указателями и порядком little-endian");
}

Artifact compile(llvm::Module& module, const Options& options) {
    if (!options.ram || options.ram > maxRam) throw std::runtime_error("Размер ОЗУ вне диапазона");
    if (llvm::verifyModule(module, &llvm::errs())) throw std::runtime_error("Некорректный модуль LLVM");
    checkLayout(module);
    ModuleInfo info(module);
    if (!module.alias_empty() || !module.ifunc_empty() || !module.getModuleInlineAsm().empty())
        throw std::runtime_error("Не поддержаны псевдонимы, ifunc и ассемблерные вставки");
    auto* entry = module.getFunction("main");
    if (!entry || entry->isDeclaration() || entry->isVarArg() || !entry->arg_empty() || !entry->getReturnType()->isIntegerTy(32))
        throw std::runtime_error("Нужна точка входа int main(void)");

    Program program;
    program.ram = options.ram;
    for (auto& f : module) {
        if (f.isDeclaration()) continue;
        checkFunction(f);
        simplify(f);
        info.functions.push_back(&f);
        if (info.functions.size() > maxFunctions) throw std::runtime_error("Более 4096 функций");
        info.addresses[&f] = info.functions.size();
    }
    program.entry = info.address(entry);
    if (!options.stack || options.stack > maxRam) throw std::runtime_error("Размер стека вне диапазона");
    layout(module, info, program, options.stack);
    for (const auto* f : info.functions) {
        try {
            program.functions.push_back(lower(*f, info));
        } catch (const std::runtime_error& error) {
            throw std::runtime_error(f->getName().str() + "  " + error.what());
        }
    }
    initializeStack(info, program);
    return encode(program);
}

} // namespace d2cc
