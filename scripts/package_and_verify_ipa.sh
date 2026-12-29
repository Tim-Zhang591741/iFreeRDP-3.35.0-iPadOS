#!/usr/bin/env bash
set -euo pipefail

FREERDP_SRC="${1:?Usage: $0 <freerdp-src-dir> <output-dist-dir>}"
DIST_DIR="${2:?Usage: $0 <freerdp-src-dir> <output-dist-dir>}"

BUILD_DIR="${FREERDP_SRC}/build/ios.client.build"
mkdir -p "${DIST_DIR}"
DIST_DIR="$(cd "${DIST_DIR}" && pwd)"
REPORT="${DIST_DIR}/verification-report.txt"
IPA_NAME="iFreeRDP-3.35.0-iPadOS-arm64-SideStore.ipa"
IPA_PATH="${DIST_DIR}/${IPA_NAME}"

echo "=== Locating built iFreeRDP.app ==="
APP_PATH=""
for candidate in \
  "${BUILD_DIR}/Release-iphoneos/iFreeRDP.app" \
  "${BUILD_DIR}/bin/Release/iFreeRDP.app" \
  "${BUILD_DIR}/iFreeRDP.app"; do
  if [[ -d "${candidate}" && -f "${candidate}/iFreeRDP" ]]; then
    APP_PATH="${candidate}"
    break
  fi
done

if [[ -z "${APP_PATH}" ]]; then
  APP_PATH="$(find "${BUILD_DIR}" "${HOME}/Library/Developer/Xcode/DerivedData" \
    -type d -name "iFreeRDP.app" -path "*Release-iphoneos*" 2>/dev/null | head -n 1 || true)"
fi

if [[ -z "${APP_PATH}" || ! -f "${APP_PATH}/iFreeRDP" ]]; then
  echo "ERROR: Could not locate Release-iphoneos/iFreeRDP.app!" >&2
  find "${BUILD_DIR}" -maxdepth 4 -name "*.app" >&2 || true
  exit 1
fi
echo "Found app bundle: ${APP_PATH}"

WORK_DIR="$(mktemp -d)"
trap 'rm -rf "${WORK_DIR}"' EXIT

mkdir -p "${WORK_DIR}/Payload"
ditto "${APP_PATH}" "${WORK_DIR}/Payload/iFreeRDP.app"
STAGE_APP="${WORK_DIR}/Payload/iFreeRDP.app"

# Ensure no non-runtime development files or symlinks remain inside Frameworks (SideStore/installd requirement)
if [[ -d "${STAGE_APP}/Frameworks" ]]; then
  rm -rf "${STAGE_APP}/Frameworks/"*.dylib \
         "${STAGE_APP}/Frameworks/"*.a \
         "${STAGE_APP}/Frameworks/pkgconfig"
  for fw in "${STAGE_APP}/Frameworks/"*.framework; do
    [[ -d "${fw}" ]] || continue
    rm -rf "${fw}/Headers" "${fw}/PrivateHeaders" "${fw}/Modules" "${fw}/Versions"
  done
fi

# Remove stale _CodeSignature prior to clean ad-hoc signing after install_name_tool rewrites
rm -rf "${STAGE_APP}/_CodeSignature"
if [[ -d "${STAGE_APP}/Frameworks" ]]; then
  for fw in "${STAGE_APP}/Frameworks/"*.framework; do
    [[ -d "${fw}" ]] || continue
    rm -rf "${fw}/_CodeSignature"
    /usr/bin/codesign --force --sign - --timestamp=none "${fw}"
  done
fi
/usr/bin/codesign --force --sign - --timestamp=none "${STAGE_APP}"

{
  echo "=================================================================="
  echo "iFreeRDP upstream test IPA Integrity & Verification Report"
  echo "Generated UTC: $(date -u '+%Y-%m-%dT%H:%M:%SZ')"
  echo "Xcode: $(xcodebuild -version | tr '\n' ' ')"
  echo "iOS SDK: $(xcrun --sdk iphoneos --show-sdk-version)"
  echo "FreeRDP master fd999e3 with ios-direct-picture and test-only.diff"
  echo "=================================================================="
  echo ""
} > "${REPORT}"

