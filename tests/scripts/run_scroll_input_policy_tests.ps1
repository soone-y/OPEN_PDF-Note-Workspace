[CmdletBinding()]
param()
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$output = Join-Path $repoRoot ('out/tests/scroll_input_' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $output | Out-Null
$executable = Join-Path $output 'scroll_input_policy_tests.exe'
. (Join-Path $PSScriptRoot "test_build_cache.ps1")
Invoke-TestBuild -Name 'scroll_input_policy_tests' -RepoRoot $repoRoot -Compiler (Get-Command g++ -ErrorAction Stop).Source `
    -CxxFlags @('-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror', '-Isrc') `
    -Sources @('tests/unit/scroll_input_policy_tests.cpp') `
    -LinkArguments @('-static-libgcc', '-static-libstdc++', '-lcomctl32') -Output $executable
& $executable *> (Join-Path $output 'result.log')
$testResult = $LASTEXITCODE
Get-Content -LiteralPath (Join-Path $output 'result.log')
Write-Host "Evidence: $output"
if ($testResult -ne 0) { throw "Scroll input policy failed: $testResult" }
