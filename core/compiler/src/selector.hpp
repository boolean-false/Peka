#pragma once

#include "module.hpp"

#include <llvm/IR/Instructions.h>

namespace d2cc {

struct Condition {
    Op op;
    Reg lhs, rhs;
    bool negate = false;
};

struct Pair {
    Reg lo, hi;
};

class Selector {
    const llvm::Function& function;
    const ModuleInfo& info;
    VirtualFunction out;
    llvm::DenseMap<const llvm::Value*, Reg> values;
    llvm::DenseMap<const llvm::Value*, Pair> pairs;
    llvm::DenseMap<const llvm::BasicBlock*, Label> blocks;
    Reg frame = 0;
    Reg resultBuffer = 0;
    Reg vaBase = 0;

    Reg reg(const llvm::Value* v);
    Reg get(const llvm::Value* v, bool sign = false);
    Reg literal(int64_t value);
    Reg extend(Reg src, int bits);
    void narrow(Reg dst, int bits);
    void instruction(const llvm::Instruction& ins);
    void integer(const llvm::BinaryOperator& ins);
    Pair wide(const llvm::Value* value);
    void wideInstruction(const llvm::Instruction& ins);
    void wideShift(const llvm::BinaryOperator& ins, Pair result, Pair value);
    void wideDivide(unsigned op, Pair result, Pair numerator, Pair divisor);
    Condition wideCompare(const llvm::ICmpInst& ins);
    void convert(const llvm::CastInst& ins);
    void toInteger(Reg dst, const llvm::Value* src, int bits, bool sign, bool saturate);
    void floating(const llvm::BinaryOperator& ins);
    void fcmp(const llvm::FCmpInst& ins);
    void fpClass(const llvm::CallInst& ins);
    Condition compare(const llvm::ICmpInst& ins);
    Condition compare(const llvm::FCmpInst& ins);
    Condition test(const llvm::Value* v);
    void boolean(Reg dst, Condition cond);
    void select(const llvm::SelectInst& ins);
    void copies(const llvm::BasicBlock* from, const llvm::BasicBlock* to);
    void jump(const llvm::BasicBlock* from, const llvm::BasicBlock* to);
    void branchTo(const llvm::BranchInst& ins);
    void switchTo(const llvm::SwitchInst& ins);
    void call(const llvm::CallInst& ins);
    void intrinsic(const llvm::CallInst& ins);
    void reserveFrame(bool force);
    void dynamicAlloc(const llvm::AllocaInst& slot);
    bool displacement(const llvm::GetElementPtrInst& ins, int64_t& offset) const;
    static const llvm::SExtInst* signedRead(const llvm::Value* value);
    void gep(const llvm::GetElementPtrInst& ins);
    void access(const llvm::Instruction& ins);

public:
    Selector(const llvm::Function& fn, const ModuleInfo& info) : function(fn), info(info) {}
    Function run(bool forceFrame = false);
};

} // namespace d2cc
