[CmdletBinding()]
param(
    [string]$ArtifactName = "note_parser_tests_alias",
    [switch]$Md4cFatalFaults
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$outDir = Join-Path $repoRoot "out\tests"
if ($ArtifactName -notmatch '^[A-Za-z0-9._-]+$') {
    throw "ArtifactName must be a file-name-safe alias."
}
$exe = Join-Path $outDir "$ArtifactName.exe"
$md4cSource = if ($Md4cFatalFaults) {
    "tests/unit/note_md4c_fault_backend.c"
} else {
    "third_party/md4c/src/md4c.c"
}

$compiler = Get-Command g++ -ErrorAction SilentlyContinue
if (-not $compiler) {
    throw "g++ not found in PATH."
}
$compilerDir = Split-Path -Parent $compiler.Source

New-Item -ItemType Directory -Force -Path $outDir | Out-Null
. (Join-Path $PSScriptRoot "test_build_cache.ps1")

$cFlags = @(
    "-x",
    "c",
    "-std=c99",
    "-O2",
    "-Wall",
    "-DMD4C_USE_UTF16",
    "-Ithird_party/md4c/src"
)

$cxxFlags = @(
    "-O2",
    "-Wall",
    "-std=gnu++17",
    "-Isrc",
    "-Ithird_party/md4c/src",
    "-Ithird_party/pdfium/include",
    "-Ithird_party/microtex/lib",
    "-Ithird_party/microtex/platform/gdi_win"
)

$testSources = @(
    "tests/unit/note_parser_tests.cpp",
    "src/note/note_model.cpp",
    "src/note/note_dirty_graph.cpp",
    "src/note/note_influence.cpp",
    "src/note/note_parser_checkpoint.cpp",
    "src/note/note_source_coordinate_transform.cpp",
    "src/note/note_syntax_snapshot.cpp",
    "src/note/note_syntax_document.cpp",
    "src/note/note_syntax_lexical.cpp",
    "src/note/note_source_line_map.cpp",
    "src/note/note_render_layout_snapshot.cpp",
    "src/note/note_render_source_plan.cpp",
    "src/note/note_render_placement_snapshot.cpp",
    "src/note/note_presentation_owner_plan.cpp",
    "src/note/note_render_final_publication.cpp",
    "src/note/note_render_final_transaction.cpp",
    "src/note/note_render_final_interaction.cpp",
    "src/note/note_render_final_display_run.cpp",
    "src/note/note_render_final_presentation_snapshot.cpp",
    "src/note/note_render_final_presentation_interaction.cpp",
    "src/note/note_render_final_ime_preedit_presentation.cpp",
    "src/note/note_render_final_win32_adapter.cpp",
    "src/note/note_render_final_style.cpp",
    "src/note/note_render_final_gdi_measurement_provider.cpp",
    "src/note/note_render_final_gdi_painter.cpp",
    "src/note/note_line_sequence.cpp",
    "src/note/note_text_piece_sequence.cpp",
    "src/note/note_render_index_request.cpp",
    "src/note/note_history.cpp",
    "src/note/note_layout.cpp",
    "src/note/note_kernel.cpp",
    "src/note/note_pending_edit_transaction.cpp",
    "src/note/note_identity.cpp",
    "src/note/note_identity_store.cpp",
    "src/note/note_persistence.cpp",
    "src/note/note_presentation.cpp",
    "src/note/note_revision_gate.cpp",
    "src/note/note_transaction.cpp",
    "src/note/note_text_core.cpp",
    "src/note/note_text_boundaries.cpp",
    "src/note/note_workspace_index.cpp",
    "src/note/note_workspace_service.cpp",
    "src/note/note_semantic_index.cpp",
    "src/note/note_math.cpp",
    "src/note/note_export.cpp",
    "src/note/note_md4c_adapter.cpp",
    "src/note/note_parser.cpp",
    "src/note/note_markdown_shortcut.cpp",
    "src/note/note_input_assist.cpp",
    "src/math/math_render.cpp",
    "src/math/math_source.cpp",
    "src/note_view/note_math_preview.cpp",
    "src/math/math_box_render.cpp",
    "src/math/math_render_gdi.cpp",
    "src/note/note_math_render_cache.cpp"
)

$linkArguments = @(
    "-lgdi32",
    "-lgdiplus"
)

$microtexSources = (Get-Content -Raw -LiteralPath (Join-Path $repoRoot "scripts/build/build_sources.json") | ConvertFrom-Json).BuildSourceFiles |
    Where-Object { $_ -like 'third_party/microtex/*.cpp' }
$testSources = @($microtexSources) + @($md4cSource) + $testSources

if ($Md4cFatalFaults) {
    $cxxFlags = @("-DNOTE_MD4C_FATAL_FAULT_TEST") + $cxxFlags
}

Push-Location -LiteralPath $repoRoot
try {
    Invoke-TestBuild -Name $ArtifactName -RepoRoot $repoRoot -Compiler $compiler.Source `
        -Sources $testSources -CFlags $cFlags -CxxFlags $cxxFlags -LinkArguments $linkArguments -Output $exe

    . (Join-Path $repoRoot "scripts/build/sync_microtex_assets.ps1")
    Sync-MicrotexAssets -SourceRoot $repoRoot -DestinationRoot $outDir | Out-Null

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
