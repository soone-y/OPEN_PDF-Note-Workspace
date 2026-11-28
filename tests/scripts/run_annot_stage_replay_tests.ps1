[CmdletBinding()]
param()

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$outDir = Join-Path $repoRoot "out\tests"
$exe = Join-Path $outDir "annot_stage_replay_tests.exe"
$compiler = Get-Command g++ -ErrorAction Stop
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
Push-Location -LiteralPath $repoRoot
try {
    . (Join-Path $PSScriptRoot "test_build_cache.ps1")
    Invoke-TestBuild -Name "annot_stage_replay_tests" -RepoRoot $repoRoot -Compiler $compiler.Source `
        -CxxFlags @("-std=gnu++17", "-O2", "-Wall", "-Wextra", "-Isrc", "-Ithird_party/pdfium/include") `
        -Sources @("tests/unit/annot_stage_replay_tests.cpp", "src/clrop/json.cpp") -Output $exe
    $priorPath = $env:PATH
    try {
        $env:PATH = (Split-Path -Parent $compiler.Source) + ";" + $priorPath
        & $exe
        if ($LASTEXITCODE -ne 0) { throw "annotation stage replay tests failed" }
    }
    finally { $env:PATH = $priorPath }
}
finally { Pop-Location }
