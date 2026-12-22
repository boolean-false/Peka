#include "d2cc/backend.hpp"

#include <llvm/ADT/DenseSet.h>
#include <llvm/Bitcode/BitcodeWriter.h>
#include <llvm/Config/llvm-config.h>
#include <llvm/IR/DiagnosticInfo.h>
#include <llvm/IR/DiagnosticPrinter.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/InstrTypes.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Verifier.h>
#include <llvm/IRReader/IRReader.h>
#include <llvm/Linker/Linker.h>
#include <llvm/Support/FileSystem.h>
#include <llvm/Support/FileUtilities.h>
#include <llvm/Support/InitLLVM.h>
#include <llvm/Support/Program.h>
#include <llvm/Support/SourceMgr.h>

#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <system_error>

namespace {
namespace fs = std::filesystem;
using Error = std::runtime_error;

struct Driver {
    d2cc::Options options;
    std::vector<std::string> inputs, flags;
    std::string output, listing, ir, sdk;
    std::string clang = std::getenv("CLANG") ? std::getenv("CLANG") : "clang";
    std::string opt = "-O1";
    bool compileOnly = false;
    bool stdlib = true;
    bool printfFloat = true;
};

void help() {
    std::cout << "d2cc <файлы .c, .ll, .bc> -o программа.d2 [параметры]\n"
              << "  -c                 собрать один модуль .bc для последующего связывания\n"
              << "  -nostdlib          отключить связывание с гостевой libc\n"
              << "  --no-printf-float  libc без вещественных форматов printf\n"
              << "  --ir путь          записать связанный LLVM IR\n"
              << "  --listing путь     записать команды D2IR\n"
              << "  --ram байты        объём ОЗУ, по умолчанию 1048576\n"
              << "  --stack байты      резерв стека C, по умолчанию 65536\n"
              << "  -fcommon -fwrapv -Wno-error=implicit-int  режимы Clang для старого C\n"
              << "  --clang путь       путь к Clang для исходников C\n"
              << "  --sdk каталог      каталог заголовков и libc D2\n"
              << "  -ffile-prefix-map=откуда=куда  изменить пути в __FILE__ и отладочных данных\n"
              << "  -O0..-O3           оптимизация Clang, по умолчанию -O1\n"
              << "  -I путь, -D, -U    опции препроцессора\n";
}

Driver parse(int argc, char** argv) {
    Driver d;
    auto exe = llvm::sys::fs::getMainExecutable(argv[0], reinterpret_cast<void*>(&help));
    d.sdk = (fs::u8path(exe).parent_path().parent_path() / "sdk").u8string();
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto next = [&]() -> std::string {
            if (++i >= argc || !*argv[i]) throw Error("Нет значения для " + arg);
            return argv[i];
        };
        if (arg == "-o" || arg == "--output") d.output = next();
        else if (arg == "-c") d.compileOnly = true;
        else if (arg == "-nostdlib") d.stdlib = false;
        else if (arg == "--no-printf-float") d.printfFloat = false;
        else if (arg == "--listing") d.listing = next();
        else if (arg == "--ir") d.ir = next();
        else if (arg == "--sdk") d.sdk = next();
        else if (arg == "--clang") d.clang = next();
        else if (arg == "--ram" || arg == "--stack") {
            auto& field = arg == "--ram" ? d.options.ram : d.options.stack;
            std::string value = next();
            auto last = value.data() + value.size();
            auto [ptr, ec] = std::from_chars(value.data(), last, field);
            if (ptr != last || ec != std::errc{} || !field || field > 67108864)
                throw Error(std::string(arg == "--ram" ? "ОЗУ" : "Стек") + " от 1 до 67108864 байт");
        } else if (arg == "-fno-strict-aliasing" || arg == "-fcommon" || arg == "-fwrapv" || arg == "-Wno-error=implicit-int" ||
                   arg.rfind("-ffile-prefix-map=", 0) == 0) {
            d.flags.push_back(arg);
        } else if (arg == "-O0" || arg == "-O1" || arg == "-O2" || arg == "-O3") {
            d.opt = arg;
        } else if (arg.rfind("-I", 0) == 0 || arg.rfind("-D", 0) == 0 || arg.rfind("-U", 0) == 0) {
            d.flags.push_back(arg.size() == 2 ? arg + next() : arg);
        } else if (arg.empty() || arg[0] == '-') {
            throw Error("Неизвестный параметр " + arg);
        } else {
            d.inputs.push_back(arg);
        }
    }
    if (d.inputs.empty() || d.output.empty()) throw Error("Укажите входные файлы и -o программа.d2");
    if (d.compileOnly && (d.inputs.size() != 1 || !d.listing.empty() || fs::u8path(d.output).extension() != ".bc"))
        throw Error("Для -c укажите один входной модуль и -o файл.bc без --listing");
    std::vector<std::string> used = d.inputs;
    for (const auto& dest : {d.output, d.ir, d.listing}) {
        if (dest.empty()) continue;
        for (const auto& other : used) {
            std::error_code ec;
            if (fs::equivalent(fs::u8path(other), fs::u8path(dest), ec) ||
                fs::weakly_canonical(fs::absolute(fs::u8path(other))) ==
                fs::weakly_canonical(fs::absolute(fs::u8path(dest))))
                throw Error("Путь используется дважды " + dest);
        }
        used.push_back(dest);
    }
    return d;
}

