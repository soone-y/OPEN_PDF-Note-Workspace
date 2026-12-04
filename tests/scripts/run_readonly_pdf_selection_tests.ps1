[CmdletBinding()]
param([ValidateSet('ja','en')][string]$Locale = 'ja')
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$run = Join-Path $repoRoot ('out/tests/readonly_pdf_selection/' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $run -Force | Out-Null
$exe = Join-Path $run 'readonly_pdf_text_selection_tests.exe'
$fixture = Join-Path $run 'selection.pdf'
$restricted = Join-Path $run 'selection_restricted.pdf'
$compiler = Get-Command g++ -ErrorAction Stop
$generated = Join-Path $repoRoot ('out/generated_locale/' + $Locale)
if (-not (Test-Path -LiteralPath (Join-Path $generated 'locale_catalog.generated.h'))) { throw 'Explicit locale build required first.' }
Push-Location $repoRoot
try {
    . (Join-Path $PSScriptRoot 'test_build_cache.ps1')
    Invoke-TestBuild -Name ('readonly_pdf_selection_' + $Locale) -RepoRoot $repoRoot -Compiler $compiler.Source `
        -CxxFlags @('-std=c++17', '-O1', '-DUNICODE', '-D_UNICODE', '-DCLROP_READ_ONLY_BUILD', '-DMD4C_USE_UTF16',
            "-DPDF_NOTE_LOCALE_EN=$([int]($Locale -eq 'en'))", '-Isrc', '-Ithird_party/pdfium/include', "-I$generated") `
        -Sources @('tests/unit/readonly_pdf_text_selection_tests.cpp', 'src/readonly_viewer/pdf_text_selection.cpp',
            'src/readonly_viewer/annotation_text.cpp', 'src/core/localization.cpp', 'src/theme/built_in_theme.cpp',
            'src/theme/readonly_viewer_theme.cpp', 'src/clrop/json.cpp') `
        -LinkArguments @('-municode', 'third_party/pdfium/lib/pdfium.dll.lib', '-lgdi32', '-luser32', '-lmsimg32', '-lshell32', '-lole32', '-luuid', '-lcomctl32', '-luxtheme') -Output $exe
    $bin = Join-Path $repoRoot $(if ($Locale -eq 'en') { 'out/bin_en' } else { 'out/bin' })
    foreach ($name in @('pdfium.dll','libgcc_s_seh-1.dll','libstdc++-6.dll','libwinpthread-1.dll')) {
        Copy-Item -LiteralPath (Join-Path $bin $name) -Destination (Join-Path $run $name)
    }
    & python -c "import fitz,sys; d=fitz.open(); p=d.new_page(width=595,height=842); p.insert_text((100,110),'ALPHA BETA GAMMA',fontsize=16); p.insert_text((100,150),'SECOND LINE',fontsize=16); p.insert_text((330,110),'OUTSIDE',fontsize=16); p.insert_text((100,190),'\u65e5\u672c\u8a9e\u3067\u9078\u629e',fontname='japan',fontsize=16); uri='https'+ '://example.invalid/reader-target?q=1'; p.insert_link({'kind':fitz.LINK_URI,'from':fitz.Rect(95,90,290,120),'uri':uri}); p.draw_rect(fitz.Rect(330,210,400,260),fill=(0.2,0.4,0.6)); p.insert_link({'kind':fitz.LINK_URI,'from':fitz.Rect(330,210,400,260),'uri':uri}); d.save(sys.argv[1]); d.save(sys.argv[2],encryption=fitz.PDF_ENCRYPT_AES_256,owner_pw='owned-test',user_pw='',permissions=fitz.PDF_PERM_PRINT); d.close()" $fixture $restricted
    if ($LASTEXITCODE -ne 0) { throw 'Selection PDF fixture preparation failed.' }
    $before = (Get-FileHash -LiteralPath $fixture -Algorithm SHA256).Hash
    $restrictedBefore = (Get-FileHash -LiteralPath $restricted -Algorithm SHA256).Hash
    & $exe $fixture $restricted
    if ($LASTEXITCODE -ne 0) { throw 'Reader selection tests failed.' }
    if ((Get-FileHash -LiteralPath $fixture -Algorithm SHA256).Hash -ne $before) { throw 'Reader changed its original PDF fixture.' }
    if ((Get-FileHash -LiteralPath $restricted -Algorithm SHA256).Hash -ne $restrictedBefore) { throw 'Reader changed its restricted PDF fixture.' }
    @{ locale=$Locale; originals_unchanged=$true; pdf_fixtures=2; view_rotations=4; clipboard_api_sink=$true; os_clipboard_tested=$false; foreground_mouse_tested=$false;
        exe_sha256=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash;
        driver_sha256=(Get-FileHash -LiteralPath (Join-Path $repoRoot 'tests/unit/readonly_pdf_text_selection_tests.cpp') -Algorithm SHA256).Hash } |
        ConvertTo-Json | Set-Content -LiteralPath (Join-Path $run 'report.json') -Encoding UTF8
    Write-Host "PASS: locale=$Locale; original unchanged; clipboard API sink; OS clipboard not tested; $run"
} finally { Pop-Location }
