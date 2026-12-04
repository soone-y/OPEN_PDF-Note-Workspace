[CmdletBinding()]
param()

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$outDir = Join-Path $repoRoot "out\tests"
$exe = Join-Path $outDir "input_fuzz_regression_tests.exe"
$compiler = Get-Command g++ -ErrorAction SilentlyContinue
if (-not $compiler) { throw "g++ not found in PATH." }
$compilerDir = Split-Path -Parent $compiler.Source

New-Item -ItemType Directory -Force -Path $outDir | Out-Null
. (Join-Path $PSScriptRoot "test_build_cache.ps1")
Push-Location -LiteralPath $repoRoot
try {
    & (Join-Path $PSScriptRoot "run_page_rotation_tests.ps1")
    & (Join-Path $PSScriptRoot "run_scroll_input_policy_tests.ps1")
    & (Join-Path $PSScriptRoot "run_md4c_allocation_failure_tests.ps1")
    Invoke-TestBuild -Name "input_fuzz_regression_tests" -RepoRoot $repoRoot -Compiler $compiler.Source `
        -CFlags @("-x", "c", "-std=c99", "-O2", "-Wall", "-DMD4C_USE_UTF16", "-Ithird_party/md4c/src") `
        -CxxFlags @("-std=gnu++17", "-O2", "-Wall", "-Isrc", "-Ithird_party/md4c/src", "-Ithird_party/pdfium/include") `
        -Sources @("third_party/md4c/src/md4c.c", "tests/unit/input_fuzz_regression_tests.cpp", "src/clrop/json.cpp",
            "src/note/note_model.cpp", "src/note/note_syntax_lexical.cpp", "src/note/note_md4c_adapter.cpp",
            "src/note/note_parser.cpp") `
        -LinkArguments @("third_party/pdfium/lib/pdfium.dll.lib", "-lole32", "-lwindowscodecs") -Output $exe

    $oldPath = $env:PATH
    try {
        $env:PATH = "$(Join-Path $repoRoot 'third_party\pdfium\bin');$compilerDir;$oldPath"
        $startInfo = New-Object System.Diagnostics.ProcessStartInfo
        $startInfo.FileName = $exe
        $startInfo.WorkingDirectory = $repoRoot
        $startInfo.UseShellExecute = $false
        $startInfo.CreateNoWindow = $true
        $process = New-Object System.Diagnostics.Process
        $process.StartInfo = $startInfo
        if (-not $process.Start()) { throw "input fuzz regression process did not start" }
        if (-not $process.WaitForExit(120000)) {
            $process.Kill()
            $process.WaitForExit()
            throw "input fuzz regression test timed out after 120 seconds"
        }
        $exitCode = $process.ExitCode
        if ($exitCode -ne 0) { throw "input fuzz regression test failed (exit=$exitCode)" }
        Write-Host "Input fuzz regression tests passed (CLROP, annotation history, note, PDFium, WIC; 256 deterministic mutations each)." -ForegroundColor Green
    }
    finally {
        $env:PATH = $oldPath
    }
}
finally {
    Pop-Location
}