std::unique_ptr<llvm::Module> readIR(llvm::LLVMContext& ctx, llvm::StringRef path) {
    llvm::SMDiagnostic diag;
    auto module = llvm::parseIRFile(path, diag, ctx);
    if (!module) {
        diag.print("d2cc", llvm::errs());
        throw Error("LLVM не смог прочитать модуль");
    }
    if (llvm::verifyModule(*module, &llvm::errs())) throw Error("Некорректный модуль LLVM");
    return module;
}

std::unique_ptr<llvm::Module> readInput(llvm::LLVMContext& ctx, const std::string& path, const Driver& d) {
    const auto type = fs::u8path(path).extension();
    if (type == ".ll" || type == ".bc") return readIR(ctx, path);
    if (type != ".c") throw Error("Нужен файл .c, .ll или .bc  " + path);

    const auto clang = llvm::sys::findProgramByName(d.clang);
    if (!clang) throw Error("Не найден Clang  " + d.clang);
    llvm::SmallString<256> temp;
    if (auto ec = llvm::sys::fs::createTemporaryFile("d2cc", "ll", temp))
        throw Error("Не удалось создать временный файл  " + ec.message());
    llvm::FileRemover cleanup(temp);
    std::vector<std::string> command = {
        *clang, "-target", "i386-unknown-none", "-std=c11", "-D__D2CC__=1", "-ffreestanding", "-fno-builtin",
        d.opt, "-gline-tables-only", "-ffp-contract=off", "-fno-unroll-loops", "-fno-vectorize", "-fno-slp-vectorize",
        "-Wall", "-Wextra", "-I", d.sdk, "-S", "-emit-llvm", "-o", temp.str().str()
    };
    command.insert(command.end(), d.flags.begin(), d.flags.end());
    command.push_back("-I");
    command.push_back((fs::u8path(d.sdk) / "include").u8string());
    command.push_back("--");
    command.push_back(fs::absolute(fs::u8path(path)).u8string());
    std::vector<llvm::StringRef> refs(command.begin(), command.end());
    if (llvm::sys::ExecuteAndWait(*clang, refs) != 0) throw Error("Ошибка Clang в " + path);
    auto module = readIR(ctx, temp);
    module->setModuleIdentifier(path);
    return module;
}

