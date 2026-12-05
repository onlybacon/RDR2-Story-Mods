#!/usr/bin/env bash
# Build NeckLock on Linux (cross-compiles Windows x64 DLLs).
#   NeckLock.asi      - the loader the game loads once (hot-reloads the core)
#   NeckLockCore.dll  - the aim code; replace it while the game runs and the loader swaps it in
#   NeckLock-single.asi - everything in one file, no hot reload (optional)
# Needs: clang, lld, llvm   (Arch: sudo pacman -S --needed clang lld llvm  - official repos)
[ -z "${BASH_VERSION:-}" ] && exec bash "$0" "$@"
set -euo pipefail
cd "$(dirname "$0")"
for t in clang lld-link llvm-dlltool; do command -v "$t" >/dev/null || { echo "Missing $t - sudo pacman -S --needed clang lld llvm"; exit 1; }; done
mkdir -p build
K='LoadLibraryA\nFreeLibrary\nGetProcAddress\nCopyFileA\nDeleteFileA\nGetFileAttributesExA\nGetModuleFileNameA\nDisableThreadLibraryCalls\nGetPrivateProfileIntA\nGetPrivateProfileStringA\nCreateFileA\nWriteFile\nCloseHandle\nGetLocalTime\nGetTickCount\nCreateFiber\nSwitchToFiber\nDeleteFiber\n'
printf "LIBRARY kernel32.dll\nEXPORTS\n$K" > build/kernel32.def
printf 'LIBRARY user32.dll\nEXPORTS\nGetAsyncKeyState\n' > build/user32.def
llvm-dlltool -m i386:x86-64 -d build/kernel32.def -l build/kernel32.lib
llvm-dlltool -m i386:x86-64 -d build/user32.def -l build/user32.lib
CF="--target=x86_64-pc-windows-msvc -O2 -ffreestanding -fno-exceptions -fno-rtti -fno-stack-protector -fno-builtin -fno-math-errno -Wall -Wno-unused-function -Wno-unused-but-set-variable"
LF="/dll /nodefaultlib /entry:DllMain /machine:x64 /subsystem:windows"
clang $CF -DNECKLOCK_CORE -c NeckLock.cpp -o build/core.obj
lld-link $LF /out:NeckLockCore.dll build/core.obj build/kernel32.lib build/user32.lib
clang $CF -c NeckLockLoader.cpp -o build/loader.obj
lld-link $LF /out:NeckLock.asi build/loader.obj build/kernel32.lib build/user32.lib
clang $CF -c NeckLock.cpp -o build/single.obj
lld-link $LF /out:NeckLock-single.asi build/single.obj build/kernel32.lib build/user32.lib
echo "Built: NeckLock.asi (loader), NeckLockCore.dll (core), NeckLock-single.asi"
