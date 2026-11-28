[CmdletBinding()]
param()

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$compiler = Get-Command gcc -ErrorAction Stop
$outDir = Join-Path $repoRoot "out\tests"
$exe = Join-Path $outDir "md4c_allocation_failure_tests.exe"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
Push-Location -LiteralPath $repoRoot
try {
    . (Join-Path $PSScriptRoot "test_build_cache.ps1")
    Invoke-TestBuild -Name "md4c_allocation_failure_tests" -RepoRoot $repoRoot -Compiler $compiler.Source `
        -CFlags @("-std=c99", "-O2", "-Wall", "-Wextra", "-DMD4C_USE_UTF16") `
        -Sources @("tests/unit/md4c_allocation_failure_tests.c") -Output $exe
    & $exe
    if ($LASTEXITCODE -ne 0) { throw "MD4C allocation cleanup regression failed" }
}
finally { Pop-Location }
