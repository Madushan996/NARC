"""Build one Windows executable for every x86-64 CPU (make universal).

It holds the engine compiled for AVX2, SSE4.2/popcnt and plain x86-64, and
universal_main.cpp picks one at startup. Needs Python 3 and the msys2 ucrt64 g++ and
binutils in PATH. The network is embedded once and shared.

usage: python tools/build_universal.py <network> <output.exe>
"""
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FLAGS = ["-std=c++17", "-O3", "-Wall", "-DNDEBUG"]
INCLUDE = ["-I", ROOT.as_posix()]
LEVELS = {"v3": "x86-64-v3", "v2": "x86-64-v2", "v1": "x86-64"}
SHARED = {"embeddedNet", "embeddedNetEnd"}


def tool(stage, name, *args):
    done = subprocess.run([name, *args], cwd=stage, capture_output=True, text=True)
    if done.returncode:
        raise SystemExit(f"{name} failed:\n{done.stderr[-3000:]}")
    return done.stdout


def compile_level(stage, level, files):
    """The whole engine as two objects that share no code with the other levels.

    Every symbol they define gets the level as a suffix, also the standard library
    templates. Otherwise the linker would keep one copy of those for all levels, and
    an old CPU could end up in one compiled for AVX2. The static constructors are
    taken off the startup list and called by setup_<level> once the CPU is known.
    """
    # The sources as one file: optimises across them like -flto, which cannot write a
    # plain object on Windows. Fathom has its own names for pieces and stays apart.
    fathom = [f for f in files if "fathom" in f]
    units = {f"engine-{level}": [f for f in files if f not in fathom], f"fathom-{level}": fathom}
    symbols = {}
    for unit, sources in units.items():
        (stage / f"{unit}.cpp").write_text("".join(f'#include "{f}"\n' for f in sources))
        tool(stage, "g++", *FLAGS, f"-march={LEVELS[level]}", *INCLUDE, "-DNN_EMBED", "-DNN_UNIVERSAL", "-c", f"{unit}.cpp", "-o", f"{unit}-raw.o")
        rows = [line.split() for line in tool(stage, "nm", f"{unit}-raw.o").splitlines()]
        # only undefined symbols have no address; sections and local labels keep their names
        symbols[unit] = [r[2] for r in rows if len(r) == 3 and not r[2].startswith(".") and r[2] not in SHARED]
    names = sorted(set(sum(symbols.values(), [])))
    setups = [n for n in names if n.startswith("_GLOBAL__sub_I_")]
    if "main" not in names or not setups:
        raise ValueError(f"{level}: main or the static constructors are missing")
    (stage / f"names-{level}.txt").write_text(
        "".join(f"{n} {'engine' if n == 'main' else n}_{level}\n" for n in names))
    for unit in units:
        tool(stage, "objcopy", *(f"--globalize-symbol={n}" for n in setups if n in symbols[unit]),
             "--remove-section=.ctors*", f"{unit}-raw.o", f"{unit}-mid.o")
        # The linker keeps one of several mergeable sections with the same name, whatever
        # the symbols in them are called, so those get the level as well.
        merged = re.findall(r"^ *\d+ (\S+\$_\S+)", tool(stage, "objdump", "-w", "-h", f"{unit}-mid.o"), re.M)
        (stage / f"{unit}-sections.txt").write_text(
            f"--redefine-syms=names-{level}.txt\n" + "".join(f"--rename-section {n}={n}_{level}\n" for n in merged))
        tool(stage, "objcopy", f"@{unit}-sections.txt", f"{unit}-mid.o", f"{unit}.o")
        if re.search(r"\.(ctors|init_array)", tool(stage, "objdump", "-h", f"{unit}.o")):
            raise ValueError(f"{unit} still has constructors that run at startup")
    calls = "".join(f'extern "C" void {n}_{level}();\n' for n in setups)
    calls += f'extern "C" void setup_{level}() {{ {" ".join(f"{n}_{level}();" for n in setups)} }}\n'
    (stage / f"setup-{level}.cpp").write_text(calls)
    return [f"{unit}.o" for unit in units] + [f"setup-{level}.cpp"]


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    network, output = (Path(a).resolve() for a in sys.argv[1:])
    files = sorted(p.relative_to(ROOT).as_posix() for p in (ROOT / "src").glob("*.cpp"))
    with tempfile.TemporaryDirectory(prefix="narc-sentry-") as temp:
        stage = Path(temp)
        with ThreadPoolExecutor(2) as pool:
            parts = sum(pool.map(lambda level: compile_level(stage, level, files), LEVELS), [])
        assets = ROOT / "assets"
        tool(stage, "windres", "-O", "coff", "-I", assets.as_posix(), (assets / "narc-sentry.rc").as_posix(),
             "-o", "res.o")
        # .incbin reads a copy in the build folder, so no path needs quoting
        (stage / "embedded.nnue").write_bytes(network.read_bytes())
        tool(stage, "g++", *FLAGS, "-march=x86-64", '-DNN_EMBED="embedded.nnue"',
             (ROOT / "tools/universal_main.cpp").as_posix(), *parts, "res.o",
             "-o", output.as_posix(), "-lpthread", "-static")
    print(output)


if __name__ == "__main__":
    main()
