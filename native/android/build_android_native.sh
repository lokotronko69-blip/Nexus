#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SERVER_URL="${1:-https://192.168.1.100:3443}"
CERT_PIN_SHA256="${2:-}"
OUTPUT_APK="${3:-${NEXUS_OUTPUT_APK:-}}"

echo "[Nexus Android C++20 NDK] Verificando entorno JDK 17, keytool, Gradle 8.7 y Android SDK/NDK 26.3.11579264..."
SDK_ROOT="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-}}"
if [[ -z "$SDK_ROOT" || ! -d "$SDK_ROOT" ]]; then
  echo "ERROR: Define ANDROID_HOME o ANDROID_SDK_ROOT apuntando al Android SDK antes de compilar." >&2
  exit 1
fi
if [[ ! -d "$SDK_ROOT/ndk" ]]; then
  echo "ERROR: No se encontro subdirectorio ndk/ dentro de $SDK_ROOT." >&2
  exit 1
fi

command -v java >/dev/null 2>&1 || {
  echo "ERROR: java (JDK 17) no encontrado en PATH." >&2
  exit 1
}
command -v keytool >/dev/null 2>&1 || {
  echo "ERROR: keytool no encontrado en PATH." >&2
  exit 1
}

if [[ -z "$CERT_PIN_SHA256" ]]; then
  echo "AVISO: Pasa el pin SHA-256 DER (64 hex) del certificado LAN como segundo argumento para activar SSL Pinning."
fi

cd "$SCRIPT_DIR"
KEYSTORE_PATH="$SCRIPT_DIR/app/nexus-release.jks"
KEYSTORE_PASS="${NEXUS_KEYSTORE_PASS:-nexusSovereign2026}"

if [[ ! -f "$KEYSTORE_PATH" ]]; then
  echo "[Nexus Android] Generando keystore v1/v2 en $KEYSTORE_PATH (alias nexus)..."
  keytool -genkeypair -v \
    -keystore "$KEYSTORE_PATH" \
    -storepass "$KEYSTORE_PASS" \
    -keypass "$KEYSTORE_PASS" \
    -alias nexus \
    -keyalg RSA \
    -keysize 2048 \
    -validity 10000 \
    -dname "CN=Nexus Sovereign,O=Nexus,C=ES"
  chmod 0600 "$KEYSTORE_PATH" || true
fi

GRADLE_BIN="./gradlew"
if [[ ! -x "$GRADLE_BIN" ]]; then
  GRADLE_BIN="gradle"
fi

command -v "$GRADLE_BIN" >/dev/null 2>&1 || {
  echo "ERROR: No se encontro ./gradlew ni gradle en PATH." >&2
  exit 1
}

NEXUS_KEYSTORE_PASS="$KEYSTORE_PASS" "$GRADLE_BIN" assembleRelease --no-daemon \
  -PNEXUS_SERVER_URL="$SERVER_URL" \
  -PNEXUS_CERT_PIN_SHA256="$CERT_PIN_SHA256"

BUILT_APK="$SCRIPT_DIR/app/build/outputs/apk/release/app-release.apk"
if [[ ! -f "$BUILT_APK" ]]; then
  echo "ERROR: No se encontro app-release.apk tras assembleRelease." >&2
  exit 1
fi

if [[ -z "$OUTPUT_APK" ]]; then
  REPO_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
  mkdir -p "$REPO_ROOT/data/releases"
  OUTPUT_APK="$REPO_ROOT/data/releases/NexusSovereign.apk"
else
  mkdir -p "$(dirname "$OUTPUT_APK")"
fi

cp -f "$BUILT_APK" "$OUTPUT_APK"
if [[ -x "$SDK_ROOT/build-tools/34.0.0/apksigner" ]]; then
  "$SDK_ROOT/build-tools/34.0.0/apksigner" verify "$OUTPUT_APK"
fi
echo "[Nexus Android] APK firmado v1/v2 listo en: $OUTPUT_APK"
