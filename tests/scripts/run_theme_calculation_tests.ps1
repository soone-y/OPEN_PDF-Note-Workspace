[CmdletBinding()]
param()
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$output = Join-Path $repoRoot ('out/tests/theme_calculation/' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $output | Out-Null
$testExe = Join-Path $output 'theme_calculation_tests.exe'
. (Join-Path $PSScriptRoot 'test_build_cache.ps1')
Invoke-TestBuild -Name 'theme_calculation_tests' -RepoRoot $repoRoot -Compiler (Get-Command g++ -ErrorAction Stop).Source `
    -Sources @('tests/unit/theme_calculation_tests.cpp', 'src/theme/theme_calculation.cpp', 'src/theme/built_in_theme.cpp') `
    -CxxFlags @('-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror', '-Isrc', '-Ithird_party/pdfium/include') `
    -LinkArguments @('-static-libgcc', '-static-libstdc++') -Output $testExe
$resultLog = Join-Path $output 'result.log'
& $testExe *> $resultLog
$testExit = $LASTEXITCODE
Get-Content -LiteralPath $resultLog
Write-Host "Evidence: $output"
if ($testExit -ne 0) { throw "Theme calculation tests failed: $testExit" }
