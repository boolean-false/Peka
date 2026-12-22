"""Обычные текстовые проекты для MAKE внутри PekOS."""

from pathlib import Path
import posixpath
import re

import system
from project import ROOT, BUILD

OUT = BUILD / "dev" / "src"
EDITABLE = 28*1024


def save(name, data):
    path = OUT / name
    path.parent.mkdir(parents=True, exist_ok=True)
    if isinstance(data, str):
        data = data.encode("utf-8")
    if not path.exists() or path.read_bytes() != data:
        path.write_bytes(data)
    return path


def local(path):
    # В госте общий каталог SDK и короткие пути для команд MAKE
    rel = path.relative_to(ROOT)
    if rel.parts[:2] == ("core", "lua"):
        return "dev/" + rel.relative_to("core").as_posix()
    if rel.parts[0] in ("core", "system", "computer"):
        rel = rel.relative_to(rel.parts[0])
    return rel.as_posix()


class Sources:
    def __init__(self, headers):
        self.items = {}
        self.headers = {"C:/"+name: path for name, path in headers}
        self.rules = {}
        self.includes = {}
        self.groups = {}
        self.targets = set()

    def add(self, path):
        name = local(path)
        # Редакторы используют протокол документа до 32 КиБ. Делим большие
        # файлы XCC по границе функций, сохраняя одну единицу трансляции
        if path.suffix==".c" and path.stat().st_size>EDITABLE:
            data = path.read_bytes()
            at = data.rfind(b"\n}\n",max(0,len(data)-EDITABLE),EDITABLE-128)
            if at<0:
                raise ValueError(f"Нет границы функций в {path}")
            at += 3
            tail = path.with_suffix(".inc")
            self.items[local(tail)] = save(local(tail),data[at:])
            path = save(name,data[:at]+f'\n#include "{tail.name}"\n'.encode())
        self.items[name] = path

    def prerequisites(self, name, folders):
        result = set()
        def visit(key):
            if key in result:
                return
            result.add(key)
            if key=="out/desk_art.h":
                return
            if key not in self.includes:
                text = (self.items.get(key) or self.headers[key]).read_text(encoding="utf-8")
                self.includes[key] = re.findall(r'^\s*#\s*include\s*(["<])([^">]+)[">]',text,re.M)
            for quote, inc in self.includes[key]:
                search = [*folders, "C:/APPS/DEV/INCLUDE"]
                if quote=='"':
                    search.insert(0,posixpath.dirname(key))
                for folder in search:
                    child = posixpath.normpath(posixpath.join(folder,inc))
                    if child in self.items or child in self.headers or child=="out/desk_art.h":
                        visit(child)
                        break
                else:
                    if key.endswith(".c") and quote=='"' and inc.startswith("../"):
                        raise ValueError(f"{key} ссылается на отсутствующий файл {inc} на диске SRC")
        visit(name)
        return [name,*sorted(result-{name})]

    def rule(self, name, inputs, recipe):
        rule = f"{name}: {' '.join(inputs)}\n\t{recipe}\n"
        if name in self.rules and self.rules[name]!=rule:
            raise ValueError(f"Конфликт имён при сборке {name}")
        if len(recipe)>246 or len(rule.splitlines()[0])>=2047:
            raise ValueError(f"Длинная команда в {name}")
        self.rules[name] = rule
        if recipe:
            self.targets.add(name)
        return name

    def obj(self, source, tag=None, flags=()):
        name = "out/"+(tag or source.stem)+".o"
        deps = self.prerequisites(local(source),[s[2:] for s in flags if s.startswith("-I")])
        # Повторяющиеся списки заголовков храним в переменных MAKE.
        # Первый вход нужен для $<, он всегда остаётся на месте.
        for var, headers in self.groups.items():
            if headers.issubset(deps):
                deps = [deps[0], "$("+var+")", *(p for p in deps[1:] if p not in headers)]
                break
        return self.rule(name,deps,"$(CC) -c $< "+" ".join(flags)+" -o $@")

    def link(self, name, objects, ram, stack, meta=(), compiler="$(LD)", library="C:/APPS/DEV/LIB/LIBC.A"):
        target = f"out/{name}.d2"
        deps = [*objects,library]
        args = f"{' '.join(objects)} --ram {ram} --stack {stack}"
        if library!="C:/APPS/DEV/LIB/LIBC.A":
            args += f" --lib {library}"
        if meta:
            title,icon,kind = meta
            args += f' --kind {kind} --icon {icon} --title "{title}"'
        if len(args.encode())>210:
            rsp = f"{name}.lst"
            self.items[rsp] = save(rsp,f"{args} -o {target}\n")
            deps += [rsp]
            args = "@"+rsp
        else:
            args += " -o $@"
        return self.rule(target,deps,compiler+" "+args)

    def finish(self, name, target):
        variables = "".join(f"{key} = {' '.join(sorted(paths))}\n" for key, paths in self.groups.items())
        self.groups = {}
        body = variables+self.rules.pop(target)+"\n"
        if name in ("Makefile", "lua.mk"):
            shared = [k for k in self.rules if k.startswith("out/lua_") and
                      k not in ("out/lua_main.o", "out/lua_pack.o", "out/lua_loop.o")]
            data = "\n".join(self.rules.pop(k) for k in shared)
            if "base.mk" in self.items and self.items["base.mk"].read_text(encoding="utf-8")!=data:
                raise ValueError("Разные правила сборки Lua для PekOS и Dev")
            self.items["base.mk"] = save("base.mk",data)
            body += "include base.mk\n\n"
        body += "\n".join(self.rules.values())
        self.items[name] = save(name,body)
        self.rules = {}

    def compiler(self, modules, flags, folders, ops):
        self.items["dev/ops.h"] = ops
        for p in [*modules, *sorted((ROOT/"system/dev/cc").rglob("*.h")),
                  ROOT/"system/dev/cc/xcc/LICENSE", ROOT/"system/dev/args.h", ROOT/"system/dev/object.h",
                  ROOT/"system/dev/libc.c", *sorted((ROOT/"core/sdk/libc").glob("*")), *sorted((ROOT/"system/sdk/libc").glob("*"))]:
            if p.is_file():
                self.add(p)
        lib = self.rule("out/libc.a",self.prerequisites("dev/libc.c",["sdk/libc"]),
                        "$(CC) -c $< -Isdk/libc -o $@")
        options = [*flags,*("-I"+local(folder) for folder in folders)]
        objs = [self.obj(p,"cc_"+p.stem,options) for p in modules]
        result = self.link("cc",objs,8388608,262144,compiler="$(CC)",library=lib)
        self.finish("cc.mk",result)

    def lua(self, modules):
        for path in [*modules, *sorted((ROOT/"core/lua").rglob("*.h")), ROOT/"core/lua/COPYRIGHT",
                     *sorted((ROOT/"system/dev/lua").glob("*.h"))]:
            self.add(path)
        flags = ("-DD2_GUEST","-Idev","-Idev/lua/src")
        objs = [self.obj(p,"lua_"+p.stem,flags) for p in modules]
        self.finish("lua.mk",self.link("lua",objs,4194304,262144))

    def tools(self):
        for path in (ROOT/"system/dev/make.c",ROOT/"system/dev/mkdisk.c",ROOT/"system/dev/highlight.c"):
            self.add(path)
        flags = ("-DD2_GUEST","-Idev")
        shared = self.obj(ROOT/"system/dev/object.c","tools_object",flags)
        ld = [self.obj(ROOT/"system/dev/driver.c","ld_driver",(*flags,"-DLINK_ONLY")),
              self.obj(ROOT/"system/dev/ld/link.c","ld_link",flags),shared]
        disk = [self.obj(ROOT/"system/dev/mkdisk.c",flags=flags),shared,self.obj(ROOT/"system/os/bundle.c"),
                self.obj(ROOT/"system/os/fs.c","disk_fs",("-DD2_DISK_IMAGE",))]
        editor = next(p for p in system.programs() if p.name == "desk-notepad")
        for p in [*editor.modules, *sorted((ROOT/"system/os").glob("*.h"))]:
            self.add(p)
        code = [self.obj(p,"code_"+p.stem,("-DPEK_CODE",)) for p in editor.modules]
        code.append(self.obj(ROOT/"system/dev/highlight.c"))
        self.rule("tools",[self.link("code",code,458752,editor.stack,("Код","edit","window")),
                           self.link("ld",ld,4194304,65536),
                           self.link("make",[self.obj(ROOT/"system/dev/make.c",flags=flags),shared],1048576,131072),
                           self.link("mkdisk",disk,4194304,196608)],"")
        self.finish("tools.mk","tools")

    def operating_system(self):
        apps = list(system.programs())
        aux = list(system.auxiliary())
        for p in [*sorted((ROOT/"system/os").glob("*.h")), *sorted((ROOT/"system/desk").glob("*.h")),
                  *(p for a in apps for p in a.modules), *(p for _,p in aux),
                  ROOT/"computer/licenses/OFL-Unifont.txt", ROOT/"system/dev/art.c"]:
            self.add(p)
        self.groups = {"DESKTOP_HEADERS": set(self.prerequisites("desk/ui.h", ["out"])),
                       "SYSTEM_HEADERS": set(self.prerequisites("os/system.h", []))}
        self.add(ROOT/"system/desk/icons.txt")
        common = ("-Idev","-DD2_GUEST")
        gen = self.link("art",[self.obj(ROOT/"system/dev/art.c",flags=common),
                               self.obj(ROOT/"system/dev/object.c","art_object",common)],1048576,65536)
        self.rule("out/desk_art.h",["desk/icons.txt",gen],gen+" $< $@")
        compact=self.rule("out/system.a",self.prerequisites("dev/libc.c",["sdk/libc"]),
                          "$(CC) -c $< -Isdk/libc -DD2_NO_PRINTF_FLOAT -o $@")
        disk = []
        deps = ["disk.lst"]
        for app in apps:
            objects = []
            for p in app.modules:
                flags, tag = (), None
                if app.name=="runtime":
                    flags = ("-DD2_GUEST","-Idev","-Idev/lua/src")
                    tag = "lua_"+p.stem
                    if p.name=="main.c":
                        flags,tag=(*flags,"-DPEK_RUNTIME"),"runtime_main"
                if p.name=="utility.c" or (p.name in ("console.c","fs.c") and app.name=="kernel"):
                    flags, tag = app.flags, app.name+"_"+p.stem
                if p.parent.name=="desk" or p.name=="setup.c":
                    flags = ("-Iout",)
                if p.name=="draw.c" and app.name=="setup":
                    flags,tag=(*flags,*app.flags),"install_draw"
                objects.append(self.obj(p,tag,flags))
            binary = self.link(app.name,objects,app.ram,app.stack,app.meta,
                               library=compact if app.compact else "C:/APPS/DEV/LIB/LIBC.A")
            deps.append(binary)
            disk.append(f"{system.protection(app)} {app.dest.lower()} {binary}")
        for dest, path in aux:
            deps.append(local(path))
            tag = "managed" if system.managed_file(dest) else "file"
            disk.append(f"{tag} {dest.lower()} {local(path)}")
        self.items["disk.lst"] = save("disk.lst","\n".join(disk)+"\n")
        target = self.rule("out/os.img",deps,"mkdisk $< -o $@ -s 16")
        self.finish("Makefile",target)

    def disk(self):
        size,name = max((p.stat().st_size, key) for key,p in self.items.items()
                        if p.suffix.lower() in (".c", ".h", ".inc", ".mk") or p.name=="Makefile")
        if size>EDITABLE:
            raise ValueError(f"{name} занимает {size} байт, нужен запас 4 КиБ для редактирования")
        # Значения ограничений берём из тех же исходников, что получит игрок
        make = (ROOT / "system/dev/make.c").read_text(encoding="utf-8")
        rules = int(re.search(r"\bRULES=(\d+)",make)[1])
        if len(self.targets)>=rules:
            raise ValueError("Для целей SRC недостаточно места в кэше MAKE")
        print(f"SRC   {name}   {size} байт   запас редактора {32768-size}   целей {len(self.targets)}/{rules}")
        self.items["out/readme.txt"] = save("out/readme.txt","Здесь MAKE создаёт объекты, программы и образ os.img\n")
        return [("src/"+name,path) for name,path in sorted(self.items.items())]
