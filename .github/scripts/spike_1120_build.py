#!/usr/bin/env python3
"""Throwaway timing harness for issue #1120: CI-like builds (no objects, ccache warm from the parent)."""
import argparse, json, os, pathlib, re, shutil, subprocess, sys, time

WIN = os.name == "nt"

def run(cmd, **kw):
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace", **kw)
    if r.returncode:
        print(r.stdout[-6000:]); raise SystemExit(f"FAILED ({r.returncode}): {cmd}")
    return r.stdout

def pin(n):
    if WIN:
        import ctypes
        k = ctypes.windll.kernel32
        k.GetCurrentProcess.restype = ctypes.c_void_p
        k.SetProcessAffinityMask.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
        if not k.SetProcessAffinityMask(k.GetCurrentProcess(), (1 << n) - 1): raise SystemExit("affinity failed")
    else:
        os.sched_setaffinity(0, set(range(n)))

def sub1(path, old, new):
    b = path.read_bytes().decode("utf-8")
    nl = "\r\n" if "\r\n" in b else "\n"
    assert len(re.findall(old, b)) == 1, (path, old)
    path.write_bytes(re.sub(old, lambda m: new(m).replace("\n", nl), b).encode("utf-8"))

def append(path, text):
    b = path.read_bytes(); nl = b"\r\n" if b"\r\n" in b else b"\n"
    path.write_bytes(b + text.encode().replace(b"\n", nl))

def edits(src):
    E, T = src / "StratEngine", src / "StratChessTests"
    return {
        "noop": [],
        "a_default": [(E / "SearchTuning.def", lambda p: sub1(p, r"late_move_pruning_min_index, 8,", lambda m: "late_move_pruning_min_index, 9,"))],
        "b_field": [(E / "SearchTuning.def", lambda p: sub1(p, r"(TUNING_FIELD\(int,\s+contempt,[^\n\r]*)", lambda m: m.group(1) + "\nTUNING_FIELD(int,     spike_probe, 1, 0, 10, true, nullptr, true)")),
                    (T / "SearchTuningTests.cpp", lambda p: sub1(p, r"(\t\tint contempt;)", lambda m: m.group(1) + "\n\t\tint spike_probe;"))],
        "c_header": [(E / "AIPerplex.h", lambda p: sub1(p, r"(inline constexpr int kNullMoveDepthReductionMax = 3;)", lambda m: m.group(1) + "\ninline constexpr int kSpikeProbe = 3;"))],
        "d_test_cpp": [(T / "SearchLmrTests.cpp", lambda p: append(p, '\nTEST_CASE("Spike probe 1120", "[spike]") { CHECK(1 + 1 == 2); }\n'))],
        "e_engine_cpp": [(E / "AIPerplex.cpp", lambda p: append(p, "\nnamespace SpikeProbe1120 {\nint probe(int x) { return x * 3 + 1; }\n} // namespace SpikeProbe1120\n"))],
    }

def mirror(a, b):
    if b.exists(): shutil.rmtree(b)
    shutil.copytree(a, b)

def stats():
    d = dict(l.split("\t")[:2] for l in run(["ccache", "--print-stats"]).splitlines() if "\t" in l)
    g = lambda k: int(d.get(k, 0))
    return dict(direct=g("direct_cache_hit"), pre=g("preprocessed_cache_hit"), miss=g("cache_miss"))

def main():
    p = argparse.ArgumentParser()
    p.add_argument("--src", required=True); p.add_argument("--work", required=True)
    p.add_argument("--variant", required=True); p.add_argument("--config", required=True)
    p.add_argument("--reps", type=int, default=2); p.add_argument("--cpus", type=int, default=4)
    p.add_argument("--jobs", type=int, default=6)  # ninja's own default on a 4-thread runner
    p.add_argument("--test", action="store_true"); p.add_argument("--only", default=""); p.add_argument("--out", required=True)
    a = p.parse_args()
    if a.cpus: pin(a.cpus)
    src = pathlib.Path(a.src).resolve(); work = pathlib.Path(a.work).resolve()
    print(run(["git", "-C", str(src), "status", "--short"]))
    tag = f"{a.variant}-{a.config}"
    build = work / "b" / tag; golden = work / "golden" / tag; live = work / "live"
    for d in (build, golden):
        if d.exists(): shutil.rmtree(d)
    golden.mkdir(parents=True)
    cfg = ["cmake", "-S", str(src), "-B", str(build), "-G", "Ninja", f"-DCMAKE_BUILD_TYPE={a.config}",
           "-DCMAKE_CXX_COMPILER_LAUNCHER=ccache", "--log-level=WARNING"]
    if WIN: cfg += ["-DCMAKE_CXX_COMPILER=clang-cl", "-DCMAKE_RC_COMPILER=llvm-rc"]
    run(cfg, env={**os.environ, "CCACHE_DISABLE": "1"})
    bld = ["cmake", "--build", str(build), "-j", str(a.jobs)]
    res = []
    def emit(**k):
        k = dict(platform="win" if WIN else "linux", variant=a.variant, config=a.config, **k); res.append(k)
        print(json.dumps(k), flush=True)
        with open(a.out, "a") as f: f.write(json.dumps(k) + "\n")
    os.environ["CCACHE_DIR"] = str(golden); os.environ["CCACHE_MAXSIZE"] = "5G"
    run(["ccache", "--zero-stats"])
    t = time.perf_counter(); run(bld); emit(scenario="cold", rep=0, s=round(time.perf_counter() - t, 1), **stats())
    ed = edits(src); names = list(ed) if a.only in ("", "all") else a.only.split(",")
    if a.test:
        exe = str(build / ("StratChessTests.exe" if WIN else "StratChessTests"))
        print(run([exe, "~[slow]"], cwd=str(build))[-300:])
    for rep in range(1, a.reps + 1):
        for n in names:
            if n == "noop" and rep > 1: continue
            run(["cmake", "--build", str(build), "--target", "clean"])
            mirror(golden, live); os.environ["CCACHE_DIR"] = str(live); run(["ccache", "--zero-stats"])
            saved = [(f, f.read_bytes()) for f, _ in ed[n]]
            try:
                for f, fn in ed[n]: fn(f)
                t = time.perf_counter(); run(bld); dt = time.perf_counter() - t
            finally:
                for f, b in saved: f.write_bytes(b)
            emit(scenario=n, rep=rep, s=round(dt, 1), **stats())
    shutil.rmtree(live, ignore_errors=True)

main()
