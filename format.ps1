param(
    [switch]$Check,
    [string]$ClangFormat = 'clang-format'
)

$ErrorActionPreference = 'Stop'
$sourceFiles = @('saver_corner.c', 'resource.h')
Push-Location -LiteralPath $PSScriptRoot
try {
    if ($Check) {
        & $ClangFormat --dry-run --Werror @sourceFiles
    } else {
        & $ClangFormat -i @sourceFiles
    }
    if ($LASTEXITCODE -ne 0) {
        throw 'C formatting check or update failed.'
    }
} finally {
    Pop-Location
}
