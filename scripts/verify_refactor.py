"""Compare compiler inputs and optimized IR against an explicit stable baseline."""
import argparse
import difflib
import hashlib
import json
import re
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def tokens(text):
    # Preprocessor output contains no comments. Preserve quoted whitespace verbatim.
    raw = re.findall(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|[A-Za-z_0-9]+|[^\s]', text)
    result = []
    for token in raw:
        if result and result[-1].startswith('"') and token.startswith('"'):
            previous = result[-1][1:-1]
            current = token[1:-1]
            # Do not join an escape whose consumption would cross the literal boundary.
            if (re.search(r'\\x[0-9a-fA-F]+$', previous) and re.match(r'[0-9a-fA-F]', current)
                    or re.search(r'(?<!\\)\\[0-7]{1,2}$', previous) and re.match(r'[0-7]', current)):
                raise ValueError("Ambiguous literal boundary; compare explicitly")
            result[-1] = '"' + previous + current + '"'
        else:
            result.append(token)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline", type=Path, required=True)
    parser.add_argument("--toolchain", type=Path, required=True)
    args = parser.parse_args()
    before = args.baseline.resolve()
    out = ROOT / "out/equivalence"
    out.mkdir(parents=True, exist_ok=True)
    old = out / "baseline"
    old.mkdir(exist_ok=True)
    for path in before.iterdir():
        if path.suffix in {".cpp", ".h", ".inl"}:
            shutil.copy2(path, old / path.name)
    build = (ROOT / "src/GuardBuild.h").read_text("utf-8")
    version = re.search(r'#define LG_BUILD_TEXT "([^"]+)"', build).group(1)
    header = old / "GuardBuild.h"
    header.write_text(re.sub(r'(#define LG_BUILD_TEXT )"[^"]+"', r'\g<1>"' + version + '"',
                             header.read_text("utf-8")), encoding="utf-8")
    compiler = args.toolchain.resolve() / "x86_64-w64-mingw32-clang++.exe"
    common = [str(compiler), "-std=c++23", "-O2", "-DNDEBUG", "-DLG_LOOSE_CLEANUP", "-fms-extensions",
              "-I", str(ROOT / "third_party/minhook/include"), "-I", str(ROOT / "third_party/reframework/include")]
    outputs = {}
    for label, source in [("baseline", old), ("refactored", ROOT / "src")]:
        cpp = source / "DStorageFileLifetimeGuard.cpp"
        preprocessed = out / (label + ".ii")
        ir = out / (label + ".ll")
        for flags in [["-E", "-P", str(cpp), "-o", str(preprocessed)],
                      ["-S", "-emit-llvm", str(cpp), "-o", str(ir)]]:
            subprocess.run([*common, "-I", str(source), *flags], check=True, capture_output=True, timeout=120)
        pp = preprocessed.read_text("utf-8")
        llvm = ir.read_text("utf-8")
        llvm = re.sub(r"^; ModuleID = .*\n", "", llvm, flags=re.M)
        llvm = re.sub(r"^source_filename = .*\n", "", llvm, flags=re.M)
        llvm = re.sub(r'^(!\d+ = !DIFile)\(.*\)$', r'\1(filename: "source", directory: "source")', llvm, flags=re.M)
        outputs[label] = (tokens(pp), llvm)
    passed = outputs["baseline"] == outputs["refactored"]
    result = dict(passed=passed, normalized_version=version,
                  preprocessed_tokens_equal=outputs["baseline"][0] == outputs["refactored"][0],
                  optimized_ir_equal=outputs["baseline"][1] == outputs["refactored"][1],
                  baseline_cpp_sha256=digest(before / "DStorageFileLifetimeGuard.cpp"),
                  token_count=len(outputs["refactored"][0]),
                  normalization=["release version", "adjacent plain string literals", "source-location metadata"],
                  compiler=subprocess.check_output([str(compiler), "--version"]).decode().splitlines()[0])
    (out / "result.json").write_text(json.dumps(result, indent=2), encoding="utf-8")
    if not passed:
        diff = difflib.unified_diff(outputs["baseline"][1].splitlines(), outputs["refactored"][1].splitlines(),
                                    fromfile="stable", tofile="refactored")
        (out / "ir.diff").write_text("\n".join(diff), encoding="utf-8")
        raise AssertionError(json.dumps(result))
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
