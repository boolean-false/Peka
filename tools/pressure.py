"""Короткие генераторы больших функций для проверки распределителя регистров."""


def mixed():
    # Чередование типов создаёт конфликты у двух классов регистров в одном кадре
    lines = [
        '#include "d2.h"', '#include <stdarg.h>',
        'static volatile unsigned words[56];',
        'static volatile double real[56];',
        'typedef unsigned long long U;',
        'static U sum(double x, unsigned y, ...) {',
        '    va_list ap; va_start(ap,y);',
        '    double extra = va_arg(ap,double);',
        '    U number = va_arg(ap,U);',
        '    unsigned n = va_arg(ap,unsigned);',
        '    va_end(ap);',
        '    return number + (unsigned)(x*8.0) + (unsigned)(extra*4.0) + y + n;',
        '}',
        'static U (*volatile indirect)(double, unsigned, ...) = sum;',
        'int main(void) {',
        '    unsigned k = d2_buttons();',
        '    for (unsigned i=0; i<56; ++i) { words[i]=i+k; real[i]=i*3+k+0.125; }',
    ]
    for i in range(56):
        lines += [f'    unsigned w{i}=words[{i}];', f'    double d{i}=real[{i}];']
    lines += [
        '    volatile unsigned local[4+k];',
        '    local[k]=w49;',
        '    U result=indirect(d55,w50,d54,((U)w55<<32)|w12,w9);',
        '    unsigned s=(unsigned)(result ^ (result >> 32)) + local[k];',
    ]
    for i in range(56):
        lines += [f'    s=s*33+w{(i * 13) % 56};', f'    s=s*17+(unsigned)(d{(i * 31) % 56}*8.0);']
    lines += ['    return (int)s;', '}']
    return "\n".join(lines) + "\n"


def source(kind):
    if kind == "mixed":
        return mixed()
    real = kind == "double"
    calls = kind == "calls"
    count = 80 if real else 96
    scalar = "double" if real else "unsigned"
    lines = ['#include "d2.h"', f'static volatile {scalar} input[{count}];']
    if calls:
        lines += [
            "typedef unsigned (*Op)(unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned);",
            "#define ARGS unsigned a,unsigned b,unsigned c,unsigned d,unsigned e,unsigned f,unsigned g,unsigned h",
            "static unsigned add(ARGS) {return a+b+c+d+e+f+g+h;}",
            "static unsigned mix(ARGS) {return a*(b^c)+d*e+(f^g)*h;}",
            "static Op table[2]={add,mix};",
        ]
    lines += [
        "__attribute__((noinline)) static unsigned run(unsigned depth) {",
        "    unsigned k = (unsigned)d2_buttons();",
        f"    for(unsigned i=0;i<{count};++i) input[i]=i*3+k+depth" + ("+0.125;" if real else ";"),
    ]
    lines += [f"    {scalar} v{i}=input[{i}];" for i in range(count)]
    if calls:
        lines += [
            "    volatile unsigned local[4];",
            "    local[depth]=k+depth;",
            "    unsigned s=table[k&1](v87,v10,v8,v64,v3,v49,v68,v92);",
            "    if(depth) s ^= run(depth-1);",
            "    s += local[depth];",
        ]
    else:
        lines.append("    unsigned s = (unsigned)d2_buttons();")
    for i in range(count):
        v = f"v{(i * 67) % count}"
        lines.append("    s = s*33 + " + (f"(unsigned)({v}*8.0);" if real else v + ";"))
    lines += ["    return s;", "}", "int main(void) {return (int)run(3);}"]
    return "\n".join(lines) + "\n"


def rotation(n):
    # Все n значений на обратном ребре образуют один цикл параллельного присваивания
    lines = ['target datalayout = "e-p:32:32"', "declare i32 @d2_sys(i32,i32)", "define i32 @main(){",
             "entry:", "  %n = call i32 @d2_sys(i32 3, i32 0)", "  br label %loop", "loop:"]
    for i in range(n):
        lines.append(f"  %x{i} = phi i32 [{i + 1}, %entry], [%x{(i + 1) % n}, %loop]")
    lines += ["  %i = phi i32 [0, %entry], [%next, %loop]", "  %next = add i32 %i, 1",
              "  %again = icmp ult i32 %i, %n", "  br i1 %again, label %loop, label %end", "end:"]
    last = "0"
    for i in range(n):
        lines.append(f"  %m{i} = mul i32 {last}, 33")
        lines.append(f"  %s{i} = add i32 %m{i}, %x{i}")
        last = f"%s{i}"
    lines += [f"  ret i32 {last}", "}"]
    expected = []
    for k in range(8):
        value = 0
        for i in range(n):
            value = (value * 33 + (i + k) % n + 1) & 0xffffffff
        expected.append(value if value < 2**31 else value - 2**32)
    return "\n".join(lines) + "\n", expected
