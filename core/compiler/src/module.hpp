#pragma once

#include "code.hpp"

#include <llvm/ADT/DenseMap.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/Module.h>

namespace d2cc {

constexpr int stackPointer = 4;
constexpr uint32_t globalsBase = 4096;

std::string describe(const llvm::Value& v);
int width(llvm::Type* type);
char regType(llvm::Type* type);
int64_t signed32(uint64_t value);

struct ModuleInfo {
    explicit ModuleInfo(const llvm::Module& module) : dl(module.getDataLayout()) {}
    const llvm::DataLayout& dl;
    llvm::DenseMap<const llvm::GlobalValue*, uint32_t> addresses;
    std::vector<const llvm::Function*> functions;
    llvm::DenseMap<const llvm::Function*, uint32_t> outgoingBytes;
    uint32_t heapBase = 0;
    uint32_t stackBase = 0;
    uint32_t stackEnd = 0;

    uint32_t address(const llvm::GlobalValue* symbol) const;
    uint32_t constant(const llvm::Constant* value) const;
    int prototype(llvm::FunctionType* type) const;
};

void layout(llvm::Module& module, ModuleInfo& info, Program& program, uint32_t stack);
void initializeStack(const ModuleInfo& info, Program& program);
Function lower(const llvm::Function& fn, const ModuleInfo& info);

} // namespace d2cc
