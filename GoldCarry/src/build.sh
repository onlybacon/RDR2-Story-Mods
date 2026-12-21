#!/usr/bin/env bash
# Build GoldCarry.asi on Linux (cross-compiles a Windows x64 DLL).
# Needs: clang, lld, llvm   (Arch: sudo pacman -S --needed clang lld llvm  — official repos)
[ -z "${BASH_VERSION:-}" ] && exec bash "$0" "$@"
set -euo pipefail
cd "$(dirname "$0")"

for t in clang lld-link llvm-dlltool; do
  command -v "$t" >/dev/null || { echo "Missing $t — install: sudo pacman -S --needed clang lld llvm"; exit 1; }
done

mkdir -p build
cat > build/kernel32.def <<'EOF'
LIBRARY kernel32.dll
EXPORTS
LoadLibraryA
GetModuleFileNameA
DisableThreadLibraryCalls
GetPrivateProfileIntA
CreateFileA
WriteFile
CloseHandle
GetLocalTime
GetPrivateProfileStringA
WritePrivateProfileStringA
EOF
llvm-dlltool -m i386:x86-64 -d build/kernel32.def -l build/kernel32.lib

clang --target=x86_64-pc-windows-msvc -O2 -c GoldCarry.cpp -o build/GoldCarry.obj \
  -ffreestanding -fno-exceptions -fno-rtti -fno-stack-protector -fno-builtin -fno-math-errno -Wall -Wno-unused-function

lld-link /dll /nodefaultlib /entry:DllMain /machine:x64 /subsystem:windows \
  /out:GoldCarry.asi build/GoldCarry.obj build/kernel32.lib

echo "Built: $(pwd)/GoldCarry.asi"
