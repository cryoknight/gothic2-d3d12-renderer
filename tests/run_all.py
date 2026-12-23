"""Runs every test: the Python tool tests while the C++ tests build, then the C++ tests. Programs that check timing or
share the graphics card (test_rd, test_d3d7) run alone. Exit code 0 only when everything passed."""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def start(args):
    return subprocess.Popen(args, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")


def finish(name, proc):
    out, _ = proc.communicate()
    print(out, end="", flush=True)
    if proc.returncode:
        print("%s: exit code %d" % (name, proc.returncode), flush=True)
    return proc.returncode == 0


def main():
    tools = start([sys.executable, "-I", os.path.join("tests", "test_tools.py")])
    build = start(["cmd", "/c", os.path.join(ROOT, "build_test.bat")])
    out, _ = build.communicate()
    ok = finish("test_tools.py", tools)
    if build.returncode:
        print("\n".join(l for l in out.splitlines() if "error" in l.lower())[:4000])
        print("BUILD FAILED")
        return 1
    for group in (["test_g2hook", "test_ipc", "test_g2render"], ["test_rd"], ["test_d3d7"]):
        procs = [(n, start([os.path.join(ROOT, "build", n + ".exe")])) for n in group]
        for n, p in procs:
            ok = finish(n, p) and ok
    print("ALL SUITES PASSED" if ok else "SOME TESTS FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
