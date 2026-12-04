[CmdletBinding()]
param()
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$output = Join-Path $repoRoot ('out/tests/workspace_write_boundary/' + [guid]::NewGuid().ToString('N'))
$work = Join-Path $output 'work'
New-Item -ItemType Directory -Path $work | Out-Null
$testExe = Join-Path $output 'workspace_write_boundary_tests.exe'
. (Join-Path $PSScriptRoot 'test_build_cache.ps1')
Invoke-TestBuild -Name 'workspace_write_boundary_tests' -RepoRoot $repoRoot -Compiler (Get-Command g++ -ErrorAction Stop).Source `
    -Sources @('tests/unit/workspace_write_boundary_tests.cpp') `
    -CxxFlags @('-std=gnu++17', '-O2', '-Wall', '-Wextra', '-Werror', '-Isrc', '-municode') `
    -LinkArguments @('-municode', '-static-libgcc', '-static-libstdc++') -Output $testExe
$resultLog = Join-Path $output 'result.log'
# The test creates directory junctions (mklink /J needs no elevation) only under $work.
& $testExe $work *> $resultLog
$testExit = $LASTEXITCODE
Get-Content -LiteralPath $resultLog
Write-Host "Evidence: $output"
if ($testExit -ne 0) { throw "Workspace write boundary tests failed: $testExit" }