// В разных единицах трансляции один и тот же struct имеет разные объекты Type.
// Неполный размер допустим только у внешнего массива верхнего уровня
bool compatible(const llvm::GlobalValue& a, const llvm::GlobalValue& b) {
    if (a.getValueID() != b.getValueID()) return false;
    if (const auto* fa = llvm::dyn_cast<llvm::Function>(&a)) {
        const auto& fb = llvm::cast<llvm::Function>(b);
        if (fa->getCallingConv() != fb.getCallingConv() || fa->getReturnType() != fb.getReturnType()) return false;
        // В старом C объявление f() без прототипа допустимо для таблицы адресов.
        // Вызовы с таким объявлением по-прежнему требуют совпадения сигнатур
        auto legacy = [](const llvm::Function& f, const llvm::Function& other) {
            if (!f.isDeclaration() || !f.isVarArg() || !f.arg_empty()) return false;
            for (const auto& use : f.uses()) {
                auto* call = llvm::dyn_cast<llvm::CallBase>(use.getUser());
                if (call && call->isCallee(&use) && call->getFunctionType() != other.getFunctionType()) return false;
            }
            return true;
        };
        if (legacy(*fa, fb) || legacy(fb, *fa)) return true;
    }
    using Types = std::pair<llvm::Type*, llvm::Type*>;
    const Types root{a.getValueType(), b.getValueType()};
    llvm::SmallVector<Types, 8> pending{root};
    llvm::DenseSet<Types> visited;
    while (!pending.empty()) {
        auto current = pending.pop_back_val();
        auto [x, y] = current;
        if (x == y || !visited.insert(current).second) continue;
        if (x->getTypeID() != y->getTypeID()) return false;
        if (const auto* array = llvm::dyn_cast<llvm::ArrayType>(x)) {
            const auto* other = llvm::cast<llvm::ArrayType>(y);
            const auto nx = array->getNumElements(), ny = other->getNumElements();
            if (nx != ny && !(current == root && ((!nx && a.isDeclaration()) || (!ny && b.isDeclaration()))))
                return false;
            pending.emplace_back(array->getElementType(), other->getElementType());
        } else if (const auto* record = llvm::dyn_cast<llvm::StructType>(x)) {
            const auto* other = llvm::cast<llvm::StructType>(y);
            if (record->isOpaque() || other->isOpaque() || record->isPacked() != other->isPacked() ||
                record->getNumElements() != other->getNumElements()) return false;
            for (unsigned i = 0; i < record->getNumElements(); ++i)
                pending.emplace_back(record->getElementType(i), other->getElementType(i));
        } else return false;
    }
    return true;
}

// Для автономных программ и входов .ll без библиотечных ссылок SDK не требуется
bool needsLibrary(const llvm::Module& module) {
    for (const auto& symbol : module.global_values()) {
        if (!symbol.isDeclaration() || symbol.use_empty()) continue;
        auto name = symbol.getName();
        if (!name.starts_with("llvm.") && !name.starts_with("__d2_") &&
            name != "d2_sys" && name != "d2_sys_buffer" && name != "d2_fill" && name != "d2_move") return true;
    }
    return false;
}

void linkLibrary(llvm::Module& module, const Driver& d) {
    auto path = (fs::u8path(d.sdk) / (d.printfFloat ? "libc.bc" : "libc-int.bc")).u8string();
    auto lib = readIR(module.getContext(), path);
    d2cc::checkLayout(*lib);
    bool used = false;
    for (const auto& symbol : lib->global_values()) {
        if (symbol.hasLocalLinkage() || symbol.isDeclaration()) continue;
        const auto* prev = module.getNamedValue(symbol.getName());
        if (!prev || prev->hasLocalLinkage() || !prev->isDeclaration() || prev->use_empty()) continue;
        if (!compatible(*prev, symbol)) throw Error("Несовместимое объявление libc  " + symbol.getName().str());
        used = true;
    }
    if (!used) return;
    if (module.getDataLayout() != lib->getDataLayout())
        throw Error("Правила размещения данных модуля отличаются от libc  " + path);
    // Возврат из main завершает программу без явного exit. Подключаем
    // сброс вывода только программам, которые запросили буфер в libc
    const auto* setbuf = module.getFunction("setbuf");
    auto* entry = module.getFunction("main");
    if (setbuf && setbuf->isDeclaration() && !setbuf->use_empty() && entry) {
        auto flush = module.getOrInsertFunction("__d2_flush_output", llvm::Type::getVoidTy(module.getContext()));
        for (auto& block : *entry) {
            if (auto* ret = llvm::dyn_cast<llvm::ReturnInst>(block.getTerminator()))
                llvm::IRBuilder<>(ret).CreateCall(flush);
        }
    }
    if (llvm::Linker::linkModules(module, std::move(lib), llvm::Linker::Flags::LinkOnlyNeeded))
        throw Error("Ошибка связывания с гостевой libc  " + path);
}

