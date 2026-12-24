#!/usr/bin/env bash
# Checks the format of the four patches and compiles each of the iOS ones on its own
set -euo pipefail

cd "${1:?Usage: $0 <freerdp-src-dir> <patches-dir>}"
PATCHES="${2:?Usage: $0 <freerdp-src-dir> <patches-dir>}"

echo ""
echo "=== Format ==="
git apply -R "${PATCHES}/all-four.diff"
git add -A
git -c user.name=ci -c user.email=ci@localhost commit -q -m base
git apply "${PATCHES}/all-four.diff"
# Homebrew would build LLVM from source on Intel, only accept a prebuilt package
tools="$(mktemp -d)"
if python3 -m venv "${tools}" && "${tools}/bin/pip" install -q --only-binary :all: clang-format; then
  "${tools}/bin/clang-format" --version
  PATH="${tools}/bin:${PATH}" git clang-format --diff || true
else
  echo "[SKIP] clang-format is not available"
fi
git apply -R "${PATCHES}/all-four.diff"

for name in 1-ios-microphone 2-ios-drawable-size 3-ios-trackpad-scroll; do
  echo "=== ${name} ==="
  for patch in "${PATCHES}/${name}"/*.patch; do git apply "${patch}"; done
  log="$(mktemp)"
  if cmake --build build/ios.client.build --config Release -- -jobs "$(sysctl -n hw.ncpu)" \
    CODE_SIGNING_ALLOWED=NO CODE_SIGNING_REQUIRED=NO CODE_SIGN_IDENTITY="" > "${log}" 2>&1; then
    echo "[PASS] ${name} compiles on its own, $(grep -c CompileC "${log}" || true) files compiled"
  else
    echo "[FAIL] ${name} does not compile on its own"
  fi
  grep -E "(audin_|RDPSession|RDPKeyboard|ConnectionParams|AdvancedBookmark)[^ ]*:[0-9]+:[0-9]+: (warning|error)" "${log}" | sort -u || true
  git checkout -q HEAD -- .
done
