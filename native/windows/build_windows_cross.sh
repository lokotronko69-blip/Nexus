#!/usr/bin/env bash
set -euo pipefail

# Nexus Sovereign v3.0.0 — Cross-Compilador Linux/Kali -> Windows PE32+ (MinGW-w64 + NSIS)
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUTPUT_EXE="${1:-}"

command -v x86_64-w64-mingw32-g++ >/dev/null 2>&1 || {
  echo "ERROR: Falta x86_64-w64-mingw32-g++ (instala con: sudo apt-get install -y mingw-w64)" >&2
  exit 1
}
command -v makensis >/dev/null 2>&1 || {
  echo "ERROR: Falta makensis (instala con: sudo apt-get install -y nsis)" >&2
  exit 1
}

cd "$SCRIPT_DIR"
echo "[Nexus Cross-Build] Compilando NexusNative.exe (C++20 PE32+ x64 estatico)..."
x86_64-w64-mingw32-g++ -std=c++20 -O2 -mwindows -municode \
  -static -static-libgcc -static-libstdc++ \
  NexusWinHost.cpp -o NexusNative.exe \
  -lshell32 -lole32 -lshlwapi -luser32 -lgdi32 -ladvapi32 -lws2_32

if [[ ! -f "$SCRIPT_DIR/NexusNative.exe" ]]; then
  echo "ERROR: No se genero NexusNative.exe." >&2
  exit 1
fi

if [[ -z "$OUTPUT_EXE" ]]; then
  REPO_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
  mkdir -p "$REPO_ROOT/data/releases"
  OUTPUT_EXE="$REPO_ROOT/data/releases/NexusSetup.exe"
else
  mkdir -p "$(dirname "$OUTPUT_EXE")"
fi

echo "[Nexus Cross-Build] Empaquetando NexusSetup.exe con NSIS (Unicode + LZMA)..."
makensis -DNEXUS_EXE_SOURCE="NexusNative.exe" -DNEXUS_SETUP_OUT="$OUTPUT_EXE" NexusSetup.nsi

if [[ ! -f "$OUTPUT_EXE" ]]; then
  echo "ERROR: makensis no genero $OUTPUT_EXE." >&2
  exit 1
fi

echo "[Nexus Cross-Build] Instalador Windows PE32+ listo en: $OUTPUT_EXE"
