#include "code.hpp"

#include <cmath>
#include <cstring>
#include <iomanip>
#include <limits>
#include <sstream>

namespace d2cc {
namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

class Writer {
    std::vector<uint8_t>& bytes;

public:
    explicit Writer(std::vector<uint8_t>& out) : bytes(out) {}

    void number(uint64_t value, unsigned width) {
        for (unsigned i = 0; i < width; ++i) {
            bytes.push_back(static_cast<uint8_t>(value));
            value >>= 8;
        }
    }

    void text(std::string_view value) {
        bytes.insert(bytes.end(), value.begin(), value.end());
    }
};

void checkTypes(const Program& program, const Function& fn, const Instruction& ins) {
    const auto& a = ins.args;
    auto reg = [&](int pos) { return fn.types.at(a.at(pos) - 1); };
    switch (ins.op) {
    case Op::op_call:
    case Op::op_calli: {
        const auto& target = program.functions.at(a[ins.op == Op::op_call ? 1 : 3] - 1);
        require(reg(0) == target.result, "Неверный тип результата вызова");
        require(fn.types.substr(a[2] - 1, target.params) == target.types.substr(0, target.params),
                "Неверное окно параметров при вызове " + target.name);
        break;
    }
    case Op::op_ret:
        require(reg(0) == fn.result, "Неверный тип возвращаемого значения");
        break;
    case Op::op_sys:
        require(a[1] >= 0 && a[1] <= 65535, "Неверный номер порта");
        break;
    default:
        if (spec(ins.op).form.substr(0, 2) == "rr")
            require(reg(0) == reg(1), "Операнды разных типов");
    }
}

void writeFunction(const Program& program, const Function& fn, Writer& out, std::ostream& listing) {
    require(!fn.types.empty() && fn.types.size() <= maxRegisters &&
            fn.params >= 0 && size_t(fn.params) <= fn.types.size(), "Неверный размер кадра");
    require(fn.types.find_first_not_of("id") == std::string::npos, "Неверные типы регистров");
    require(!fn.code.empty() && fn.code.size() <= maxCode, "В функции должно быть от 1 до 4096 команд");
    require(terminal(fn.code.back().op),
            "Возможен выход за конец функции");

    out.number(fn.types.size(), 1);
    out.number(fn.params, 1);
    out.number(fn.result, 1);
    out.number(fn.code.size(), 2);
    out.text(fn.types);
    listing << "\n" << fn.name << "   параметров " << fn.params << "   регистров " << fn.types.size()
            << "   " << fn.types << " -> " << fn.result
            << "   стек " << fn.frameBytes << "   вытеснено " << fn.spillSlots << "\n";
    int pc = 0;
    for (const auto& ins : fn.code) {
        auto [name, form] = spec(ins.op);
        require(ins.op != Op::invalid && form.size() == ins.args.size(), "Неверная форма команды");
        out.number(static_cast<uint8_t>(ins.op), 1);
        listing << std::setw(4) << ++pc << "  " << name;
        for (size_t i = 0; i < form.size(); ++i) {
            const auto v = ins.args[i];
            const char kind = form[i];
            if (kind != 'n') listing << " " << v;
            switch (kind) {
            case 'p':
                require(v >= 1 && size_t(v) <= fn.code.size(), "Неверная цель перехода");
                out.number(v, 2);
                break;
            case 'f':
                require(v >= 1 && size_t(v) <= program.functions.size(), "Нет такой функции");
                out.number(v, 2);
                break;
            case 'k':
                require(v >= INT32_MIN && v <= INT32_MAX, "Константа не помещается в i32");
                out.number(v, 4);
                break;
            case 'n': {
                double d;
                static_assert(sizeof(d) == sizeof(v) && std::numeric_limits<double>::is_iec559);
                std::memcpy(&d, &v, sizeof(v));
                require(std::isfinite(d), "Ожидается конечное число f64");
                listing << ' ' << std::setprecision(17) << d;
                out.number(v, 8);
                break;
            }
            default:
                require(v >= 1 && size_t(v) <= fn.types.size(), "Неверный регистр");
                require(kind == 'r' || fn.types[v - 1] == kind, "Неверный тип регистра");
                out.number(v, 1);
            }
        }
        checkTypes(program, fn, ins);
        if (!ins.source.empty()) listing << "    " << ins.source;
        listing << '\n';
    }
}

} // namespace

Artifact encode(const Program& program) {
    require(program.entry > 0 && size_t(program.entry) <= program.functions.size() &&
            program.functions.size() <= maxFunctions, "Неверная точка входа или число функций");
    require(program.ram > 0 && program.ram <= maxRam && program.data.size() <= program.ram &&
            program.dataEnd <= program.ram, "Данные не помещаются в ОЗУ");
    require(program.data.size() <= maxFile, "Начальные данные больше 4 МиБ");

    Artifact result;
    result.functions = program.functions.size();
    result.dataEnd = program.dataEnd;
    Writer out(result.bytes);
    Op last = Op::invalid;
    for (const auto& fn : program.functions)
        for (const auto& ins : fn.code)
            if (ins.op > last) last = ins.op;
    out.text(last > Op::op_trap ? "D2IR\4" : last > Op::op_fill ? "D2IR\3" : "D2IR\2");
    out.number(result.functions, 2);
    out.number(program.entry, 2);
    out.number(program.ram, 4);
    out.number(program.data.size(), 4);
    result.bytes.insert(result.bytes.end(), program.data.begin(), program.data.end());
    std::ostringstream listing;
    for (const auto& fn : program.functions) {
        try {
            writeFunction(program, fn, out, listing);
        } catch (const std::runtime_error& error) {
            throw std::runtime_error(fn.name + "  " + error.what());
        }
        result.instructions += fn.code.size();
        require(result.instructions <= maxInstructions, "Больше 262144 команд в образе");
        require(result.bytes.size() <= maxFile, "Образ больше 4 МиБ");
    }
    result.listing = listing.str();
    return result;
}

} // namespace d2cc
