param(
    [string]$Toolchain = 'C:\msys64\ucrt64\bin',
    [switch]$SkipRegistryTest
)
$ErrorActionPreference = 'Stop'
$env:Path = "$Toolchain;$env:Path"
Push-Location -LiteralPath $PSScriptRoot
try {
    $triplet = & gcc -dumpmachine
    if ($LASTEXITCODE -ne 0 -or $triplet -ne 'x86_64-w64-mingw32') {
        throw 'An x86_64 MinGW-w64 GCC toolchain is required.'
    }
    & .\make-icons.ps1
    & windres --input resources.rc --output generated\resources.o --output-format coff
    if ($LASTEXITCODE -ne 0) {
        throw 'Resource compilation failed.'
    }
    & gcc -std=c11 -Wall -Wextra -Wpedantic -Werror -O2 -municode -mwindows -static-libgcc `
        saver_corner.c generated\resources.o -o SaverCorner.exe -lshell32 -luser32 -ladvapi32 -lwtsapi32
    if ($LASTEXITCODE -ne 0) {
        throw 'Build failed.'
    }
    $test = Start-Process -FilePath (Join-Path $PSScriptRoot 'SaverCorner.exe') `
        -ArgumentList '--self-test' -WindowStyle Hidden -Wait -PassThru
    if ($test.ExitCode -ne 0) {
        throw "Self-test failed: $($test.ExitCode)"
    }
    if ($SkipRegistryTest) {
        Write-Warning 'Autostart registry test skipped explicitly.'
    } else {
        $test = Start-Process -FilePath (Join-Path $PSScriptRoot 'SaverCorner.exe') `
            -ArgumentList '--self-test-autostart-registry' -WindowStyle Hidden -Wait -PassThru
        if ($test.ExitCode -ne 0) {
            throw "Autostart registry self-test failed: $($test.ExitCode)"
        }
    }
    Write-Host 'Build and self-test passed.'
} finally {
    Pop-Location
}
