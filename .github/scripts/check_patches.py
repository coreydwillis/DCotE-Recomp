"""Compiles every line of patches.txt as the player's computer does, and checks that the app has the functions they call.

The player's computer compiles these lines into the game code. A mistake in one of them would stop the game for everybody.
Usage: check_patches.py <repository> <compiler> <app binary>. The compiler is the app's: Helpers/llvm on macOS, Helpers/clang on Linux."""
import pathlib, re, subprocess, sys, tempfile

repo, llvm, app = pathlib.Path(sys.argv[1]).resolve(), sys.argv[2], sys.argv[3]
compiler = pathlib.Path(llvm).name
command = [llvm, "clang", "-target", "arm64-apple-macos26.0"] if compiler == "llvm" else [llvm, "-target", "x86_64-linux-gnu", "-fPIC",
    "-isystem", pathlib.Path(llvm).parents[1] / "Resources/conversion/clang/include"]   # the compiler's own headers
w32 = repo / "Recomp-Framework/win32"
code, externs, calls = [], set(), set()
for line in (repo / "CoC-Recomp/patches.txt").read_text().splitlines():
    line = line.split("#")[0].strip()
    if not line:
        continue
    address, text = line.split(None, 1)
    externs.update(re.findall(r"extern [\w ]*?\b((?:I_)?coc_\w+)\(", text))
    calls.update(re.findall(r"\bF_[0-9a-f]+\b", text))
    regs = ", ".join(f"R_{r} = C.{r}" for r in ("eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"))
    code.append(f"void patch_{address}(CPU *c) {{ uint32_t {regs}; uint32_t cf = 0, zf = 0, sf = 0, of = 0, pr = 0;\n"
                f"#line 1 \"patch_{address}\"\n{text}\n"
                "C.esp = R_esp + R_eax + R_ecx + R_edx + R_ebx + R_ebp + R_esi + R_edi + cf + zf + sf + of + pr; }\n")
source = '#include "cpu32.h"\n' + "".join(f"void {f}(CPU *c);\n" for f in sorted(calls)) + "".join(code)
with tempfile.TemporaryDirectory() as d:
    c = pathlib.Path(d) / "patches.c"
    c.write_text(source)
    subprocess.run([*command, "-O2", "-nostdlibinc", "-Werror",
                    "-Wno-unused-variable", "-Wno-unused-but-set-variable", "-isystem", w32 / "gen_include",
                    "-I", w32 / "runtime", "-c", c, "-o", pathlib.Path(d) / "patches.o"], check=True)
mac = compiler == "llvm"   # there, C names start with an underscore
names = {l.split()[-1][mac:] for l in subprocess.run(["nm", "-gU", app] if mac else ["nm", "-D", "--defined-only", app], check=True, capture_output=True, text=True).stdout.splitlines()}
missing = sorted(externs - names)
print(f"{len(code)} patches, {len(externs)} functions")
if missing:
    sys.exit("missing from the app: " + ", ".join(missing))
