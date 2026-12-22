"""Проверка настоящего сетевого API VoxelCore на локальных службах."""
import argparse
from contextlib import ExitStack
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import os
from pathlib import Path
from socketserver import BaseRequestHandler, ThreadingTCPServer, ThreadingUDPServer
from threading import Thread
import tempfile

from project import ROOT, BUILD, tests
from volume import volume


class Echo(BaseRequestHandler):
    def handle(self):
        if isinstance(self.request, tuple):
            packet, sock = self.request
            sock.sendto(packet, self.client_address)
            return
        self.request.settimeout(4)
        while data := self.request.recv(4096):
            self.request.sendall(data)


class Web(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path == "/terminal":
            if "curl" not in self.headers.get("User-Agent","") or self.headers.get("Accept")!="text/plain":
                return self.send_error(406)
            body="│\x1b[38;2;13;84;185m風↖\x1b[0m│\n".encode()
            self.send_response(200)
            self.send_header("Content-Type","text/plain; charset=utf-8")
            self.send_header("Content-Length",str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        self.send_response(302 if self.path == "/redirect" else 200)
        if self.path == "/redirect":
            self.send_header("Location", "/unexpected")
        if self.path == "/broken":
            self.send_header("Content-Length", "100")
        self.end_headers()
        self.wfile.write(b"Peka\n")

    def do_POST(self):
        data = self.rfile.read(int(self.headers["Content-Length"]))
        self.send_response(201 if self.headers.get("X-Test")=="M1" else 400)
        self.send_header("X-Reply", "M1")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, fmt, *args):
        pass


def world(game, mode, disk):
    play = mode=="play"
    settings = {"D2_NET":mode}
    with ExitStack() as stack:
        if not play and mode!="quake-world":
            for name, cls, handler in (("TCP", ThreadingTCPServer, Echo),
                                       ("UDP", ThreadingUDPServer, Echo),
                                       ("HTTP", ThreadingHTTPServer, Web)):
                if mode=="display" and name!="HTTP":
                    continue
                server = stack.enter_context(cls(("127.0.0.1", 0), handler))
                server.daemon_threads = True
                thread = Thread(target=server.serve_forever, args=(.03,), daemon=True)
                thread.start()
                stack.callback(server.shutdown)
                settings["D2_NET_"+name] = str(server.server_address[1])
        tests(argparse.Namespace(game=game, action={"clients":"headless","quake-world":"display"}.get(mode,mode), settings=settings,
                                 seed=1, suites="", pc=True, bios=True, system=True, firmware=None,
                                 floppy=None, hdd=disk, timeout=None if play else 60))


def run(game, mode):
    import system
    sdk = mode=="sdk"
    files, tools, managed = system.build(system.guest_compiler())
    base = [(n,p) for n,p in files if n.upper() not in ("SETUP.D2","README.TXT")]
    if mode=="apps":
        base += system.examples(system.guest_compiler(), "chat", "five", "hello")
    if mode not in ("play","display"):
        base = [(n,p) for n,p in base if n.upper()!="AUTOEXEC.BAT"]
    if sdk or mode=="clients":
        import development
        base += development.tree("EX", ROOT / "examples/dev", "*")
        if sdk:
            development.build()
            base += development.headers("apps/dev/include")
            base += [("apps/dev/bin/cc.d2", development.OUT/"cc.d2"),
                     ("apps/dev/lib/libc.a", development.OUT/"libc.a")]
    if mode in ("quake","quake-world"):
        import quake
        pak=Path(os.getenv("QUAKE_PAK",quake.LOCAL / "pak0.pak"))
        if not pak.is_file():
            raise SystemExit("Для проверки LAN в Quake укажите QUAKE_PAK")
        image=quake.build(Path(os.getenv("QUAKE_SOURCE",quake.LOCAL / "src")),1)
        base += [("games/QUAKE.D2",image),("games/ID1/PAK0.PAK",pak)]
    with tempfile.TemporaryDirectory(dir=BUILD) as folder:
        disk=Path(folder)/"net.img"
        dirs=[name for name in system.HOME if not any(n.lower().startswith(name+"/") for n,_ in base)]
        world_mode=mode in ("headless","display","play","clients","quake-world")
        volume(disk,medium="hdd" if world_mode else "hdd32",files=base,tools=tools[1:],managed=managed,
               boot=base[0][0],directories=dirs)
        if world_mode:
            return world(game,mode,disk)
        tests(argparse.Namespace(game=game,action="test",seed=1,suites="net_apps",firmware=None,
                                 timeout=120 if mode=="quake" else 60,
                                 settings={"D2_NET_HDD":str(disk),"D2_NET_APPS":mode}))
        if mode=="apps":
            from screen import write_png
            for name in ("net-chat", "net-five"):
                raw = BUILD / (name+".bin")
                write_png(raw.with_suffix(".png"), raw.read_bytes(), 640, 400)
                raw.unlink()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, default=Path(os.getenv("VOXELCORE_ROOT", ROOT / ".local/game")))
    parser.add_argument("--mode", choices=("headless","display","play","apps","sdk","clients","quake","quake-world"), default="headless")
    args = parser.parse_args()
    run(args.game,args.mode)


if __name__=="__main__":
    main()
