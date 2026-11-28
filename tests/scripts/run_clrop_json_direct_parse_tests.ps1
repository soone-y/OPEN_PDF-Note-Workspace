[CmdletBinding()]
param()

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$outDir = Join-Path $repoRoot "out\tests"
$exe = Join-Path $outDir "clrop_json_direct_parse_tests.exe"

$compiler = Get-Command g++ -ErrorAction SilentlyContinue
if (-not $compiler) {
    throw "g++ not found in PATH."
}
$compilerDir = Split-Path -Parent $compiler.Source

New-Item -ItemType Directory -Force -Path $outDir | Out-Null
. (Join-Path $PSScriptRoot "test_build_cache.ps1")

Push-Location -LiteralPath $repoRoot
try {
    Invoke-TestBuild -Name "clrop_json_direct_parse_tests" -RepoRoot $repoRoot -Compiler $compiler.Source `
        -CxxFlags @("-std=gnu++17", "-O2", "-Wall", "-Isrc", "-Ithird_party/pdfium/include") `
        -Sources @("tests/unit/clrop_json_direct_parse_tests.cpp", "src/clrop/json.cpp") -Output $exe

    $oldPath = $env:PATH
    try {
        $env:PATH = "$compilerDir;$oldPath"
        & $exe
        if ($LASTEXITCODE -ne 0) {
            throw "test failed"
        }
    }
    finally {
        $env:PATH = $oldPath
    }
}
finally {
    Pop-Location
}

# Keep checkpoint numeric precision and journal replay in the same CLROP gate.
& (Join-Path $PSScriptRoot "run_annot_stage_replay_tests.ps1")
& (Join-Path $PSScriptRoot "run_annotation_page_target_tests.ps1")

# Keep explicit, read-only PDF/CLROP candidate discovery in the CLROP gate.
& (Join-Path $PSScriptRoot "run_pdf_pair_discovery_tests.ps1")