std::unique_ptr<llvm::Module> link(llvm::LLVMContext& ctx, const Driver& d) {
    std::unique_ptr<llvm::Module> module;
    for (const auto& path : d.inputs) {
        auto other = readInput(ctx, path, d);
        d2cc::checkLayout(*other);
        if (!module) {
            module = std::move(other);
            continue;
        }
        if (module->getDataLayout() != other->getDataLayout())
            throw Error("Модули используют разные правила размещения данных  " + path);
        for (auto& symbol : other->global_values()) {
            if (symbol.hasLocalLinkage()) continue;
            const auto* prev = module->getNamedValue(symbol.getName());
            if (!prev || prev->hasLocalLinkage()) continue;
            if (!compatible(*prev, symbol))
                throw Error("Несовместимые объявления  " + symbol.getName().str());
        }
        if (llvm::Linker::linkModules(*module, std::move(other)))
            throw Error("Ошибка связывания модуля " + path);
    }
    if (!d.compileOnly && d.stdlib && needsLibrary(*module)) linkLibrary(*module, d);
    if (llvm::verifyModule(*module, &llvm::errs())) throw Error("Ошибка проверки после связывания");
    return module;
}

// Выходной файл заменяется только после полной записи нового содержимого
void writeFile(const std::string& path, llvm::StringRef data) {
    const auto parent = fs::u8path(path).parent_path();
    if (!parent.empty()) fs::create_directories(parent);
    auto tmp = llvm::sys::fs::TempFile::create(path + ".tmp-%%%%%%%%");
    if (!tmp) throw Error(path + "  " + llvm::toString(tmp.takeError()));
    {
        llvm::raw_fd_ostream os(tmp->FD, false);
        os << data;
        os.flush();
        if (os.has_error()) {
            os.clear_error();
            llvm::consumeError(tmp->discard());
            throw Error("Ошибка записи " + path);
        }
    }
    if (auto error = tmp->keep(path)) throw Error(path + "  " + llvm::toString(std::move(error)));
}

} // namespace

int main(int argc, char** argv) {
    llvm::InitLLVM init(argc, argv);
    try {
        if (argc == 2 && std::string(argv[1]) == "--version") {
            std::cout << "d2cc " D2CC_VERSION " / LLVM " LLVM_VERSION_STRING " / D2IR v2, v3, v4\n";
            return 0;
        }
        if (argc == 2 && (std::string(argv[1]) == "--help" || std::string(argv[1]) == "-h")) {
            help();
            return 0;
        }
        const auto d = parse(argc, argv);
        llvm::LLVMContext ctx;
        ctx.setDiagnosticHandlerCallBack([](const llvm::DiagnosticInfo* info, void*) {
            llvm::DiagnosticPrinterRawOStream printer(llvm::errs());
            info->print(printer);
            llvm::errs() << '\n';
        });
        auto module = link(ctx, d);
        if (!d.ir.empty()) {
            std::string text;
            llvm::raw_string_ostream out(text);
            module->print(out, nullptr);
            writeFile(d.ir, text);
        }
        if (d.compileOnly) {
            llvm::SmallVector<char, 0> bytes;
            llvm::raw_svector_ostream stream(bytes);
            llvm::WriteBitcodeToFile(*module, stream);
            writeFile(d.output, stream.str());
            std::cout << d.output << "   " << bytes.size() << " байт LLVM bitcode\n";
            return 0;
        }
        auto result = d2cc::compile(*module, d.options);
        if (!d.listing.empty()) writeFile(d.listing, result.listing);
        writeFile(d.output, {reinterpret_cast<const char*>(result.bytes.data()), result.bytes.size()});
        std::cout << d.output << "   " << result.bytes.size() << " байт   функций " << result.functions
                  << "   команд " << result.instructions << "   конец данных " << result.dataEnd << "\n";
    } catch (const std::exception& e) {
        std::cerr << "Ошибка сборки D2IR\n" << e.what() << "\n";
        return 1;
    }
}
