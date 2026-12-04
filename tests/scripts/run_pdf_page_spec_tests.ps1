[CmdletBinding()]
param()
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$output = Join-Path $repoRoot ('out/tests/pdf_page_spec/' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $output | Out-Null
$testExe = Join-Path $output 'pdf_page_spec_tests.exe'
. (Join-Path $PSScriptRoot 'test_build_cache.ps1')
Invoke-TestBuild -Name 'pdf_page_spec_tests' -RepoRoot $repoRoot -Compiler (Get-Command g++ -ErrorAction Stop).Source `
    -Sources @('tests/unit/pdf_page_spec_tests.cpp', 'src/file_output/pdf_page_spec.cpp') `
    -CxxFlags @('-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror', '-Isrc') `
    -LinkArguments @('-static-libgcc', '-static-libstdc++') -Output $testExe
$resultLog = Join-Path $output 'result.log'
& $testExe *> $resultLog
$testExit = $LASTEXITCODE
Get-Content -LiteralPath $resultLog
Write-Host "Evidence: $output"
if ($testExit -ne 0) { throw "PDF page spec tests failed: $testExit" }
