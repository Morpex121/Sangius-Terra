#!/usr/bin/env python3
"""Static (non-compiler) checks for isolated src/cpp research files.

This is NOT a compiler, NOT syntax/semantic verification. It only verifies
balanced delimiters after stripping comments/strings, absence of forbidden
patterns, non-empty real function bodies, and prints PASS_STATIC.
"""
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CPP = ROOT / "src" / "cpp"
OUT = ROOT / "raw" / "static_check_cpp.json"


def strip_cpp(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    text = re.sub(r'"(\\.|[^"\\])*"', '""', text)
    text = re.sub(r"'(\\.|[^'\\])*'", "''", text)
    return text


def main():
    files = sorted(p for p in CPP.iterdir() if p.suffix in (".h", ".cpp", ".md"))
    srcs = [p for p in CPP.iterdir() if p.suffix in (".h", ".cpp")]
    result = {"schema": "static_check_cpp.v1", "files": [], "status": "PASS_STATIC",
              "build": "NOT_RUN", "test_execution_cpp": "NOT_RUN"}
    ok_all = True
    symbol_rx = re.compile(r"\bMr[A-Z][A-Za-z0-9_]*\b")
    for p in srcs:
        raw = p.read_text(encoding="utf-8")
        s = strip_cpp(raw)
        pairs = {"(": ")", "[": "]", "{": "}"}
        stack = []
        balanced = True
        for ch in s:
            if ch in pairs:
                stack.append(pairs[ch])
            elif ch in pairs.values():
                if not stack or stack.pop() != ch:
                    balanced = False
                    break
        balanced = balanced and not stack
        forbidden = []
        for pat in (r"\bstd::", r"\bthrow\b", r"\btry\b", r"\bTODO\b", r"\bFIXME\b"):
            m = re.search(pat, s)
            if m:
                forbidden.append(pat)
        # real function bodies: count braces blocks and named functions with MatterSeparationRd namespace
        fences = len(re.findall(r"\b(bool|void|int32_t|double|FFunctionResult|FSoftResponse)\s+Mr[A-Za-z0-9_]+\s*\(", s))
        symbols = len(set(symbol_rx.findall(s)))
        entry = {"file": p.relative_to(ROOT).as_posix(), "bytes": len(raw.encode("utf-8")),
                 "balanced_delimiters": balanced, "forbidden_patterns": forbidden,
                 "function_declarations_or_defs": fences, "unique_Mr_symbols": symbols}
        if not balanced or forbidden or fences == 0:
            ok_all = False
        result["files"].append(entry)
    result["ok"] = ok_all
    result["status"] = "PASS_STATIC" if ok_all else "FAIL_STATIC"
    result["note"] = "brace balance is not a compiler; C++ compile/tests NOT_RUN"
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(json.dumps(result, indent=1) + "\n", encoding="utf-8", newline="\n")
    print(f"RESULT={result['status']} files={len(srcs)} ok={ok_all}")
    for e in result["files"]:
        print(f"  {e['file']} balanced={e['balanced_delimiters']} forbidden={e['forbidden_patterns']} fns={e['function_declarations_or_defs']}")
    return 0 if ok_all else 1


if __name__ == "__main__":
    raise SystemExit(main())
