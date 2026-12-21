#!/usr/bin/env bash
# Build AutoWalk.asi on Linux (cross-compiles a Windows x64 DLL).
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
GetTickCount
GetPrivateProfileStringA
EOF
llvm-dlltool -m i386:x86-64 -d build/kernel32.def -l build/kernel32.lib
printf 'LIBRARY user32.dll\nEXPORTS\nGetAsyncKeyState\n' > build/user32.def
llvm-dlltool -m i386:x86-64 -d build/user32.def -l build/user32.lib

clang --target=x86_64-pc-windows-msvc -O2 -c AutoWalk.cpp -o build/AutoWalk.obj \
  -ffreestanding -fno-exceptions -fno-rtti -fno-stack-protector -fno-builtin -fno-math-errno -Wall -Wno-unused-function

lld-link /dll /nodefaultlib /entry:DllMain /machine:x64 /subsystem:windows \
  /out:AutoWalk.asi build/AutoWalk.obj build/kernel32.lib build/user32.lib

echo "Built: $(pwd)/AutoWalk.asi"
