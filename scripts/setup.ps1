# Installs the TriOS toolchain on Windows through MSYS2.
$ErrorActionPreference = 'Stop'
$bash = 'C:\msys64\usr\bin\bash.exe'
if (-not (Test-Path $bash)) {
    throw 'MSYS2 not found. Install it from https://www.msys2.org and run this again.'
}
$prefix = 'mingw-w64-ucrt-x86_64'
$packages = @('nasm', 'clang', 'lld', 'llvm-tools', 'qemu', 'python') | ForEach-Object { "$prefix-$_" }
& $bash -lc "pacman -S --needed --noconfirm $($packages -join ' ') make"
if ($LASTEXITCODE -ne 0) { throw 'pacman failed' }
Write-Host 'Done. Open the "MSYS2 UCRT64" terminal, go to the project folder and run: make run'