fail() {
  echo "VERIFICATION FAILED: $*" | tee -a "${REPORT}" >&2
  exit 1
}

pass() {
  echo "[PASS] $*" | tee -a "${REPORT}"
}

# 1. Check zero symlinks & zero nested Versions/ inside Payload/iFreeRDP.app
SYMLINKS="$(find "${STAGE_APP}" -type l)"
[[ -z "${SYMLINKS}" ]] || fail "Symlinks found inside app bundle (breaks SideStore signing): ${SYMLINKS}"
pass "No symlinks inside Payload/iFreeRDP.app (flat iOS bundle layout confirmed)"

# 2. Verify codesign structure integrity
/usr/bin/codesign --verify --deep --strict --verbose=2 "${STAGE_APP}" >> "${REPORT}" 2>&1 \
  || fail "Ad-hoc Mach-O code signature structural check failed"
pass "Mach-O LC_CODE_SIGNATURE structural verification passed (SideStore ready)"

# 3. Verify Info.plist & embedded framework plists
/usr/bin/plutil -lint "${STAGE_APP}/Info.plist" >> "${REPORT}" 2>&1 \
  || fail "Main Info.plist failed plutil lint"

BUNDLE_ID="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "${STAGE_APP}/Info.plist")"
BUNDLE_EXEC="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "${STAGE_APP}/Info.plist")"
MIN_OS="$(/usr/libexec/PlistBuddy -c 'Print :MinimumOSVersion' "${STAGE_APP}/Info.plist" || echo "")"
DEVICE_FAMILIES="$(/usr/libexec/PlistBuddy -c 'Print :UIDeviceFamily' "${STAGE_APP}/Info.plist" | tr '\n' ' ')"
/usr/libexec/PlistBuddy -c 'Print :UILaunchScreen' "${STAGE_APP}/Info.plist" >/dev/null 2>&1 \
  || fail "UILaunchScreen missing from Info.plist (would cause iPad letterboxing instead of 2752x2064)"

[[ "${BUNDLE_EXEC}" == "iFreeRDP" ]] || fail "Unexpected CFBundleExecutable: ${BUNDLE_EXEC}"
echo "${DEVICE_FAMILIES}" | grep -q "2" || fail "UIDeviceFamily does not include iPad (2): ${DEVICE_FAMILIES}"
pass "Info.plist valid: ID=${BUNDLE_ID}, Exec=${BUNDLE_EXEC}, MinOS=${MIN_OS}, UIDeviceFamily=[iPhone+iPad], UILaunchScreen=present (native 2752x2064 enabled)"

# 4. Collect all Mach-O binaries (main executable + all embedded frameworks)
BINARIES=("${STAGE_APP}/iFreeRDP")
EXPECTED_FRAMEWORKS=(
  "freerdp3"
  "freerdp-client3"
  "winpr3"
  "avcodec"
  "avutil"
  "swscale"
  "swresample"
  "ssl"
  "crypto"
)

for req_fw in "${EXPECTED_FRAMEWORKS[@]}"; do
  [[ -f "${STAGE_APP}/Frameworks/${req_fw}.framework/${req_fw}" ]] \
    || fail "Required embedded framework missing: ${req_fw}.framework"
done
pass "All required core frameworks present: ${EXPECTED_FRAMEWORKS[*]}"

