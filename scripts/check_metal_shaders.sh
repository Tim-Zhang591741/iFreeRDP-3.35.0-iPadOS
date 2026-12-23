#!/usr/bin/env bash
# The app compiles its Metal shaders at run time and falls back silently if that fails, so compile
# them here as well.
set -euo pipefail

VIEW="${1:?Usage: $0 <freerdp-src-dir>}/client/iOS/Views/RDPSessionView.m"
WORK_DIR="$(mktemp -d)"
trap 'rm -rf "${WORK_DIR}"' EXIT

python3 - "${VIEW}" "${WORK_DIR}" <<'PY'
import ast, re, sys

source = open(sys.argv[1]).read()
shaders = re.findall(r'NSString \*(\w*[sS]haderSource) =\n(.*?);\n(?=\n|\t\w)', source, re.S)
assert len(shaders) == 2, [name for name, _ in shaders]
for name, body in shaders:
    lines = [line.strip().lstrip('@') for line in body.split('\n')]
    text = ''.join(ast.literal_eval(line) for line in lines if line.startswith('"'))
    open(f'{sys.argv[2]}/{name}.metal', 'w').write(text)
PY

# Xcode 26 ships the Metal compiler separately
xcrun --sdk iphoneos metal --version >/dev/null 2>&1 || xcodebuild -downloadComponent MetalToolchain
for shader in "${WORK_DIR}"/*.metal; do
  xcrun --sdk iphoneos metal -target air64-apple-ios15.0 -Wall -c "${shader}" -o "${shader%.metal}.air"
  echo "compiled $(basename "${shader}")"
done
