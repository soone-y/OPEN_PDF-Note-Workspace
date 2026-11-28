[CmdletBinding()]
param()
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$output = Join-Path $repo ('out/tests/annotation_page_target/' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $output | Out-Null
$exe = Join-Path $output 'annotation_page_target_tests.exe'
. (Join-Path $PSScriptRoot "test_build_cache.ps1")
Invoke-TestBuild -Name 'annotation_page_target_tests' -RepoRoot $repo -Compiler (Get-Command g++ -ErrorAction Stop).Source `
    -CxxFlags @('-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror', '-Isrc', '-Ithird_party/pdfium/include') `
    -Sources @('tests/unit/annotation_page_target_tests.cpp') `
    -LinkArguments @('-static-libgcc', '-static-libstdc++') -Output $exe
& $exe *> (Join-Path $output 'result.log')
$result = $LASTEXITCODE
Get-Content -LiteralPath (Join-Path $output 'result.log')
Write-Host "Evidence: $output"
if ($result -ne 0) { throw "Annotation page target tests failed: $result" }
