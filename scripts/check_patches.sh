#!/usr/bin/env bash
# Checks the format of the pull request and compiles it without the test-only changes
set -euo pipefail

cd "${1:?Usage: $0 <freerdp-src-dir> <patches-dir>}"
PATCHES="${2:?Usage: $0 <freerdp-src-dir> <patches-dir>}"

echo ""
echo "=== Format ==="
git apply -R "${PATCHES}/test-only.diff"
git apply -R "${PATCHES}/ios-direct-picture.diff"
git add -A
git -c user.name=ci -c user.email=ci@localhost commit -q -m base
git apply "${PATCHES}/ios-direct-picture.diff"
# Homebrew would build LLVM from source on Intel, only accept a prebuilt package
tools="$(mktemp -d)"
if python3 -m venv "${tools}" && "${tools}/bin/pip" install -q --only-binary :all: clang-format; then
  "${tools}/bin/clang-format" --version
  PATH="${tools}/bin:${PATH}" git clang-format --diff || true
else
  echo "[SKIP] clang-format is not available"
fi

echo "=== Without the test-only changes ==="
git apply "${PATCHES}/build-fixes.diff"
log="$(mktemp)"
if cmake --build build/ios.client.build --config Release -- -jobs "$(sysctl -n hw.ncpu)" \
  CODE_SIGNING_ALLOWED=NO CODE_SIGNING_REQUIRED=NO CODE_SIGN_IDENTITY="" > "${log}" 2>&1; then
  echo "[PASS] compiles on its own, $(grep -c CompileC "${log}" || true) files compiled"
else
  echo "[FAIL] does not compile on its own"
  grep -iE "error[: ]|\*\*\*" "${log}" | sort -u | head -30 || true
  echo "--- the last lines of the build log"
  tail -40 "${log}"
fi
grep -E "(RDPSession|ios_freerdp|h264|av1|gfx)[^ ]*:[0-9]+:[0-9]+: (warning|error)" "${log}" | sort -u || true