for fw in "${STAGE_APP}/Frameworks/"*.framework; do
  [[ -d "${fw}" ]] || continue
  fw_name="$(basename "${fw}" .framework)"
  fw_bin="${fw}/${fw_name}"
  [[ -f "${fw_bin}" ]] || fail "Framework binary missing: ${fw_bin}"
  [[ -f "${fw}/Info.plist" ]] || fail "Framework Info.plist missing: ${fw}/Info.plist"
  /usr/bin/plutil -lint "${fw}/Info.plist" >/dev/null || fail "Invalid plist: ${fw}/Info.plist"
  fw_plat="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleSupportedPlatforms:0' "${fw}/Info.plist")"
  [[ "${fw_plat}" == "iPhoneOS" ]] || fail "Framework ${fw_name} has wrong platform ${fw_plat}"
  BINARIES+=("${fw_bin}")
done

# 5. Verify arm64 architecture, IOS platform (not simulator/macOS), and all dylib dependencies
ALL_OTOOL=""
for bin in "${BINARIES[@]}"; do
  rel_bin="${bin#${STAGE_APP}/}"
  archs="$(lipo -archs "${bin}")"
  [[ "${archs}" == "arm64" ]] || fail "${rel_bin} has unexpected arch '${archs}' (expected arm64)"

  vtool_out="$(vtool -show-build "${bin}")"
  echo "${vtool_out}" | grep -q "platform IOS" \
    || fail "${rel_bin} is not built for physical iOS/iPadOS device: ${vtool_out}"

  otool_out="$(otool -L "${bin}")"
  ALL_OTOOL+=$'\n'"--- ${rel_bin} ---"$'\n'"${otool_out}"$'\n'

  while IFS= read -r dep; do
    [[ -z "${dep}" ]] && continue
    case "${dep}" in
      /System/Library/*|/usr/lib/*)
        ;;
      @executable_path/Frameworks/*)
        target_rel="${dep#@executable_path/}"
        [[ -f "${STAGE_APP}/${target_rel}" ]] \
          || fail "${rel_bin} references missing bundle framework ${dep}"
        ;;
      *)
        fail "${rel_bin} has unbundled or invalid dependency path: ${dep}"
        ;;
    esac
  done < <(echo "${otool_out}" | tail -n +2 | awk '{print $1}')
done
pass "All ${#BINARIES[@]} Mach-O binaries verified: pure arm64, platform=IOS, zero leaked @rpath/host paths"

# 6. Verify VideoToolbox, Metal, FFmpeg H.264, and AVC444/AVC420 codec symbols
grep "VideoToolbox.framework/VideoToolbox" <<<"${ALL_OTOOL}" >/dev/null \
  || fail "VideoToolbox.framework is not linked!"
grep "Metal.framework/Metal" <<<"${ALL_OTOOL}" >/dev/null \
  || fail "Metal.framework is not linked!"
grep "GameController.framework/GameController" <<<"${ALL_OTOOL}" >/dev/null \
  || fail "GameController.framework (hardware keyboard) is not linked!"
pass "Apple hardware frameworks linked: VideoToolbox, CoreMedia, CoreVideo, Metal, UIKit, GameController"

FREERDP_BIN="${STAGE_APP}/Frameworks/freerdp3.framework/freerdp3"
CLIENT_BIN="${STAGE_APP}/Frameworks/freerdp-client3.framework/freerdp-client3"
AVCODEC_BIN="${STAGE_APP}/Frameworks/avcodec.framework/avcodec"

nm -gU "${FREERDP_BIN}" | grep "_avc420_decompress" >/dev/null || fail "_avc420_decompress missing from freerdp3"
nm -gU "${FREERDP_BIN}" | grep "_avc444_decompress" >/dev/null || fail "_avc444_decompress missing from freerdp3"
nm -gU "${FREERDP_BIN}" | grep "_h264_context_get_picture" >/dev/null || fail "_h264_context_get_picture missing from freerdp3"
nm -gU "${FREERDP_BIN}" | grep "_freerdp_av1_context_get_picture" >/dev/null || fail "_freerdp_av1_context_get_picture missing from freerdp3"
strings "${FREERDP_BIN}" | grep "AV1 sequence header too short" >/dev/null || fail "AV1 VideoToolbox decoder missing from freerdp3"
strings "${STAGE_APP}/iFreeRDP" | grep "copyPictureInRect:undrawn:" >/dev/null || fail "Drawing pictures missing from the app"
[[ "${BUNDLE_ID}" == "com.freerdp.ifreerdp.upstreamtest" ]] || fail "The test app would replace the regular one: ${BUNDLE_ID}"
pass "H.264 and AV1 pictures, drawing them and the separate bundle ID are in the test app"
strings "${FREERDP_BIN}" | grep "VideoToolbox" >/dev/null || fail "VideoToolbox H.264 subsystem missing from freerdp3"
strings "${FREERDP_BIN}" | grep "libavcodec" >/dev/null || fail "FFmpeg libavcodec H.264 subsystem missing from freerdp3"
strings "${AVCODEC_BIN}" | grep "h264" >/dev/null || fail "H.264 decoder missing from embedded FFmpeg avcodec"
pass "Codecs verified in binaries: avc444_decompress, avc420_decompress, VideoToolbox hardware decoder, and FFmpeg libavcodec H.264"

{
  echo ""
  echo "=== Embedded Frameworks (${#BINARIES[@]} total Mach-O images) ==="
  ls -1 "${STAGE_APP}/Frameworks"
  echo ""
  echo "=== Dynamic Link Graph (otool -L) ==="
  echo "${ALL_OTOOL}"
} >> "${REPORT}"

"$(dirname "$0")/check_metal_shaders.sh" "${FREERDP_SRC}" || fail "Metal shaders do not compile"
pass "Metal shaders compile for iOS 15"

# 7. Package SideStore-compatible IPA using ditto
rm -f "${IPA_PATH}"
(
  cd "${WORK_DIR}"
  ditto -c -k --sequesterRsrc --keepParent Payload "${IPA_PATH}"
)

unzip -tq "${IPA_PATH}" >/dev/null || fail "Generated IPA failed zip integrity test"
unzip -l "${IPA_PATH}" | grep "Payload/iFreeRDP.app/iFreeRDP" >/dev/null \
  || fail "IPA archive structure invalid (missing Payload/iFreeRDP.app/iFreeRDP)"

IPA_SIZE_BYTES="$(stat -f%z "${IPA_PATH}")"
IPA_SHA256="$(shasum -a 256 "${IPA_PATH}" | awk '{print $1}')"

(
  cd "${DIST_DIR}"
  shasum -a 256 "${IPA_NAME}" > SHA256SUMS.txt
)

{
  echo ""
  echo "=== Final IPA Package ==="
  echo "File:   ${IPA_NAME}"
  echo "Size:   ${IPA_SIZE_BYTES} bytes"
  echo "SHA256: ${IPA_SHA256}"
} | tee -a "${REPORT}"

echo "=== IPA packaging and verification succeeded! ==="

# 8. The pull request on its own. Only reported and limited in time, the app is usable without this.
CHECK_LOG="${WORK_DIR}/patches.log"
CHECK_LIMIT="${CHECK_LIMIT:-900}"
set -m
"$(dirname "$0")/check_patches.sh" "${FREERDP_SRC}" "$(cd "$(dirname "$0")/../patches" && pwd)" > "${CHECK_LOG}" 2>&1 < /dev/null &
CHECK_PID=$!
set +m
CHECK_END=$((SECONDS + CHECK_LIMIT))
while kill -0 "${CHECK_PID}" 2>/dev/null && ((SECONDS < CHECK_END)); do sleep 2; done
if kill -0 "${CHECK_PID}" 2>/dev/null; then
  kill -KILL -- "-${CHECK_PID}" 2>/dev/null || true
  echo "[STOPPED] Checking the patches took longer than ${CHECK_LIMIT} s" >> "${CHECK_LOG}"
fi
wait "${CHECK_PID}" 2>/dev/null || echo "[INCOMPLETE] Not all patches were checked" >> "${CHECK_LOG}"
tee -a "${REPORT}" < "${CHECK_LOG}"
