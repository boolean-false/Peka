#include "selector.hpp"

#include <llvm/IR/DebugInfoMetadata.h>
#include <algorithm>

namespace d2cc {
namespace {

std::string location(const llvm::Instruction& ins) {
    const auto& loc = ins.getDebugLoc();
    if (!loc || !loc.getLine()) return {};
    return loc->getFilename().str() + ":" + std::to_string(loc.getLine()) + ":" + std::to_string(loc.getCol());
}

bool hasPhi(const llvm::BasicBlock* bb) {
    return llvm::isa<llvm::PHINode>(bb->front());
}

bool folded(const llvm::CmpInst& cmp) {
    if (!cmp.hasOneUse()) return false;
    auto* user = *cmp.user_begin();
    const auto* select = llvm::dyn_cast<llvm::SelectInst>(user);
    return llvm::isa<llvm::BranchInst>(user) || (select && select->getCondition() == &cmp);
}

struct FloatBranch {
    Op op = Op::invalid;
    bool swapOperands = false;
    bool swapTargets = false;
};

// Не инвертируем < через >= на вещественных числах. Для NaN
// оба сравнения ложны, поэтому меняем местами сами ветви
FloatBranch ruleFor(const llvm::FCmpInst& cmp) {
    using Cmp = llvm::CmpInst;
    switch (cmp.getPredicate()) {
    case Cmp::FCMP_OEQ: return {Op::op_beq};
    case Cmp::FCMP_UNE: return {Op::op_bne};
    case Cmp::FCMP_OLT: return {Op::op_blt};
    case Cmp::FCMP_OGE: return {Op::op_bge};
    case Cmp::FCMP_OGT: return {Op::op_blt, true};
    case Cmp::FCMP_OLE: return {Op::op_bge, true};
    case Cmp::FCMP_UGE: return {Op::op_blt, false, true};
    case Cmp::FCMP_ULT: return {Op::op_bge, false, true};
    case Cmp::FCMP_ULE: return {Op::op_blt, true, true};
    case Cmp::FCMP_UGT: return {Op::op_bge, true, true};
    default: return {};
    }
}

Op inverse(Op op) {
    switch (op) {
    case Op::op_beq: return Op::op_bne;
    case Op::op_bne: return Op::op_beq;
    case Op::op_blt: return Op::op_bge;
    case Op::op_bge: return Op::op_blt;
    case Op::op_bltu: return Op::op_bgeu;
    case Op::op_bgeu: return Op::op_bltu;
    default: throw std::logic_error("Неизвестный целочисленный переход");
    }
}

} // namespace

Reg Selector::reg(const llvm::Value* v) {
    auto& id = values[v];
    if (!id) id = out.temp(regType(v->getType()));
    return id;
}

Reg Selector::literal(int64_t value) {
    const auto dst = out.temp();
    out.emit(Op::op_iconst, {dst, signed32(value)});
    return dst;
}

Reg Selector::get(const llvm::Value* v, bool sign) {
    auto* type = v->getType();
    if (type->isDoubleTy() || type->isFloatTy()) {
        if (auto* fp = llvm::dyn_cast<llvm::ConstantFP>(v)) {
            const auto dst = out.temp('d');
            if (type->isFloatTy() && !fp->getValueAPF().isFinite()) {
                const auto bits = fp->getValueAPF().bitcastToAPInt().getSExtValue();
                out.emit(Op::op_fvalue, {dst, literal(bits)});
            } else {
                const llvm::APFloat d(fp->getValueAPF().convertToDouble());
                out.emit(Op::op_dconst, {dst, d.bitcastToAPInt().getSExtValue()});
            }
            return dst;
        }
        if (llvm::isa<llvm::UndefValue>(v)) return get(llvm::ConstantFP::get(type, 0.0));
        if (llvm::isa<llvm::Constant>(v)) throw std::runtime_error("Неизвестная константа f64");
        return reg(v);
    }
    const int bits = width(type);
    if (llvm::isa<llvm::UndefValue>(v)) return literal(0);
    if (const auto* c = llvm::dyn_cast<llvm::Constant>(v)) {
        const auto n = llvm::APInt(32, info.constant(c)).zextOrTrunc(bits);
        return literal(sign ? n.getSExtValue() : signed32(n.getZExtValue()));
    }
    return sign ? extend(reg(v), bits) : reg(v);
}

Condition Selector::compare(const llvm::ICmpInst& ins) {
    if (ins.getOperand(0)->getType()->isIntegerTy(64)) return wideCompare(ins);
    using Cmp = llvm::CmpInst;
    const auto pred = ins.getPredicate();
    Reg a = get(ins.getOperand(0), ins.isSigned());
    Reg b = get(ins.getOperand(1), ins.isSigned());
    switch (pred) {
    case Cmp::ICMP_EQ: return {Op::op_beq, a, b};
    case Cmp::ICMP_NE: return {Op::op_bne, a, b};
    case Cmp::ICMP_SLT: return {Op::op_blt, a, b};
    case Cmp::ICMP_SGE: return {Op::op_bge, a, b};
    case Cmp::ICMP_SGT: return {Op::op_blt, b, a};
    case Cmp::ICMP_SLE: return {Op::op_bge, b, a};
    case Cmp::ICMP_ULT: return {Op::op_bltu, a, b};
    case Cmp::ICMP_UGE: return {Op::op_bgeu, a, b};
    case Cmp::ICMP_UGT: return {Op::op_bltu, b, a};
    case Cmp::ICMP_ULE: return {Op::op_bgeu, b, a};
    default: throw std::logic_error("Неизвестный предикат icmp");
    }
}

Condition Selector::compare(const llvm::FCmpInst& cmp) {
    const auto rule = ruleFor(cmp);
    Reg x = get(cmp.getOperand(0)), y = get(cmp.getOperand(1));
    if (rule.swapOperands) std::swap(x, y);
    return {rule.op, x, y, rule.swapTargets};
}

Condition Selector::test(const llvm::Value* v) {
    if (auto* cmp = llvm::dyn_cast<llvm::FCmpInst>(v); cmp && folded(*cmp) && ruleFor(*cmp).op != Op::invalid)
        return compare(*cmp);
    if (auto* cmp = llvm::dyn_cast<llvm::ICmpInst>(v); cmp && folded(*cmp)) return compare(*cmp);
    return {Op::op_bne, get(v), literal(0)};
}

void Selector::boolean(Reg dst, Condition cond) {
    Label done = out.label();
    out.emit(Op::op_iconst, {dst, !cond.negate});
    out.emit(cond.op, {cond.lhs, cond.rhs, done});
    out.emit(Op::op_iconst, {dst, cond.negate});
    out.mark(done);
}

void Selector::select(const llvm::SelectInst& ins) {
    Label other = out.label(), done = out.label();
    Reg dst = reg(&ins);
    auto cond = test(ins.getCondition());
    out.emit(cond.op, {cond.lhs, cond.rhs, other});
    out.emit(Op::op_mov, {dst, get(ins.getOperand(cond.negate ? 1 : 2))});
    out.emit(Op::op_jmp, {done});
    out.mark(other);
    out.emit(Op::op_mov, {dst, get(ins.getOperand(cond.negate ? 2 : 1))});
    out.mark(done);
}

void Selector::copies(const llvm::BasicBlock* from, const llvm::BasicBlock* to) {
    // Все входы PHI читаются до записи первого результата. В циклах возможен обмен a,b = b,a
    std::vector<std::pair<Reg, Reg>> pending;
    for (const auto& phi : to->phis()) {
        const auto* src = phi.getIncomingValueForBlock(from);
        if (src == &phi) continue;
        if (phi.getType()->isIntegerTy(64)) {
            const auto dst = wide(&phi), value = wide(src);
            const Pair temp = {out.temp(), out.temp()};
            out.emit(Op::op_mov, {temp.lo, value.lo});
            out.emit(Op::op_mov, {temp.hi, value.hi});
            pending.emplace_back(dst.lo, temp.lo);
            pending.emplace_back(dst.hi, temp.hi);
            continue;
        }
        const Reg tmp = out.temp(regType(phi.getType()));
        out.emit(Op::op_mov, {tmp, get(src)});
        pending.emplace_back(reg(&phi), tmp);
    }
    for (auto [dst, src] : pending) out.emit(Op::op_mov, {dst, src});
}

void Selector::jump(const llvm::BasicBlock* from, const llvm::BasicBlock* to) {
    copies(from, to);
    out.emit(Op::op_jmp, {blocks.at(to)});
}

void Selector::branchTo(const llvm::BranchInst& ins) {
    auto* from = ins.getParent();
    auto* yes = ins.getSuccessor(0);
    if (ins.isUnconditional()) return jump(from, yes);
    auto* no = ins.getSuccessor(1);
    auto cond = test(ins.getCondition());
    if (cond.negate) std::swap(yes, no);
    if (!llvm::isa<llvm::FCmpInst>(ins.getCondition()) &&
        (hasPhi(yes) || (!hasPhi(no) && from->getNextNode() == yes))) {
        std::swap(yes, no);
        cond.op = inverse(cond.op);
    }
    const auto label = hasPhi(yes) ? out.label() : blocks.at(yes);
    out.emit(cond.op, {cond.lhs, cond.rhs, label});
    jump(from, no);
    if (hasPhi(yes)) {
        out.mark(label);
        jump(from, yes);
    }
}

void Selector::switchTo(const llvm::SwitchInst& ins) {
    Reg key = get(ins.getCondition());
    struct Arm { const llvm::ConstantInt* value; Label dest; };
    std::vector<Arm> arms;
    std::vector<std::pair<Label, const llvm::BasicBlock*>> edges;
    for (auto item : ins.cases()) {
        auto* target = item.getCaseSuccessor();
        Label id = blocks.at(target);
        if (hasPhi(target)) {
            id = out.label();
            edges.emplace_back(id, target);
        }
        arms.push_back({item.getCaseValue(), id});
    }
    // Для больших switch ограничиваем путь до группы из нескольких соседних случаев
    const auto fallback = out.label();
    if (arms.size() >= 10)
        std::sort(arms.begin(), arms.end(), [](const Arm& x, const Arm& y) {
            return x.value->getZExtValue() < y.value->getZExtValue();
        });
    auto emit = [&](auto& self, size_t first, size_t last, bool tail) -> void {
        if (arms.size() >= 10 && last - first > 4) {
            size_t mid = first + (last - first) / 2;
            auto upper = out.label();
            out.emit(Op::op_bgeu, {key, get(arms[mid].value), upper});
            self(self, first, mid, false);
            out.mark(upper);
            self(self, mid, last, tail);
            return;
        }
        for (size_t i = first; i < last; ++i)
            out.emit(Op::op_beq, {key, get(arms[i].value), arms[i].dest});
        if (!tail) out.emit(Op::op_jmp, {fallback});
    };
    emit(emit, 0, arms.size(), true);
    out.mark(fallback);
    jump(ins.getParent(), ins.getDefaultDest());
    for (auto [id, target] : edges) {
        out.mark(id);
        jump(ins.getParent(), target);
    }
}

void Selector::instruction(const llvm::Instruction& ins) {
    if (llvm::isa<llvm::PHINode>(ins)) return;
    if (auto* slot = llvm::dyn_cast<llvm::AllocaInst>(&ins)) {
        if (!slot->isStaticAlloca()) dynamicAlloc(*slot);
        return;
    }
    if (llvm::isa<llvm::UnreachableInst>(ins)) {
        out.emit(Op::op_trap, {0});
        return;
    }
    if (auto* invoke = llvm::dyn_cast<llvm::CallInst>(&ins)) return call(*invoke);
    if (ins.getType()->isIntegerTy(64) ||
        (llvm::isa<llvm::CastInst, llvm::StoreInst>(ins) && ins.getOperand(0)->getType()->isIntegerTy(64)))
        return wideInstruction(ins);
    if (const auto* ret = llvm::dyn_cast<llvm::ReturnInst>(&ins)) {
        Reg result;
        if (resultBuffer) {
            const auto v = wide(ret->getReturnValue());
            out.emit(Op::op_store32, {v.lo, resultBuffer, 0});
            out.emit(Op::op_store32, {v.hi, resultBuffer, 4});
            result = resultBuffer;
        } else {
            result = ret->getReturnValue() ? get(ret->getReturnValue()) : literal(0);
        }
        if (frame) out.emit(Op::op_store32, {frame, literal(0), stackPointer});
        out.emit(Op::op_ret, {result});
        return;
    }
    if (auto* br = llvm::dyn_cast<llvm::BranchInst>(&ins)) return branchTo(*br);
    if (auto* sw = llvm::dyn_cast<llvm::SwitchInst>(&ins)) return switchTo(*sw);
    if (auto* cmp = llvm::dyn_cast<llvm::ICmpInst>(&ins)) {
        if (!folded(*cmp)) {
            const Reg result = reg(cmp);
            boolean(result, compare(*cmp));
        }
        return;
    }
    if (auto* cmp = llvm::dyn_cast<llvm::FCmpInst>(&ins)) {
        if (ruleFor(*cmp).op == Op::invalid) fcmp(*cmp);
        else if (!folded(*cmp)) {
            const Reg result = reg(cmp);
            boolean(result, compare(*cmp));
        }
        return;
    }
    if (auto* choice = llvm::dyn_cast<llvm::SelectInst>(&ins)) return select(*choice);
    if (ins.getOpcode() == llvm::Instruction::FNeg && (ins.getType()->isDoubleTy() || ins.getType()->isFloatTy())) {
        // Отрицательный ноль сохраняет знак результата и для нулевого операнда
        const Reg zero = get(llvm::ConstantFP::getNegativeZero(ins.getType()));
        out.emit(Op::op_dsub, {reg(&ins), zero, get(ins.getOperand(0))});
        return;
    }
    if (auto* bin = llvm::dyn_cast<llvm::BinaryOperator>(&ins)) {
        if (bin->getType()->isDoubleTy() || bin->getType()->isFloatTy()) return floating(*bin);
        return integer(*bin);
    }
    if (auto* cast = llvm::dyn_cast<llvm::CastInst>(&ins)) return convert(*cast);
    if (auto* index = llvm::dyn_cast<llvm::GetElementPtrInst>(&ins)) return gep(*index);
    if (llvm::isa<llvm::LoadInst, llvm::StoreInst>(ins)) return access(ins);
    if (llvm::isa<llvm::FreezeInst>(ins)) {
        out.emit(Op::op_mov, {reg(&ins), get(ins.getOperand(0))});
        return;
    }
    throw std::runtime_error(std::string("Нет перевода операции ") + ins.getOpcodeName());
}

Function Selector::run(bool forceFrame) {
    out.name = function.getName().str();
    if (function.getReturnType()->isIntegerTy(64)) resultBuffer = out.temp();
    else out.result = regType(function.getReturnType());
    for (const auto& arg : function.args()) {
        if (arg.getType()->isIntegerTy(64)) wide(&arg);
        else reg(&arg);
    }
    if (function.isVarArg()) vaBase = out.temp();
    out.params = static_cast<int>(out.types.size());
    for (const auto& bb : function) blocks[&bb] = out.label();
    reserveFrame(forceFrame);
    for (const auto& bb : function) {
        out.mark(blocks.at(&bb));
        for (const auto& ins : bb) {
            out.source = location(ins);
            try {
                instruction(ins);
            } catch (const std::runtime_error& error) {
                const std::string prefix = out.source.empty() ? "" : out.source + "  ";
                throw std::runtime_error(prefix + error.what() + "\n" + describe(ins));
            }
        }
    }
    if (out.types.empty()) out.temp();
    return allocate(out);
}

Function lower(const llvm::Function& fn, const ModuleInfo& info) {
    try {
        return Selector(fn, info).run();
    } catch (const NeedFrame&) {
        return Selector(fn, info).run(true);
    }
}

} // namespace d2cc
