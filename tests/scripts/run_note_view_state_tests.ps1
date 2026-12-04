[CmdletBinding()]
param()
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$output = Join-Path $repoRoot ('out/tests/note_view_state/' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $output | Out-Null
$testExe = Join-Path $output 'note_view_state_tests.exe'
. (Join-Path $PSScriptRoot 'test_build_cache.ps1')
Invoke-TestBuild -Name 'note_view_state_tests' -RepoRoot $repoRoot -Compiler (Get-Command g++ -ErrorAction Stop).Source `
    -Sources @('tests/unit/note_view_state_tests.cpp', 'src/note_view/note_view_state.cpp',
        'src/note_view/note_view_undo_state.cpp', 'src/note_view/note_edit_boundary.cpp',
        'src/note/note_identity.cpp', 'src/note/note_text_piece_sequence.cpp') `
    -CxxFlags @('-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror', '-Isrc') `
    -LinkArguments @('-static-libgcc', '-static-libstdc++') -Output $testExe
$resultLog = Join-Path $output 'result.log'
& $testExe *> $resultLog
$testExit = $LASTEXITCODE
Get-Content -LiteralPath $resultLog
Write-Host "Evidence: $output"
if ($testExit -ne 0) { throw "Note view state tests failed: $testExit" }
