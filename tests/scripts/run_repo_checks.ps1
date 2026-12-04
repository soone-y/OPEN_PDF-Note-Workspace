[CmdletBinding()]
param(
    [string[]]$OnlyStep = @(),
    [switch]$ListSteps,
    [switch]$ContinueOnFailure,
    [switch]$SkipBuild,
    [switch]$SkipReadOnlyViewerBuild,
    [switch]$SkipAtomicWrite,
    [switch]$SkipWorkspaceMemoTests,
    [switch]$SkipSettingsWorkflowTests,
    [switch]$SkipPathSafety,
    [switch]$SkipFaultInjection,
    [switch]$SkipNoteParserTests,
    [switch]$SkipMermaidSubsetParserTests,
    [switch]$SkipClropJsonDirectParseTests,
    [switch]$SkipInputFuzzRegressionTests,
    [switch]$SkipPdfAnnotationExportTests,
    [switch]$SkipClropFileSafetyTests,
    [switch]$SkipDocxSpaceProtectionTests,
    [switch]$SkipTextEncodingTests,
    [switch]$SkipTextIntegrityGate,
    [switch]$SkipRuntimeDependencyTests,
    [switch]$SkipDependencySecurityGate,
    [switch]$SkipThemeSwitchingTests,
    [switch]$SkipWorkspaceConfigTests,
    [switch]$SkipWorkspaceConfigRecoveryTests,
    [switch]$SkipWorkspaceConfigUnknownFieldTests,
    [switch]$SkipAppLogContractTests,
    [switch]$SkipUiAutomation,
    [switch]$SkipPythonToolTests,
    [switch]$SkipScriptResistanceTests,
    [switch]$SkipSiteValidation,
    [switch]$SkipCodebaseValidation,
    [switch]$SkipScriptAndTextGate,
    [switch]$SkipSafetyScan,
    [switch]$SkipLibreOfficeRuntimeGate,
    [switch]$SkipBinaryArtifactScan,
    [switch]$IncludeMemoryDiagnostics,
    [switch]$IncludeCodeStructureTests,
    [switch]$IncludeOfficeConversionTests,
    [string]$OfficeSoffice = "",
    [string]$OfficeUpstreamSourceDir = $env:LO_TEST_SOURCE_DIR,
    [string]$OfficeBaselineSoffice = "",
    [string]$OfficeUpstreamGroup = "",
    [string]$OfficeUpstreamSample = "",
    [switch]$OfficeReductionAcceptance,
    [Nullable[int]]$OfficeFixedTime = $null,
    [switch]$KeepOfficeConversionOutputs,
    [switch]$Rebuild,
    [switch]$Release,
    [switch]$VerboseOutput,
    [int]$FailureTailLines = 80,
    [string]$LogDir = "",
    # CI only: heavy Python tool tests proven unaffected, and where per-test results go.
    [string]$PythonToolTestSkipFile = "",
    [string]$PythonToolTestResultsDir = "",
    # Concurrent worker processes for the checks listed in $parallelSafeSteps.
    # 0 selects a value from the processor count; 1 runs every check in order.
    [ValidateRange(0, 64)]
    [int]$MaxParallel = 0,
    # Internal: run one planned step in a worker process and write its result.
    [string]$WorkerStep = "",
    [string]$WorkerResultPath = ""
)

# The literal Invoke-Step names are the runner's catalog; Office has three
# mutually exclusive names determined by its comparison options.
$stepSource = [System.IO.File]::ReadAllText($PSCommandPath)
$knownSteps = @([regex]::Matches($stepSource, '(?m)^\s*Invoke-Step -Name "([^"]+)" -Action') | ForEach-Object { $_.Groups[1].Value } | Where-Object { $_ -notmatch '\$' })
$knownSteps += @("Upstream Office Conversion Only", "Upstream Office PDF Regression Comparison", "Office Reduction Full Corpus Acceptance")
# Python Tool Tests runs one step per group; tests/config/python_tool_test_groups.json
# is the catalog. "core" holds every class the manifest does not assign.
$pythonToolGroupManifest = Join-Path $PSScriptRoot "..\config\python_tool_test_groups.json"
$pythonToolGroups = @("core") + @((Get-Content -Raw -Encoding UTF8 -LiteralPath $pythonToolGroupManifest |
    ConvertFrom-Json).groups.PSObject.Properties.Name)
$knownSteps += @($pythonToolGroups | ForEach-Object { "Python Tool Tests ($_)" })
if ($ListSteps) {
    $knownSteps | ForEach-Object { Write-Output $_ }
    return
}
foreach ($step in $OnlyStep) {
    if ($step -notin $knownSteps) { throw "Unknown step: $step. Use -ListSteps for available names." }
}
if (@($OnlyStep | Select-Object -Unique).Count -ne $OnlyStep.Count) { throw "Duplicate step in -OnlyStep." }
$script:Interrupted = $false
$script:PlanningSteps = $true
$script:PlannedSteps = [System.Collections.Generic.List[object]]::new()
$script:StepResults = [ordered]@{}
$script:RunError = ""
$script:RepoCheckBoundParameters = @{}
foreach ($entry in $PSBoundParameters.GetEnumerator()) { $script:RepoCheckBoundParameters[$entry.Key] = $entry.Value }
$script:RequestedSkipOptions = @($PSBoundParameters.Keys | Where-Object {
    $_ -like 'Skip*' -and [bool]$PSBoundParameters[$_]
})

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

if ($null -ne $OfficeFixedTime) {
    if ([string]::IsNullOrWhiteSpace($OfficeUpstreamSourceDir) -or [string]::IsNullOrWhiteSpace($OfficeBaselineSoffice)) {
        throw "Office fixed-time comparison requires an upstream source and preserved baseline runtime."
    }
    $IncludeOfficeConversionTests = $true
}

if ($OfficeReductionAcceptance) {
    if ([string]::IsNullOrWhiteSpace($OfficeUpstreamSourceDir) -or [string]::IsNullOrWhiteSpace($OfficeBaselineSoffice)) {
        throw "Office reduction acceptance requires an upstream source and preserved baseline runtime."
    }
    if (-not [string]::IsNullOrWhiteSpace($OfficeUpstreamGroup) -or -not [string]::IsNullOrWhiteSpace($OfficeUpstreamSample)) {
        throw "Office reduction acceptance cannot use subset selectors."
    }
    $IncludeOfficeConversionTests = $true
}

$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$buildScript = Join-Path $repoRoot "build.ps1"
$releaseScript = Join-Path $repoRoot "release.ps1"
$workspaceBuildScript = Join-Path $repoRoot "scripts\build\build_workspace.ps1"
$atomicWriteScript = Join-Path $PSScriptRoot "run_atomic_write_tests.ps1"
$workspaceMemoTestScript = Join-Path $PSScriptRoot "run_workspace_memo_tests.ps1"
$settingsWorkflowTestScript = Join-Path $PSScriptRoot "run_settings_workflow_tests.ps1"
$pathSafetyScript = Join-Path $PSScriptRoot "run_path_safety_tests.ps1"
$faultInjectionScript = Join-Path $PSScriptRoot "run_fault_injection_tests.ps1"
$noteParserScript = Join-Path $PSScriptRoot "run_note_parser_tests.ps1"
$mermaidSubsetParserScript = Join-Path $PSScriptRoot "run_mermaid_subset_parser_tests.ps1"
$clropJsonDirectParseScript = Join-Path $PSScriptRoot "run_clrop_json_direct_parse_tests.ps1"
$inputFuzzRegressionScript = Join-Path $PSScriptRoot "run_input_fuzz_regression_tests.ps1"
$pdfAnnotationExportScript = Join-Path $PSScriptRoot "run_pdf_annotation_export_tests.ps1"
$clropFileSafetyScript = Join-Path $PSScriptRoot "run_clrop_file_safety_tests.ps1"
$docxSpaceProtectionScript = Join-Path $PSScriptRoot "run_docx_space_protection_tests.ps1"
$textEncodingScript = Join-Path $PSScriptRoot "run_text_encoding_tests.ps1"
$textIntegrityGateScript = Join-Path $repoRoot "tools\release_checks\text_integrity_gate.py"
$runtimeDependencyScript = Join-Path $PSScriptRoot "run_runtime_dependency_tests.ps1"
$dependencySecurityGateScript = Join-Path $repoRoot "tools\release_checks\dependency_security_gate.py"
$themeSwitchingScript = Join-Path $PSScriptRoot "run_theme_switching_tests.ps1"
$workspaceConfigTestScript = Join-Path $PSScriptRoot "run_workspace_config_tests.ps1"
$workspaceConfigRecoveryTestScript = Join-Path $PSScriptRoot "run_workspace_config_recovery_tests.ps1"
$workspaceConfigUnknownFieldTestScript = Join-Path $PSScriptRoot "run_workspace_config_unknown_field_tests.ps1"
$appLogContractTestScript = Join-Path $PSScriptRoot "run_app_log_contract_tests.ps1"
$publishVersionHistoryTestScript = Join-Path $PSScriptRoot "run_publish_version_history_tests.ps1"
$officeConversionFixtureScript = Join-Path $PSScriptRoot "run_office_conversion_fixture_tests.ps1"
$officeUpstreamConversionScript = Join-Path $PSScriptRoot "run_office_upstream_conversion_tests.ps1"
$uiAutomationScript = Join-Path $PSScriptRoot "run_ui_automation_fault_tests.ps1"
$memoryDiagnosticsScript = Join-Path $PSScriptRoot "run_memory_diagnostics.ps1"
$pythonToolGroupRunner = Join-Path $repoRoot "tests\python\run_python_tool_groups.py"
$codeStructureTestScript = Join-Path $PSScriptRoot "run_code_structure_tests.ps1"
$cloudflareSiteValidationScript = Join-Path $repoRoot "site\cloudflare\scripts\validate_introduction_site.py"
$githubSiteBuildScript = Join-Path $repoRoot "site\github\scripts\build_public_site.py"
$githubSiteValidationScript = Join-Path $repoRoot "site\github\scripts\validate_public_site.py"
$codebaseValidationScript = Join-Path $repoRoot "tests\python\validate_codebase.py"
$scriptAndTextGateScript = Join-Path $repoRoot "tools\release_checks\repo_hygiene_gate.py"
$safetyScanIgnoreFile = Join-Path $repoRoot "tests\config\safety_scan_ignore_globs.txt"
$binaryScanScript = Join-Path $repoRoot "tools\release_checks\binary_scan.py"
$libreOfficeRuntimeGateScript = Join-Path $repoRoot "tools\release_checks\libreoffice_runtime_gate.py"
$binaryOutputDir = Join-Path $repoRoot "out/bin"
$liteBinaryOutputDir = Join-Path $repoRoot "out/bin_lite"
$repoVersionPath = Join-Path $repoRoot "REPO_VERSION.txt"
$appBuildInfoManifestPath = Join-Path $binaryOutputDir "pdf_note_workspace.exe.buildinfo.txt"
$liteAppBuildInfoManifestPath = Join-Path $liteBinaryOutputDir "pdf_note_workspace.exe.buildinfo.txt"
$readOnlyViewerBuildInfoManifestPath = Join-Path $binaryOutputDir "readonly_viewer.exe.buildinfo.txt"
$libreOfficeCustomRuntimeDir = Join-Path $repoRoot "third_party/libreoffice/custom_runtime/instdir"
$powershellExe = (Get-Command powershell -ErrorAction SilentlyContinue).Source
$pythonExe = (Get-Command python -ErrorAction SilentlyContinue).Source
$repoCheckLogRoot = $LogDir
if ([string]::IsNullOrWhiteSpace($repoCheckLogRoot)) {
    $stamp = (Get-Date -Format "yyyyMMdd_HHmmss") + "_" + [guid]::NewGuid().ToString("N")
    $repoCheckLogRoot = Join-Path $repoRoot "out/logs/repo_checks/$stamp"
}
elseif (-not [System.IO.Path]::IsPathRooted($repoCheckLogRoot)) {
    # Steps run inside the repository root; check workers need the same path.
    $repoCheckLogRoot = Join-Path $repoRoot $repoCheckLogRoot
}
$script:CurrentStepLogPath = ""
$script:CurrentStepName = ""

function Get-SafeLogFileName {
    param([Parameter(Mandatory)][string]$Name)
    $safe = $Name.ToLowerInvariant() -replace '[^a-z0-9]+', '_'
    $safe = $safe.Trim('_')
    if ([string]::IsNullOrWhiteSpace($safe)) {
        $safe = "step"
    }
    return "$safe.log"
}

function Append-StepLog {
    param([AllowNull()]$Line)
    if ([string]::IsNullOrWhiteSpace($script:CurrentStepLogPath)) {
        return
    }
    $text = if ($null -eq $Line) { "" } else { [string]$Line }
    Add-Content -LiteralPath $script:CurrentStepLogPath -Value $text -Encoding UTF8
}

function Write-StepLogHeader {
    param([Parameter(Mandatory)][string]$Name)
    Append-StepLog ("== {0} ==" -f $Name)
    Append-StepLog ("started: {0}" -f (Get-Date).ToString("o"))
    Append-StepLog ("cwd: {0}" -f (Get-Location).Path)
    Append-StepLog ""
}

function Write-StepLogFooter {
    param(
        [Parameter(Mandatory)][string]$Status,
        [Parameter(Mandatory)][TimeSpan]$Elapsed
    )
    Append-StepLog ""
    Append-StepLog ("status: {0}" -f $Status)
    Append-StepLog ("elapsed_sec: {0}" -f $Elapsed.TotalSeconds.ToString("F3", [System.Globalization.CultureInfo]::InvariantCulture))
    Append-StepLog ("finished: {0}" -f (Get-Date).ToString("o"))
}

function Write-FailureTail {
    param([Parameter(Mandatory)][string]$Path)
    if (-not (Test-Path -LiteralPath $Path)) {
        return
    }
    $tailCount = [Math]::Max(1, $FailureTailLines)
    Write-Host ("---- failure log tail ({0} lines): {1}" -f $tailCount, $Path) -ForegroundColor Yellow
    Get-Content -LiteralPath $Path -Tail $tailCount | ForEach-Object { Write-Host $_ }
    Write-Host "---- end failure log tail" -ForegroundColor Yellow
}

function Invoke-LoggedCommand {
    param(
        [Parameter(Mandatory)][string]$FilePath,
        [string[]]$Arguments = @(),
        [string]$FailureMessage = "command failed"
    )

    Append-StepLog ("> {0} {1}" -f $FilePath, ($Arguments -join " "))
    $savedErrorActionPreference = $ErrorActionPreference
    $restoreNativeCommandErrorPreference = $false
    $previousNativeCommandErrorPreference = $false
    if (Get-Variable -Name PSNativeCommandUseErrorActionPreference -ErrorAction SilentlyContinue) {
        $restoreNativeCommandErrorPreference = $true
        $previousNativeCommandErrorPreference = $PSNativeCommandUseErrorActionPreference
        $PSNativeCommandUseErrorActionPreference = $false
    }
    $exitCode = 0
    try {
        $ErrorActionPreference = "Continue"
        & $FilePath @Arguments 2>&1 |
            ForEach-Object {
                if ($VerboseOutput) {
                    Write-Host $_
                }
                $_
            } |
            Out-File -LiteralPath $script:CurrentStepLogPath -Append -Encoding UTF8 -Width 4096
        $exitCode = if ($null -ne $LASTEXITCODE) { [int]$LASTEXITCODE } else { 0 }
    }
    finally {
        $ErrorActionPreference = $savedErrorActionPreference
        if ($restoreNativeCommandErrorPreference) {
            $PSNativeCommandUseErrorActionPreference = $previousNativeCommandErrorPreference
        }
    }
    if ($exitCode -eq 130) {
        $script:Interrupted = $true
        throw [OperationCanceledException]::new("Checks interrupted from the notice.")
    }
    if ($exitCode -ne 0) {
        throw ("{0}: {1} (exit={2})" -f $FailureMessage, $FilePath, $exitCode)
    }
}

function Invoke-Step {
    param(
        [Parameter(Mandatory)][string]$Name,
        [Parameter(Mandatory)][scriptblock]$Action
    )

    if ($OnlyStep.Count -gt 0 -and $Name -notin $OnlyStep) { return }
    if ($script:PlanningSteps -and $script:StepResults.Contains($Name)) {
        throw "Duplicate planned check: $Name"
    }
    if (-not $script:StepResults.Contains($Name)) {
        $script:StepResults[$Name] = [pscustomobject]@{
            name = $Name; status = 'PENDING'; error = ''; elapsed_seconds = 0.0; log = ''
        }
    }
    if ($script:PlanningSteps) {
        $script:PlannedSteps.Add([pscustomobject]@{ Name = $Name; Action = $Action })
        return
    }
    $record = $script:StepResults[$Name]
    New-Item -ItemType Directory -Force -Path $repoCheckLogRoot | Out-Null
    $script:CurrentStepName = $Name
    $script:CurrentStepLogPath = Join-Path $repoCheckLogRoot (Get-SafeLogFileName $Name)
    $record.log = $script:CurrentStepLogPath
    if (Test-Path -LiteralPath $script:CurrentStepLogPath) {
        Remove-Item -LiteralPath $script:CurrentStepLogPath -Force
    }
    New-Item -ItemType File -Force -Path $script:CurrentStepLogPath | Out-Null
    Write-StepLogHeader -Name $Name
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    Write-Host ""
    Write-Host ("== {0} ==" -f $Name) -ForegroundColor Cyan
    Write-Host ("log: {0}" -f $script:CurrentStepLogPath) -ForegroundColor DarkCyan
    try {
        # Step actions have a void/throw contract. PowerShell's success output
        # is not an exit status; false, 0, or other returned values cannot
        # establish that a check completed. Diagnostics use Write-Host/logs.
        $actionOutput = @(& $Action)
        if ($actionOutput.Count -ne 0) {
            throw "Check action returned unexpected output: $Name. Use throw for failure and Write-Host or step logs for diagnostics."
        }
        $sw.Stop()
        $record.status = 'PASS'
        $record.elapsed_seconds = $sw.Elapsed.TotalSeconds
        Write-StepLogFooter -Status "PASS" -Elapsed $sw.Elapsed
        Write-Host ("[PASS] {0} ({1}s)" -f $Name, [Math]::Round($sw.Elapsed.TotalSeconds, 1)) -ForegroundColor Green
    }
    catch {
        $sw.Stop()
        $record.status = 'FAIL'
        $record.error = $_.Exception.Message
        $record.elapsed_seconds = $sw.Elapsed.TotalSeconds
        Append-StepLog ("error: {0}" -f $_.Exception.Message)
        Write-StepLogFooter -Status "FAIL" -Elapsed $sw.Elapsed
        Write-Host ("[FAIL] {0} ({1}s)" -f $Name, [Math]::Round($sw.Elapsed.TotalSeconds, 1)) -ForegroundColor Red
        Write-Host ("detail log: {0}" -f $script:CurrentStepLogPath) -ForegroundColor Yellow
        Write-FailureTail -Path $script:CurrentStepLogPath
        throw
    }
    finally {
        $script:CurrentStepLogPath = ""
        $script:CurrentStepName = ""
    }
}

function Write-RepoCheckSummary {
    foreach ($name in $OnlyStep) {
        if (-not $script:StepResults.Contains($name)) {
            $script:StepResults[$name] = [pscustomobject]@{
                name = $name; status = 'NOT_RUN'; error = 'Disabled by Skip/Include/Office options.'
                elapsed_seconds = 0.0; log = ''
            }
        }
    }
    foreach ($record in $script:StepResults.Values) {
        if ($record.status -eq 'PENDING') {
            $record.status = 'NOT_RUN'
            $record.error = 'Execution stopped before this step. ' + $script:RunError
        }
    }
    $rows = @($script:StepResults.Values)
    $counts = [ordered]@{
        selected = $rows.Count
        pass = @($rows | Where-Object status -eq 'PASS').Count
        fail = @($rows | Where-Object status -eq 'FAIL').Count
        not_run = @($rows | Where-Object status -eq 'NOT_RUN').Count
    }
    $passed = $rows.Count -gt 0 -and $counts.fail -eq 0 -and $counts.not_run -eq 0 -and
        [string]::IsNullOrWhiteSpace($script:RunError)
    $summary = [ordered]@{
        format = 'repo-check-summary-v1'; finished_at = (Get-Date).ToString('o')
        status = $(if ($passed) { 'PASS' } else { 'FAIL' })
        continue_on_failure = [bool]$ContinueOnFailure
        partial_run = $OnlyStep.Count -gt 0 -or $script:RequestedSkipOptions.Count -gt 0
        skip_options = $script:RequestedSkipOptions
        build_failed = $script:StepResults.Contains('Build') -and $script:StepResults['Build'].status -eq 'FAIL'
        counts = $counts; run_error = $script:RunError; steps = $rows
        excluded_by_selection_or_options = @($knownSteps | Where-Object { -not $script:StepResults.Contains($_) })
    }
    Write-Host ""
    foreach ($record in $rows) {
        Write-Host ("[{0}] {1}{2}" -f $record.status, $record.name,
            $(if ($record.error) { ': ' + $record.error } else { '' }))
    }
    Write-Host ("Selected={0}; PASS={1}; FAIL={2}; NOT_RUN={3}" -f $counts.selected, $counts.pass, $counts.fail, $counts.not_run)
    if ($summary.build_failed) {
        Write-Host 'Build failed; checks using existing artifacts are diagnostic and cannot validate this build.'
    }
    New-Item -ItemType Directory -Force -Path $repoCheckLogRoot | Out-Null
    $summaryPath = Join-Path $repoCheckLogRoot 'summary.json'
    $summary | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $summaryPath -Encoding UTF8
    Write-Host ("Repository check summary: {0}" -f $summaryPath)
    if (-not $passed) {
        if ($script:repoCheckExitCode -ne 130) { $script:repoCheckExitCode = 1 }
    }
    elseif ($summary.partial_run) {
        Write-Host 'Selected steps passed; this is a partial run.' -ForegroundColor Green
    } else {
        Write-Host 'All selected checks passed.' -ForegroundColor Green
    }
}

function Assert-ScriptExists {
    param([Parameter(Mandatory)][string]$Path)
    if (-not (Test-Path -LiteralPath $Path)) {
        throw "Missing required script: $Path"
    }
}

function Assert-BuildInfoManifest {
    param(
        [Parameter(Mandatory)][string]$Path,
        [Parameter(Mandatory)][string]$ExeName,
        [Parameter(Mandatory)][string]$ExpectedVersion,
        [string]$ExpectedEdition = ""
    )

    if (-not (Test-Path -LiteralPath $Path)) {
        throw "Build info manifest not found: $Path"
    }

    $text = Get-Content -LiteralPath $Path -Raw
    if ($text -notmatch "(?m)^format`tpdf-note-build-info-v1`r?$") {
        throw "Build info manifest is missing the expected format line: $Path"
    }
    $escapedVersion = [regex]::Escape($ExpectedVersion)
    if ($text -notmatch ("(?m)^version`t{0}`r?$" -f $escapedVersion)) {
        throw "Build info manifest version does not match REPO_VERSION.txt ('$ExpectedVersion'): $Path"
    }
    if ($text -notmatch "(?m)^build_timestamp`t.+`r?$") {
        throw "Build info manifest is missing the build timestamp line: $Path"
    }
    if (-not [string]::IsNullOrWhiteSpace($ExpectedEdition)) {
        $escapedEdition = [regex]::Escape($ExpectedEdition)
        if ($text -notmatch ("(?m)^edition`t{0}`r?$" -f $escapedEdition)) {
            throw "Build info manifest edition does not match '$ExpectedEdition': $Path"
        }
    }

    $manifestDir = Split-Path -Parent $Path
    $artifactRecords = [regex]::Matches($text, "(?m)^artifact`t([^`t`r`n]+)`t([0-9a-fA-F]{64})`r?$")
    if ($artifactRecords.Count -eq 0) {
        throw "Build info manifest contains no artifact SHA-256 entries: $Path"
    }
    $foundExpectedExe = $false
    foreach ($record in $artifactRecords) {
        $artifactName = $record.Groups[1].Value
        $expectedHash = $record.Groups[2].Value.ToLowerInvariant()
        $mathResources = @('resources/math/xits/XITSMath-Regular.clm2',
            'licenses/microtex/LICENSE.txt', 'licenses/xits/OFL.txt',
            'licenses/xits/FONTLOG.txt', 'licenses/xits/README.txt')
        if (([IO.Path]::GetFileName($artifactName) -ne $artifactName -and $artifactName -cnotin $mathResources) -or
            $artifactName -eq "." -or $artifactName -eq "..") {
            throw "Build info manifest contains an unsafe artifact name '$artifactName': $Path"
        }
        $artifactPath = Join-Path $manifestDir $artifactName
        if (-not (Test-Path -LiteralPath $artifactPath -PathType Leaf)) {
            throw "Build info manifest artifact is missing: $artifactPath"
        }
        $actualHash = (Get-FileHash -LiteralPath $artifactPath -Algorithm SHA256).Hash.ToLowerInvariant()
        if ($actualHash -ne $expectedHash) {
            throw "Build info manifest SHA-256 mismatch for '$artifactName': $Path"
        }
        if ($artifactName -eq $ExeName) {
            $foundExpectedExe = $true
        }
    }
    if (-not $foundExpectedExe) {
        throw "Build info manifest does not contain an artifact entry for ${ExeName}: $Path"
    }
}

function Get-RepoVersionForVerification {
    if (-not (Test-Path -LiteralPath $repoVersionPath)) {
        throw "Repo version file not found: $repoVersionPath"
    }
    $version = (Get-Content -LiteralPath $repoVersionPath -Raw).Trim()
    if ([string]::IsNullOrWhiteSpace($version)) {
        throw "Repo version file is empty: $repoVersionPath"
    }
    return $version
}

function Invoke-ChildPowerShellScript {
    param(
        [Parameter(Mandatory)][string]$ScriptPath,
        [string[]]$Arguments = @()
    )

    Assert-ScriptExists -Path $ScriptPath
    if ([string]::IsNullOrWhiteSpace($powershellExe)) {
        throw "powershell.exe not found in PATH."
    }

    $cmdArgs = @(
        "-NoProfile",
        "-ExecutionPolicy", "Bypass",
        "-File", $ScriptPath
    ) + $Arguments

    Invoke-LoggedCommand -FilePath $powershellExe -Arguments $cmdArgs -FailureMessage "script failed"
}

function Invoke-PythonScript {
    param(
        [Parameter(Mandatory)][string]$ScriptPath,
        [string[]]$Arguments = @()
    )

    Assert-ScriptExists -Path $ScriptPath
    if ([string]::IsNullOrWhiteSpace($pythonExe)) {
        throw "python.exe not found in PATH."
    }

    Invoke-LoggedCommand -FilePath $pythonExe -Arguments (@($ScriptPath) + $Arguments) -FailureMessage "python script failed"
}

function Invoke-PythonUnittestFile {
    param([Parameter(Mandatory)][string]$TestFile)

    Assert-ScriptExists -Path $TestFile
    if ([string]::IsNullOrWhiteSpace($pythonExe)) {
        throw "python.exe not found in PATH."
    }

    Invoke-LoggedCommand -FilePath $pythonExe -Arguments @("-m", "unittest", $TestFile) -FailureMessage "python unittest failed"
}

function Invoke-RipgrepScan {
    param(
        [Parameter(Mandatory)][string]$Label,
        [Parameter(Mandatory)][string]$Pattern,
        [string[]]$AllowLinePatterns = @(),
        [switch]$Multiline,
        [string[]]$IncludeGlobs = @(
            "*.c", "*.cc", "*.cpp", "*.cxx", "*.c++",
            "*.h", "*.hh", "*.hpp", "*.hxx", "*.ipp", "*.inl",
            "*.inc", "*.cppinc", "*.ps1"
        )
    )

    $args = @(
        "-n",
        "-S"
    )
    if ($Multiline) { $args += "--multiline" }
    foreach ($glob in $IncludeGlobs) {
        $args += @("--glob", $glob)
    }
    $ignoreGlobs = @()
    if (Test-Path -LiteralPath $safetyScanIgnoreFile) {
        $ignoreGlobs = Get-Content -LiteralPath $safetyScanIgnoreFile |
            ForEach-Object { $_.Trim() } |
            Where-Object { $_ -and -not $_.StartsWith("#") }
    }
    foreach ($glob in $ignoreGlobs) {
        $args += @("--glob", "!$glob")
    }
    $args += @($Pattern, ".")

    $hits = @(& rg @args 2>&1)
    $exitCode = $LASTEXITCODE

    switch ($exitCode) {
        0 {
            $violations = @()
            foreach ($hit in $hits) {
                $allowed = $false
                foreach ($allowPattern in $AllowLinePatterns) {
                    if ($hit -match $allowPattern) {
                        $allowed = $true
                        break
                    }
                }
                if (-not $allowed) {
                    $violations += $hit
                }
            }
            if ($violations.Count -eq 0) {
                Write-Host ("[OK] {0} ({1} allowed hits)" -f $Label, $hits.Count) -ForegroundColor Green
                Append-StepLog ("[OK] {0} ({1} allowed hits)" -f $Label, $hits.Count)
                $hits | ForEach-Object { Append-StepLog ("allowed: {0}" -f $_) }
                return
            }
            Write-Host ("[NG] {0}" -f $Label) -ForegroundColor Red
            Append-StepLog ("[NG] {0}" -f $Label)
            $violations | ForEach-Object { Write-Host $_ }
            $violations | ForEach-Object { Append-StepLog $_ }
            if ($AllowLinePatterns.Count -gt 0 -and $violations.Count -lt $hits.Count) {
                Append-StepLog ("allowed_hits: {0}" -f ($hits.Count - $violations.Count))
            }
            throw ("Safety scan failed: {0}" -f $Label)
        }
        1 {
            Write-Host ("[OK] {0}" -f $Label) -ForegroundColor Green
            Append-StepLog ("[OK] {0}" -f $Label)
        }
        default {
            Append-StepLog ("ripgrep failed during '{0}' (exit={1})" -f $Label, $exitCode)
            $hits | ForEach-Object { Append-StepLog $_ }
            throw ("ripgrep failed during '{0}' (exit={1})`n{2}" -f $Label, $exitCode, ($hits -join [Environment]::NewLine))
        }
    }
}

function Assert-FileOutputSystemDialogPolicy {
    $relativePath = "src\file_output\file_output.cpp"
    $path = Join-Path $repoRoot $relativePath
    if (-not (Test-Path -LiteralPath $path)) {
        throw "Missing source file for system save dialog policy: $relativePath"
    }

    $source = Get-Content -LiteralPath $path -Raw -Encoding UTF8
    $picker = $source.IndexOf("PickSavePathWithSystemDialog")
    $choice = $source.IndexOf("const SavePathPromptSelection choice = PromptSavePath")
    if ($choice -lt 0) {
        throw "System save dialog policy violation: the save-path selection result is missing."
    }
    # PromptSavePath returns OpenSystemDialog only for the user's standard-dialog
    # setting or the explicit handoff button; both paths keep caller validation.
    $explicitBranch = $source.IndexOf("if (choice.action == SavePathPromptResult::OpenSystemDialog)", $choice)
    if ($explicitBranch -lt 0) {
        throw "System save dialog policy violation: the explicit standard-dialog branch is missing."
    }
    $pickerCall = $source.IndexOf("return PickSavePathWithSystemDialog", $explicitBranch)
    if ($picker -lt 0 -or $choice -lt 0 -or $explicitBranch -lt $choice -or $pickerCall -lt $explicitBranch) {
        throw "System save dialog policy violation: file_output must reach PickSavePathWithSystemDialog only after the explicit OpenSystemDialog choice."
    }

    Write-Host "[OK] System save dialog explicit-choice policy" -ForegroundColor Green
    Append-StepLog "[OK] System save dialog explicit-choice policy"
}

function Invoke-SafetyScans {
    if (-not (Test-Path -LiteralPath $safetyScanIgnoreFile -PathType Leaf)) {
        throw "Missing required safety scan policy: $safetyScanIgnoreFile"
    }
    if (-not (Get-Command rg -ErrorAction SilentlyContinue)) {
        throw "rg not found in PATH."
    }

    $schemaUrlAllowList = @(
        'https?://openoffice\.org/',
        'https?://www\.w3\.org/',
        'https?://schemas\.openxmlformats\.org/',
        'https?://purl\.org/',
        '\\scripts\\release\\pack_release\.ps1:\d+:.*https://soone-y\.github\.io/OPEN_PDF-Note-Workspace/STATISTICS\.html',
        '\\third_party\\zlib\\include\\zlib\.h:\d+:.*https://datatracker\.ietf\.org/doc/html/rfc1950\b',
        # MicroTeX upstream documentation comments only (/** */ or //). Code-line URLs
        # still fail, and the other safety scans keep covering MicroTeX sources.
        '^\.[\\/]third_party[\\/]microtex[\\/][^:]+:\d+:\s*(?:\*|//).*https://',
        # MD4C test input only: callbacks consume parser data and never open links.
        # Match the complete fixture line; other URLs/APIs in this file still fail.
        '^\.[\\/]tests[\\/]unit[\\/]md4c_allocation_failure_tests\.c:\d+:\s*"https://example\.invalid/ test@example\.invalid\\n"\),\s*$',
        '\\publish\.ps1:\d+:.*https://github\.com/\$Repository/commit/\$commitHash'
    )

    # AGENTS.md permits OS standard file dialogs only for explicit user file operations.
    # Keep this allow-list narrow so accidental shell dialog additions still fail the scan.
    $shellFileDialogAllowList = @(
        # Reviewed recovery actions: explicit PDF selection / save-as only.
        # Keep the complete call lines fixed; additional calls still fail.
        '^\.[\\/]src[\\/]recovery[\\/]stage_recovery_window\.cpp:\d+:\s*if \(!GetOpenFileNameW\(&dialog\)\)\s*$',
        '^\.[\\/]src[\\/]recovery[\\/]stage_recovery_window\.cpp:\d+:\s*if \(GetSaveFileNameW\(&dialog\)\)\s*$',
        # Standalone recovery tool: folder picker only when the user starts
        # `--recovery` without a workspace (the app's handoff passes one).
        '^\.[\\/]src[\\/]recovery[\\/]standalone_recovery\.cpp:\d+:\s*IFileOpenDialog \*dialog = nullptr;\s*$',
        '^\.[\\/]src[\\/]recovery[\\/]standalone_recovery\.cpp:\d+:\s*if \(FAILED\(CoCreateInstance\(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,\s*$',
        '^\.[\\/]tools[\\/]recovery_demo[\\/]demo_ui\.cpp:\d+:\s*if \(!GetOpenFileNameW\(&dialog\)\) \{ if \(CommDlgExtendedError\(\)\) Status\(L"open_failed"\); return; \}\s*$',
        '^\.[\\/]tools[\\/]recovery_demo[\\/]demo_ui\.cpp:\d+:\s*if \(!GetSaveFileNameW\(&dialog\)\) \{ if \(CommDlgExtendedError\(\)\) Status\(L"rescue_failed"\); return; \}\s*$',
        '\\src\\readonly_viewer\\main\.cpp:\d+:.*\b(?:IFileOpenDialog|CLSID_FileOpenDialog)\b',
        '\\src\\readonly_viewer\\pdf_preview_panel\.cpp:\d+:.*\b(?:IFileOpenDialog|CLSID_FileOpenDialog)\b',
        '\\src\\readonly_viewer\\pdf_preview_panel\.cpp:\d+:.*\b(?:IFileSaveDialog|CLSID_FileSaveDialog)\b',
        '\\src\\ui\\lists\\local_path_browser\.cpp:\d+:.*\b(?:IFileOpenDialog|CLSID_FileOpenDialog)\b',
        '\\src\\workspace\\workspace_actions\.cpp:\d+:.*\b(?:IFileSaveDialog|CLSID_FileSaveDialog)\b',
        '\\src\\workspace\\workspace_config_io\.cpp:\d+:.*\b(?:IFileOpenDialog|CLSID_FileOpenDialog|IFileSaveDialog|CLSID_FileSaveDialog)\b',
        '\\src\\file_output\\file_output\.cpp:\d+:.*\b(?:IFileSaveDialog|CLSID_FileSaveDialog)\b'
    )

    $applicationSourceGlobs = @(
        "src/**/*.c", "src/**/*.cc", "src/**/*.cpp", "src/**/*.cxx", "src/**/*.c++",
        "src/**/*.h", "src/**/*.hh", "src/**/*.hpp", "src/**/*.hxx", "src/**/*.ipp",
        "src/**/*.inl", "src/**/*.inc", "src/**/*.cppinc"
    )

    $scanRules = @(
        [pscustomobject]@{
            Label = "Network API scan"
            IncludeGlobs = @(
                "*.c", "*.cc", "*.cpp", "*.cxx", "*.c++",
                "*.h", "*.hh", "*.hpp", "*.hxx", "*.ipp", "*.inl",
                "*.inc", "*.cppinc", "*.ps1"
            )
            Pattern = '\b(?:[Ww]in[Hh]ttp|[Ww]in[Ii]net|[Uu]rlmon|[Ww]eb[Ss]ocket|URLDownloadToFile[A-Z]*|InternetOpen[A-Z]*|InternetConnect[A-Z]*|HttpOpenRequest[A-Z]*|WSAStartup|WSASocket[A-Z]*|curl_(?:easy|multi))\b|\b(?:connect|send|recv|socket)\s*\('
            AllowLinePatterns = @()
        },
        [pscustomobject]@{
            Label = "Network URL literal scan"
            IncludeGlobs = @(
                "*.c", "*.cc", "*.cpp", "*.cxx", "*.c++",
                "*.h", "*.hh", "*.hpp", "*.hxx", "*.ipp", "*.inl",
                "*.inc", "*.cppinc", "*.ps1"
            )
            Pattern = 'https?://'
            AllowLinePatterns = $schemaUrlAllowList
        },
        [pscustomobject]@{
            Label = "Sound API scan"
            IncludeGlobs = @(
                "*.c", "*.cc", "*.cpp", "*.cxx", "*.c++",
                "*.h", "*.hh", "*.hpp", "*.hxx", "*.ipp", "*.inl",
                "*.inc", "*.cppinc", "*.ps1"
            )
            Pattern = '\b(?:PlaySound[A-Z]*|MessageBeep|Beep)\s*\('
            AllowLinePatterns = @()
        },
        [pscustomobject]@{
            Label = "Dialog API scan"
            IncludeGlobs = @(
                "*.c", "*.cc", "*.cpp", "*.cxx", "*.c++",
                "*.h", "*.hh", "*.hpp", "*.hxx", "*.ipp", "*.inl",
                "*.inc", "*.cppinc", "*.ps1"
            )
            Pattern = '\b(?:MessageBox[A-Z]*|DialogBox[A-Z]*|CreateDialog[A-Z]*|TaskDialog|TaskDialogIndirect)\s*\('
            AllowLinePatterns = @()
        },
        [pscustomobject]@{
            Label = "Forbidden Shell File Dialog API scan"
            IncludeGlobs = @(
                "*.c", "*.cc", "*.cpp", "*.cxx", "*.c++",
                "*.h", "*.hh", "*.hpp", "*.hxx", "*.ipp", "*.inl",
                "*.inc", "*.cppinc", "*.ps1"
            )
            Pattern = '\b(?:IFileOpenDialog|CLSID_FileOpenDialog|IFileSaveDialog|CLSID_FileSaveDialog|GetOpenFileName[A-Z]*|GetSaveFileName[A-Z]*|SHBrowseForFolder[A-Z]*)\b'
            AllowLinePatterns = $shellFileDialogAllowList
        },
        [pscustomobject]@{
            Label = "Python network API scan"
            IncludeGlobs = @("*.py")
            Pattern = '^\s*(?:from\s+(?:urllib\.request|urllib3|requests|httpx|aiohttp|http\.client|socket|websocket|webbrowser|ftplib|smtplib|imaplib|poplib|telnetlib|xmlrpc\.client)\s+import\b|from\s+urllib\s+import\s+[^#\r\n]*\brequest\b|import\s+(?:urllib\.request|urllib3|requests|httpx|aiohttp|http\.client|socket|websocket|webbrowser|ftplib|smtplib|imaplib|poplib|telnetlib|xmlrpc\.client)\b|from\s+http\s+import\s+client\b)|\b(?:urllib\.request|urllib3\.|requests\.(?:get|post|put|patch|delete|request)|httpx\.|aiohttp\.|http\.client|socket\.(?:socket|create_connection)|asyncio\.(?:open_connection|start_server)|websocket\.|webbrowser\.|ftplib\.|smtplib\.|imaplib\.|poplib\.|telnetlib\.|xmlrpc\.client)'
            # These tests replace socket creation with a mandatory exception.
            # The complete mock line is allowed, never an actual socket call.
            AllowLinePatterns = @('^\.[\\/]tests[\\/]python[\\/]test_site_validation\.py:\d+:\s*with mock\.patch\("socket\.socket", side_effect=AssertionError\("network forbidden"\)\):\s*$')
        },
        [pscustomobject]@{
            Label = "Unsafe process-launch shortcut scan"
            IncludeGlobs = $applicationSourceGlobs
            Multiline = $true
            Pattern = '\b(?:WinExec|_?wsystem|_?popen|_wpopen|_(?:w?spawn)[a-z]*|CreateProcessAsUser[AW]?|CreateProcessWithLogonW|CreateProcessWithTokenW|ShellExecuteEx[AW]?)\s*\(|\bsystem\s*\('
            AllowLinePatterns = @()
        },
        [pscustomobject]@{
            Label = "Unsafe DLL search-path scan"
            IncludeGlobs = $applicationSourceGlobs
            Multiline = $true
            Pattern = '\b(?:LoadLibrary[AW]?|LoadLibraryEx[AW]?|SetDllDirectory[AW]?|SetDefaultDllDirectories|AddDllDirectory)\s*\('
            AllowLinePatterns = @(
                '^\.[\\/]src[\\/]ui[\\/]theme_presentation\.cpp:\d+:\s*s_uxtheme = LoadLibraryExW\(L"uxtheme\.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32\);\s*$',
                '^\.[\\/]src[\\/]recovery[\\/]stage_recovery_window\.cpp:\d+:\s*LoadLibraryExW\(L"Msftedit\.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32\);\s*$',
                '^\.[\\/]src[\\/]ui[\\/]window_corners\.h:\d+:\s*const HMODULE module = LoadLibraryExW\(L"dwmapi\.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32\);\s*$',
                '^\.[\\/]src[\\/]features[\\/]automation[\\/]main_ui_automation\.cppinc:\d+:\s*HMODULE module = LoadLibraryExW\(L"(?:oleaut32|oleacc)\.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32\);\s*$',
                '^\.[\\/]src[\\/]ui[\\/]core[\\/]main_view_layout\.cppinc:\d+:\s*(?:s_msftedit = LoadLibraryExW\(L"Msftedit\.dll"|s_riched20 = LoadLibraryExW\(L"Riched20\.dll"), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32\);\s*$',
                '^\.[\\/]src[\\/]readonly_viewer[\\/]main\.cpp:\d+:\s*(?:HMODULE dwmapi = LoadLibraryExW\(L"dwmapi\.dll"|g_richEditModule = LoadLibraryExW\(L"Msftedit\.dll"), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32\);\s*$'
            )
        },
        [pscustomobject]@{
            Label = "Autostart and service persistence scan"
            IncludeGlobs = $applicationSourceGlobs
            Multiline = $true
            Pattern = '\b(?:RegCreateKey(?:Ex)?[AW]?|RegSetKeyValue[AW]?|RegSetValue(?:Ex)?[AW]?|SHSetValue[AW]?|CreateService[AW]?|ChangeServiceConfig[AW]?|OpenSCManager[AW]?|StartService[AW]?|SHSetKnownFolderPath[AW]?)\s*\(|(?i:Software\\\\Microsoft\\\\Windows\\\\CurrentVersion\\\\(?:Run|RunOnce))|\b(?:CLSID_TaskScheduler|Schedule\.Service|FOLDERID_(?:Startup|CommonStartup)|CSIDL_(?:STARTUP|COMMON_STARTUP))\b'
            AllowLinePatterns = @()
        },
        [pscustomobject]@{
            Label = "Credential access API scan"
            IncludeGlobs = $applicationSourceGlobs
            Multiline = $true
            Pattern = '\b(?:Cred(?:Read|Write|Enumerate|Delete)[AW]?|Lsa(?:Retrieve|Store)PrivateData|CryptUnprotectData)\s*\('
            AllowLinePatterns = @()
        },
        [pscustomobject]@{
            Label = "Ambient environment API scan"
            IncludeGlobs = $applicationSourceGlobs
            Multiline = $true
            Pattern = '\b(?:(?:Get|Set)Environment(?:Variable|Strings)[AW]?|_?w?getenv(?:_s)?|_w?dupenv_s|_?w?putenv(?:_s)?)\s*\('
            # Existing reads, test controls, and child-environment block preparation are narrowly allowlisted.
            AllowLinePatterns = @(
                '^\.[\\/]src[\\/]ui[\\/]dialogs[\\/]dialogs\.cpp:\d+:\s*const DWORD chars = GetEnvironmentVariableW\(L"USERPROFILE", nullptr, 0\);\s*$',
                '^\.[\\/]src[\\/]ui[\\/]dialogs[\\/]dialogs\.cpp:\d+:\s*const DWORD copied = GetEnvironmentVariableW\(L"USERPROFILE", value\.data\(\), chars\);\s*$',
                '^\.[\\/]src[\\/]core[\\/]fault_injection\.h:\d+:\s*DWORD len = GetEnvironmentVariableW\(name, nullptr, 0\);\s*$',
                '^\.[\\/]src[\\/]core[\\/]fault_injection\.h:\d+:\s*DWORD got = GetEnvironmentVariableW\(name, out->data\(\), len\);\s*$',
                '^\.[\\/]src[\\/]features[\\/]automation[\\/]main_ui_automation\.cppinc:\d+:\s*if \(GetEnvironmentVariableW\(L"PDF_NOTE_SMALL_UIA_CARET_PROBE", enableUia, 2\) != 1 \|\| enableUia\[0\] != L''1''\) \{\s*$',
                '^\.[\\/]src[\\/]features[\\/]automation[\\/]main_ui_automation\.cppinc:\d+:\s*if \(!SetEnvironmentVariableW\(L"PDF_NOTE_SMALL_ENABLE_FAULT_INJECTION", L"1"\)\) return false;\s*$',
                '^\.[\\/]src[\\/]features[\\/]automation[\\/]main_ui_automation\.cppinc:\d+:\s*return SetEnvironmentVariableW\(L"PDF_NOTE_SMALL_THROW_POINT", point \? point : L""\);\s*$',
                '^\.[\\/]src[\\/]features[\\/]automation[\\/]main_ui_automation\.cppinc:\d+:\s*SetEnvironmentVariableW\(L"PDF_NOTE_SMALL_ENABLE_FAULT_INJECTION", nullptr\);\s*$',
                '^\.[\\/]src[\\/]features[\\/]automation[\\/]main_ui_automation\.cppinc:\d+:\s*SetEnvironmentVariableW\(L"PDF_NOTE_SMALL_THROW_POINT", nullptr\);\s*$',
                '^\.[\\/]src[\\/]office[\\/]work_paths\.h:\d+:\s*LPWCH raw = GetEnvironmentStringsW\(\);\s*$',
                '^\.[\\/]src[\\/]recovery[\\/]stage_recovery_process\.cpp:\d+:\s*LPWCH block = GetEnvironmentStringsW\(\);\s*$'
            )
        },
        [pscustomobject]@{
            Label = "Explicit child temp/profile environment mapping scan"
            IncludeGlobs = $applicationSourceGlobs
            Multiline = $true
            # Hex escapes preserve literal quotes when Windows PowerShell calls rg.exe.
            Pattern = '\bvalues\b.*\b(?:TEMP|TMP|APPDATA|LOCALAPPDATA|USERPROFILE|HOME)\b|\[\s*L?\x22(?:TEMP|TMP|APPDATA|LOCALAPPDATA|USERPROFILE|HOME)\x22\s*\]\s*=(?:[^=]|$)|\{L\x22TEMP\x22, L\x22TMP\x22, L\x22APPDATA\x22, L\x22LOCALAPPDATA\x22, L\x22USERPROFILE\x22, L\x22HOME\x22\}'
            AllowLinePatterns = @(
                '^\.[\\/]src[\\/]office[\\/]work_paths\.h:\d+:\s*values\[L"USERPROFILE"\] = local\.wstring\(\);\s*$',
                '^\.[\\/]src[\\/]office[\\/]work_paths\.h:\d+:\s*values\[L"HOME"\] = local\.wstring\(\);\s*$',
                '^\.[\\/]src[\\/]office[\\/]work_paths\.h:\d+:\s*values\[L"APPDATA"\] = \(local / L"appdata"\)\.wstring\(\);\s*$',
                '^\.[\\/]src[\\/]office[\\/]work_paths\.h:\d+:\s*values\[L"LOCALAPPDATA"\] = \(local / L"localappdata"\)\.wstring\(\);\s*$',
                '^\.[\\/]src[\\/]office[\\/]work_paths\.h:\d+:\s*values\[L"TEMP"\] = \(local / L"temp"\)\.wstring\(\);\s*$',
                '^\.[\\/]src[\\/]office[\\/]work_paths\.h:\d+:\s*values\[L"TMP"\] = \(local / L"temp"\)\.wstring\(\);\s*$',
                '^\.[\\/]src[\\/]recovery[\\/]stage_recovery_process\.cpp:\d+:\s*\{L"TEMP", L"TMP", L"APPDATA", L"LOCALAPPDATA", L"USERPROFILE", L"HOME"\}\)\s*$'
            )
        },
        [pscustomobject]@{
            Label = "Implicit OS temp/profile path scan"
            IncludeGlobs = $applicationSourceGlobs
            Multiline = $true
            Pattern = '\b(?:GetTempPath(?:2)?[AW]?|GetTempFileName[AW]?|temp_directory_path)\s*\(|\b(?:FOLDERID_(?:Local|Roaming)AppData|CSIDL_(?:LOCAL_APPDATA|APPDATA))\b'
            AllowLinePatterns = @()
        }
    )

    foreach ($rule in $scanRules) {
        $multiline = $null -ne $rule.PSObject.Properties["Multiline"] -and $rule.Multiline
        Invoke-RipgrepScan `
            -Label $rule.Label `
            -IncludeGlobs $rule.IncludeGlobs `
            -Pattern $rule.Pattern `
            -AllowLinePatterns $rule.AllowLinePatterns `
            -Multiline:$multiline
    }
    Assert-FileOutputSystemDialogPolicy
}

function Invoke-BinaryArtifactScan {
    if (-not (Test-Path -LiteralPath $binaryOutputDir) -or -not (Test-Path -LiteralPath $liteBinaryOutputDir)) {
        # SkipBuild skips compilation, not a selected artifact inspection.
        throw "Missing Full or Lite build output directory for binary artifact scan."
    }
    if ($SkipBuild) {
        Write-Host "[INFO] Build was skipped; scanning existing Full and Lite artifacts only."
    }

    Invoke-PythonScript -ScriptPath $binaryScanScript -Arguments @(
        "--include", "out/bin",
        "--include", "out/bin_lite",
        "--imports-only",
        "--imported-dll", "winhttp.dll",
        "--imported-dll", "wininet.dll",
        "--imported-dll", "urlmon.dll",
        "--imported-dll", "ws2_32.dll",
        "--imported-dll", "wsock32.dll",
        "--imported-dll", "websocket.dll",
        "--fail-on-import",
        "--fail-on-unparseable-pe"
    )
}

function Invoke-LibreOfficeRuntimeGate {
    if (-not (Test-Path -LiteralPath $libreOfficeCustomRuntimeDir)) {
        throw "Missing LibreOffice custom runtime directory: $libreOfficeCustomRuntimeDir"
    }

    Invoke-PythonScript -ScriptPath $libreOfficeRuntimeGateScript -Arguments @(
        "--image", $libreOfficeCustomRuntimeDir
    )
}

# Checks that may run concurrently. Each one neither starts the application,
# a test desktop, LibreOffice, nor the clipboard, writes only its own
# out/tests artifacts, and reads tracked sources or the finished build. Every
# other check (application and desktop tests, the tracked site output writer,
# Build and Version Consistency) keeps its in-process order after them.
$parallelSafeSteps = @(
    "Text Integrity Gate", "Dependency Security Gate", "Codebase Validation",
    "Repository Script and Text Gate", "Safety Scans", "Publish Version History Tests",
    "Atomic Write Tests", "Path Safety Tests", "Fault Injection Tests", "Note Parser Tests",
    "Mermaid Subset Parser Tests", "Clrop JSON Direct Parse Tests", "Input Fuzz Regression Tests",
    "PDF Annotation Export And Interoperability Tests", "Clrop File Safety Tests",
    "DOCX Space Protection Tests", "Text Encoding Tests", "Runtime Dependency Tests",
    "Script Resistance Tests", "LibreOffice Runtime Gate", "Binary Artifact Network Import Scan"
) + @($pythonToolGroups | Where-Object { $_ -ne "isolated_app" } | ForEach-Object { "Python Tool Tests ($_)" })
if ($IncludeOfficeConversionTests -and -not [string]::IsNullOrWhiteSpace($OfficeSoffice)) {
    # With -Soffice the DOCX check also starts LibreOffice.
    $parallelSafeSteps = @($parallelSafeSteps | Where-Object { $_ -ne "DOCX Space Protection Tests" })
}
$serialPrefixSteps = @("Build", "Version Consistency")

function Get-RepoCheckParallelism {
    if ($MaxParallel -gt 0) { return $MaxParallel }
    return [Math]::Max(1, [Math]::Min(6, [int][Math]::Floor([Environment]::ProcessorCount / 2)))
}

function Get-RepoCheckWorkerArguments {
    param([Parameter(Mandatory)][string]$Name, [Parameter(Mandatory)][string]$ResultPath)
    # Forward every option that shapes a step's action; the worker never builds
    # and executes only the named step with the parent's log directory.
    $excluded = @("OnlyStep", "ListSteps", "ContinueOnFailure", "SkipBuild", "LogDir", "Rebuild", "Release",
                  "MaxParallel", "WorkerStep", "WorkerResultPath")
    $arguments = @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", $PSCommandPath)
    foreach ($key in @($script:RepoCheckBoundParameters.Keys | Sort-Object)) {
        if ($key -in $excluded) { continue }
        $value = $script:RepoCheckBoundParameters[$key]
        if ($value -is [System.Management.Automation.SwitchParameter]) {
            if ($value.IsPresent) { $arguments += "-$key" }
        } elseif ($null -ne $value -and -not ($value -is [string] -and [string]::IsNullOrEmpty($value))) {
            if ($value -is [array]) { throw "Array option cannot be forwarded to a check worker: $key" }
            $arguments += @("-$key", [string]$value)
        }
    }
    return $arguments + @("-SkipBuild", "-LogDir", $repoCheckLogRoot, "-WorkerStep", $Name, "-WorkerResultPath", $ResultPath)
}

function ConvertTo-RepoCheckCommandLine {
    param([Parameter(Mandatory)][string[]]$Arguments)
    return (($Arguments | ForEach-Object {
        if ($_ -ne '' -and $_ -notmatch '[\s"]') { $_ }
        else {
            $escaped = [regex]::Replace($_, '(\\*)"', { param($m) ($m.Groups[1].Value * 2) + '\"' })
            '"' + [regex]::Replace($escaped, '(\\+)$', { param($m) $m.Groups[1].Value * 2 }) + '"'
        }
    }) -join ' ')
}

function Complete-RepoCheckWorker {
    param([Parameter(Mandatory)]$Worker)
    $Worker.Process.WaitForExit()
    $record = $script:StepResults[$Worker.Name]
    $result = $null
    if (Test-Path -LiteralPath $Worker.ResultPath -PathType Leaf) {
        try { $result = Get-Content -LiteralPath $Worker.ResultPath -Raw -Encoding UTF8 | ConvertFrom-Json } catch { $result = $null }
    }
    if ($null -ne $result -and $result.status -in @("PASS", "FAIL")) {
        $record.status = [string]$result.status
        $record.error = [string]$result.error
        $record.elapsed_seconds = [double]$result.elapsed_seconds
        $record.log = [string]$result.log
        if ([bool]$result.interrupted) { $script:Interrupted = $true }
    } else {
        $record.status = "FAIL"
        $record.error = "Check worker exited ({0}) without a result. Worker output: {1}" -f $Worker.Process.ExitCode, $Worker.ConsolePath
        $record.elapsed_seconds = $Worker.Stopwatch.Elapsed.TotalSeconds
    }
    if ($Worker.Process.ExitCode -eq 130) { $script:Interrupted = $true }
    if ($record.status -eq "PASS") {
        Write-Host ("[PASS] {0} ({1}s)" -f $Worker.Name, [Math]::Round($record.elapsed_seconds, 1)) -ForegroundColor Green
        return
    }
    Write-Host ("[FAIL] {0} ({1}s): {2}" -f $Worker.Name, [Math]::Round($record.elapsed_seconds, 1), $record.error) -ForegroundColor Red
    $detail = if ($record.log -and (Test-Path -LiteralPath $record.log -PathType Leaf)) { $record.log } else { $Worker.ConsolePath }
    Write-Host ("detail log: {0}" -f $detail) -ForegroundColor Yellow
    Write-FailureTail -Path $detail
}

# Runs the planned steps concurrently in worker processes. Results land in the
# parent's records in plan order; without -ContinueOnFailure the first failure
# stops new launches, lets running checks finish, and then stops the run.
function Invoke-RepoCheckParallelSteps {
    param([Parameter(Mandatory)][object[]]$Steps)
    $limit = [Math]::Min((Get-RepoCheckParallelism), $Steps.Count)
    $workerRoot = Join-Path $repoRoot ("out/tests/repo_check_workers/" + [guid]::NewGuid().ToString("N"))
    New-Item -ItemType Directory -Force -Path $workerRoot | Out-Null
    Write-Host ""
    Write-Host ("Running {0} checks concurrently (up to {1} at once); worker output: {2}" -f $Steps.Count, $limit, $workerRoot) -ForegroundColor Cyan
    $previousCompileJobs = $env:PDF_NOTE_TEST_COMPILE_JOBS
    $previousModulePath = $env:PSModulePath
    # Workers are Windows PowerShell 5.1. A PowerShell 7 parent exports its own
    # module paths, which hide 5.1 core modules (e.g. Get-FileHash); unlike a
    # direct call, Start-Process does not remove them. Rebuild the 5.1 path.
    $env:PSModulePath = (@(
        (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'WindowsPowerShell\Modules'),
        (Join-Path $env:ProgramFiles 'WindowsPowerShell\Modules'),
        (Join-Path (Split-Path -Parent $powershellExe) 'Modules')
    ) + ([Environment]::GetEnvironmentVariable('PSModulePath', 'User') -split ';') +
        ([Environment]::GetEnvironmentVariable('PSModulePath', 'Machine') -split ';') |
        Where-Object { $_ } | Select-Object -Unique) -join ';'
    if ([string]::IsNullOrWhiteSpace($previousCompileJobs)) {
        # Split compiler parallelism between concurrent checks.
        $env:PDF_NOTE_TEST_COMPILE_JOBS = [string][Math]::Max(2, [int][Math]::Floor([Environment]::ProcessorCount / 2))
    }
    $running = [System.Collections.Generic.List[object]]::new()
    $next = 0
    $stopLaunching = $false
    try {
        while (($next -lt $Steps.Count -and -not $stopLaunching) -or $running.Count -gt 0) {
            while (-not $stopLaunching -and $next -lt $Steps.Count -and $running.Count -lt $limit) {
                $step = $Steps[$next]
                $next++
                $safe = [IO.Path]::GetFileNameWithoutExtension((Get-SafeLogFileName $step.Name))
                $resultPath = Join-Path $workerRoot "$safe.result.json"
                $consolePath = Join-Path $workerRoot "$safe.console.txt"
                $stopwatch = [System.Diagnostics.Stopwatch]::StartNew()
                try {
                    $commandLine = ConvertTo-RepoCheckCommandLine -Arguments (Get-RepoCheckWorkerArguments -Name $step.Name -ResultPath $resultPath)
                    $process = Start-Process -FilePath $powershellExe -ArgumentList $commandLine -NoNewWindow -PassThru -WorkingDirectory $repoRoot `
                        -RedirectStandardOutput $consolePath -RedirectStandardError "$consolePath.stderr.txt"
                    # Touch the handle now so ExitCode stays readable after exit.
                    $null = $process.Handle
                    $running.Add([pscustomobject]@{
                        Name = $step.Name; Process = $process; ResultPath = $resultPath
                        ConsolePath = $consolePath; Stopwatch = $stopwatch
                    })
                } catch {
                    $record = $script:StepResults[$step.Name]
                    $record.status = "FAIL"
                    $record.error = "Cannot start check worker: " + $_.Exception.Message
                    Write-Host ("[FAIL] {0}: {1}" -f $step.Name, $record.error) -ForegroundColor Red
                    if (-not $ContinueOnFailure) { $stopLaunching = $true }
                }
            }
            $finished = @($running | Where-Object { $_.Process.HasExited })
            if ($finished.Count -eq 0) {
                if ($running.Count -gt 0) { Start-Sleep -Milliseconds 200 }
                continue
            }
            foreach ($worker in $finished) {
                [void]$running.Remove($worker)
                Complete-RepoCheckWorker -Worker $worker
                if ($script:Interrupted -or
                    (-not $ContinueOnFailure -and $script:StepResults[$worker.Name].status -ne "PASS")) {
                    $stopLaunching = $true
                }
            }
        }
    }
    finally {
        foreach ($worker in $running) {
            try { if (-not $worker.Process.HasExited) { $worker.Process.Kill() } } catch { }
        }
        $env:PDF_NOTE_TEST_COMPILE_JOBS = $previousCompileJobs
        $env:PSModulePath = $previousModulePath
    }
    if ($script:Interrupted) { throw [OperationCanceledException]::new("Checks interrupted from the notice.") }
    if (-not $ContinueOnFailure) {
        $failed = @($Steps | Where-Object { $script:StepResults[$_.Name].status -eq "FAIL" } | Select-Object -First 1)
        if ($failed.Count -gt 0) { throw ("Check failed: {0}: {1}" -f $failed[0].Name, $script:StepResults[$failed[0].Name].error) }
    }
}

function Invoke-PlannedRepoCheckStep {
    param([Parameter(Mandatory)]$Planned)
    try {
        Invoke-Step -Name $Planned.Name -Action $Planned.Action
    } catch {
        # Log creation or diagnostic output can fail before the action's
        # catch block; those failures must also appear in the summary.
        $record = $script:StepResults[$Planned.Name]
        $record.status = 'FAIL'
        if (-not $record.error) { $record.error = $_.Exception.Message }
        if ($script:Interrupted -or $_.Exception -is [OperationCanceledException] -or -not $ContinueOnFailure) { throw }
    }
}

$repoCheckExitCode = 0
Push-Location -LiteralPath $repoRoot
try {
    if ($OnlyStep.Count -gt 0) { Write-Host ("Partial run; requested steps: " + ($OnlyStep -join ", ")) }
    if (-not $SkipBuild) {
        Invoke-Step -Name "Build" -Action {
            Assert-ScriptExists -Path $buildScript
            Assert-ScriptExists -Path $releaseScript
            Assert-ScriptExists -Path $workspaceBuildScript
            # The GUI automation runner needs the separate test executable; the
            # distributed builds above it never contain UI automation.
            $uiAutomationBuildArgs = @("-Edition", "Full", "-UiAutomation")
            if ($Rebuild) { $uiAutomationBuildArgs += "-Rebuild" }
            if ($VerboseOutput) { $uiAutomationBuildArgs += "-VerboseOutput" }
            if ($Release) {
                if ($SkipReadOnlyViewerBuild) {
                    throw "-Release cannot be combined with -SkipReadOnlyViewerBuild because a full release always includes every application."
                }
                if ($Rebuild -or $VerboseOutput) {
                    throw "Use release.ps1 directly for a complete release; -Rebuild and -VerboseOutput are not supported with -Release."
                }
                Invoke-ChildPowerShellScript -ScriptPath $releaseScript
                Invoke-ChildPowerShellScript -ScriptPath $workspaceBuildScript -Arguments $uiAutomationBuildArgs
                return
            }

            if ($SkipReadOnlyViewerBuild) {
                $workspaceBuildArgs = @("-Edition", "Full")
                if ($Rebuild) { $workspaceBuildArgs += "-Rebuild" }
                if ($VerboseOutput) { $workspaceBuildArgs += "-VerboseOutput" }
                Invoke-ChildPowerShellScript -ScriptPath $workspaceBuildScript -Arguments $workspaceBuildArgs
                Invoke-ChildPowerShellScript -ScriptPath $workspaceBuildScript -Arguments $uiAutomationBuildArgs
                return
            }

            $buildArgs = @()
            if ($Rebuild) { $buildArgs += "-Rebuild" }
            if ($VerboseOutput) { $buildArgs += "-VerboseOutput" }
            Invoke-ChildPowerShellScript -ScriptPath $buildScript -Arguments $buildArgs
            Invoke-ChildPowerShellScript -ScriptPath $workspaceBuildScript -Arguments $uiAutomationBuildArgs
        }

    }

    Invoke-Step -Name "Version Consistency" -Action {
        $expectedVersion = Get-RepoVersionForVerification
        Assert-BuildInfoManifest -Path $appBuildInfoManifestPath -ExeName "pdf_note_workspace.exe" -ExpectedVersion $expectedVersion -ExpectedEdition "full"
        Assert-BuildInfoManifest -Path $liteAppBuildInfoManifestPath -ExeName "pdf_note_workspace.exe" -ExpectedVersion $expectedVersion -ExpectedEdition "lite"
        if (-not $SkipReadOnlyViewerBuild) {
            Assert-BuildInfoManifest -Path $readOnlyViewerBuildInfoManifestPath -ExeName "readonly_viewer.exe" -ExpectedVersion $expectedVersion
        }
    }

    # Static gates take seconds and read only tracked sources and policy
    # records. Run them right after the build so a release blocker or source
    # regression surfaces before the long GUI and integration suites.
    if (-not $SkipTextIntegrityGate) {
        Invoke-Step -Name "Text Integrity Gate" -Action {
            Invoke-PythonScript -ScriptPath $textIntegrityGateScript
        }
    }

    if (-not $SkipDependencySecurityGate) {
        Invoke-Step -Name "Dependency Security Gate" -Action {
            Invoke-PythonScript -ScriptPath $dependencySecurityGateScript
        }
    }

    if (-not $SkipCodebaseValidation) {
        Invoke-Step -Name "Codebase Validation" -Action {
            Invoke-PythonScript -ScriptPath $codebaseValidationScript
        }
    }

    if (-not $SkipScriptAndTextGate) {
        Invoke-Step -Name "Repository Script and Text Gate" -Action {
            Invoke-PythonScript -ScriptPath $scriptAndTextGateScript
        }
    }

    if (-not $SkipSafetyScan) {
        Invoke-Step -Name "Safety Scans" -Action {
            Invoke-SafetyScans
        }
    }

    Invoke-Step -Name "Publish Version History Tests" -Action {
        Invoke-ChildPowerShellScript -ScriptPath $publishVersionHistoryTestScript
    }

    if (-not $SkipAtomicWrite) {
        Invoke-Step -Name "Atomic Write Tests" -Action {
            Invoke-ChildPowerShellScript -ScriptPath $atomicWriteScript
        }
    }

    if (-not $SkipWorkspaceMemoTests) {
        Invoke-Step -Name "Workspace Memo Tests" -Action {
            $memoArguments = @()
            if (-not $SkipUiAutomation) { $memoArguments += "-AppIntegration" }
            Invoke-ChildPowerShellScript -ScriptPath $workspaceMemoTestScript -Arguments $memoArguments
        }
    }

    if (-not $SkipUiAutomation -and -not $SkipSettingsWorkflowTests) {
        Invoke-Step -Name "Settings And Workspace Workflow Tests" -Action {
            Invoke-ChildPowerShellScript -ScriptPath $settingsWorkflowTestScript
        }
    }

    if (-not $SkipPathSafety) {
        Invoke-Step -Name "Path Safety Tests" -Action {
            Invoke-ChildPowerShellScript -ScriptPath $pathSafetyScript
        }
    }

    if (-not $SkipFaultInjection) {
        Invoke-Step -Name "Fault Injection Tests" -Action {
            Invoke-ChildPowerShellScript -ScriptPath $faultInjectionScript
        }
    }

    if (-not $SkipNoteParserTests) {
        Invoke-Step -Name "Note Parser Tests" -Action {
            Invoke-ChildPowerShellScript -ScriptPath $noteParserScript
        }
    }

    if (-not $SkipMermaidSubsetParserTests) {
        Invoke-Step -Name "Mermaid Subset Parser Tests" -Action {
            Invoke-ChildPowerShellScript -ScriptPath $mermaidSubsetParserScript
        }
    }

    if (-not $SkipClropJsonDirectParseTests) {
        Invoke-Step -Name "Clrop JSON Direct Parse Tests" -Action {
            Invoke-ChildPowerShellScript -ScriptPath $clropJsonDirectParseScript
        }
    }

    if (-not $SkipInputFuzzRegressionTests) {
        Invoke-Step -Name "Input Fuzz Regression Tests" -Action {
            Invoke-ChildPowerShellScript -ScriptPath $inputFuzzRegressionScript
        }
    }

    if (-not $SkipPdfAnnotationExportTests) {
        Invoke-Step -Name "PDF Annotation Export And Interoperability Tests" -Action {
            Invoke-ChildPowerShellScript -ScriptPath $pdfAnnotationExportScript
        }
    }

    if (-not $SkipClropFileSafetyTests) {
        Invoke-Step -Name "Clrop File Safety Tests" -Action {
            Invoke-ChildPowerShellScript -ScriptPath $clropFileSafetyScript
        }
    }

    if (-not $SkipDocxSpaceProtectionTests) {
        Invoke-Step -Name "DOCX Space Protection Tests" -Action {
            $docxArgs = @()
            if ($IncludeOfficeConversionTests -and -not [string]::IsNullOrWhiteSpace($OfficeSoffice)) {
                $docxArgs += @("-Soffice", $OfficeSoffice)
                if ($KeepOfficeConversionOutputs) { $docxArgs += "-KeepLibreOfficeSmoke" }
            }
            Invoke-ChildPowerShellScript -ScriptPath $docxSpaceProtectionScript -Arguments $docxArgs
        }
    }

    if (-not $SkipTextEncodingTests) {
        Invoke-Step -Name "Text Encoding Tests" -Action {
            Invoke-ChildPowerShellScript -ScriptPath $textEncodingScript
        }
    }

    if (-not $SkipRuntimeDependencyTests) {
        Invoke-Step -Name "Runtime Dependency Tests" -Action {
            Invoke-ChildPowerShellScript -ScriptPath $runtimeDependencyScript
        }
    }

    if (-not $SkipThemeSwitchingTests) {
        Invoke-Step -Name "Theme Switching Source Tests" -Action {
            Invoke-ChildPowerShellScript -ScriptPath $themeSwitchingScript
        }
    }

    if (-not $SkipWorkspaceConfigTests) {
        Invoke-Step -Name "Workspace Configuration Round-Trip Tests" -Action {
            Invoke-ChildPowerShellScript -ScriptPath $workspaceConfigTestScript
        }
    }

    if (-not $SkipWorkspaceConfigRecoveryTests) {
        Invoke-Step -Name "Workspace Configuration Recovery Tests" -Action {
            Invoke-ChildPowerShellScript -ScriptPath $workspaceConfigRecoveryTestScript
        }
    }

    if (-not $SkipWorkspaceConfigUnknownFieldTests) {
        Invoke-Step -Name "Workspace Configuration Unknown-Field Preservation Tests" -Action {
            Invoke-ChildPowerShellScript -ScriptPath $workspaceConfigUnknownFieldTestScript
        }
    }

    if (-not $SkipAppLogContractTests) {
        Invoke-Step -Name "App Log Contract Tests" -Action {
            Invoke-ChildPowerShellScript -ScriptPath $appLogContractTestScript
        }
    }

    if (-not $SkipUiAutomation) {
        Invoke-Step -Name "Search Auxiliary Window Close Tests" -Action {
            Invoke-LoggedCommand -FilePath $pythonExe -Arguments @(
                "-B", (Join-Path $repoRoot "tools/dev/isolated_app_test.py"),
                "--timeout", "90", "--label", "Search auxiliary window close tests", "--",
                $pythonExe, "-B", (Join-Path $repoRoot "tests/python/search_cancel_app_smoke.py"),
                "--locale", "ja", "--exe", (Join-Path $binaryOutputDir "pdf_note_workspace.exe"),
                "--scope-close-only"
            )
            $closeTrace = [System.IO.File]::ReadAllText($script:CurrentStepLogPath)
            if ($closeTrace -notmatch '(?m)^Search auxiliary close contract PASS: windows=3 routes=4 cases=14\r?$') {
                throw "Missing complete auxiliary-window close evidence (3 windows, 4 routes, 14 cases)."
            }
        }
        Invoke-Step -Name "UI Automation Rollback Tests" -Action {
            # The complete suite measured over 120 seconds before shutdown, and
            # concurrent test runs slow it further. Use an explicit bounded budget;
            # the child still fails and stops its owned app on timeout.
            Invoke-ChildPowerShellScript -ScriptPath $uiAutomationScript -Arguments @("-TimeoutSeconds", "480")
        }
    }

    if ($IncludeMemoryDiagnostics) {
        Invoke-Step -Name "Application Verifier Memory Diagnostics" -Action {
            Invoke-ChildPowerShellScript -ScriptPath $memoryDiagnosticsScript -Arguments @("-Iterations", "3")
        }
    }

    if ($IncludeOfficeConversionTests) {
        Invoke-Step -Name "Office Conversion Fixture Tests" -Action {
            $officeArgs = @()
            if (-not [string]::IsNullOrWhiteSpace($OfficeSoffice)) {
                $officeArgs += @("-Soffice", $OfficeSoffice)
            }
            if ($KeepOfficeConversionOutputs) { $officeArgs += "-Keep" }
            Invoke-ChildPowerShellScript -ScriptPath $officeConversionFixtureScript -Arguments $officeArgs
        }
        if ([string]::IsNullOrWhiteSpace($OfficeUpstreamSourceDir)) {
            Write-Host "[SKIP] Upstream Office Conversion: set -OfficeUpstreamSourceDir or LO_TEST_SOURCE_DIR. Not evidence for LibreOffice reduction quality."
        }
        else {
            $upstreamStep = if ($OfficeReductionAcceptance) { "Office Reduction Full Corpus Acceptance" }
            elseif ([string]::IsNullOrWhiteSpace($OfficeBaselineSoffice)) {
                "Upstream Office Conversion Only"
            } else { "Upstream Office PDF Regression Comparison" }
            Invoke-Step -Name $upstreamStep -Action {
                $upstreamArgs = @("-SourceDir", $OfficeUpstreamSourceDir)
                if (-not [string]::IsNullOrWhiteSpace($OfficeSoffice)) {
                    $upstreamArgs += @("-Soffice", $OfficeSoffice)
                }
                if (-not [string]::IsNullOrWhiteSpace($OfficeBaselineSoffice)) {
                    $upstreamArgs += @("-BaselineSoffice", $OfficeBaselineSoffice)
                }
                if (-not [string]::IsNullOrWhiteSpace($OfficeUpstreamGroup)) { $upstreamArgs += @("-Group", $OfficeUpstreamGroup) }
                if (-not [string]::IsNullOrWhiteSpace($OfficeUpstreamSample)) { $upstreamArgs += @("-Sample", $OfficeUpstreamSample) }
                if ($OfficeReductionAcceptance) { $upstreamArgs += "-Acceptance" }
                if ($null -ne $OfficeFixedTime) { $upstreamArgs += @("-FixedTime", "$OfficeFixedTime") }
                Invoke-ChildPowerShellScript -ScriptPath $officeUpstreamConversionScript -Arguments $upstreamArgs
            }
        }
    }

    if (-not $SkipScriptResistanceTests) {
        Invoke-Step -Name "Script Resistance Tests" -Action {
            Invoke-PythonUnittestFile -TestFile (Join-Path $repoRoot "tests/python/test_script_resistance.py")
        }
    }

    if (-not $SkipPythonToolTests) {
        foreach ($pythonToolGroup in $pythonToolGroups) {
            # Planned actions run after this loop; read the group from the running step name.
            Invoke-Step -Name "Python Tool Tests ($pythonToolGroup)" -Action {
                if ($script:CurrentStepName -notmatch '^Python Tool Tests \(([a-z0-9_]+)\)$') {
                    throw "Cannot determine the Python tool test group: $script:CurrentStepName"
                }
                $group = $Matches[1]
                Assert-ScriptExists -Path $pythonToolGroupRunner
                if ([string]::IsNullOrWhiteSpace($pythonExe)) { throw "python.exe not found in PATH." }
                $groupArguments = @($pythonToolGroupRunner, "--group", $group)
                if ($PythonToolTestSkipFile) { $groupArguments += @("--skip-file", $PythonToolTestSkipFile) }
                if ($PythonToolTestResultsDir) {
                    $groupArguments += @("--results", (Join-Path $PythonToolTestResultsDir "$group.json"))
                }
                Invoke-LoggedCommand -FilePath $pythonExe -Arguments $groupArguments `
                    -FailureMessage "python tool test group failed"
            }
        }
    }

    if ($IncludeCodeStructureTests) {
        Invoke-Step -Name "C++ Code Structure Fixture Tests" -Action {
            Assert-ScriptExists -Path $codeStructureTestScript
            Invoke-ChildPowerShellScript -ScriptPath $codeStructureTestScript
        }
    }

    if (-not $SkipSiteValidation) {
        Invoke-Step -Name "Public Site Validation" -Action {
            Invoke-PythonScript -ScriptPath $cloudflareSiteValidationScript -Arguments @(
                "--site", "site/cloudflare/public"
            )
            Invoke-PythonScript -ScriptPath $githubSiteBuildScript -Arguments @(
                "--replace", "--documentation-portal"
            )
            Invoke-PythonScript -ScriptPath $githubSiteValidationScript -Arguments @(
                "--site", "site/github/output/public"
            )
        }
    }

    if (-not $SkipLibreOfficeRuntimeGate) {
        Invoke-Step -Name "LibreOffice Runtime Gate" -Action {
            Invoke-LibreOfficeRuntimeGate
        }
    }

    if (-not $SkipBinaryArtifactScan) {
        Invoke-Step -Name "Binary Artifact Network Import Scan" -Action {
            Invoke-BinaryArtifactScan
        }
    }

    # Register every selected step before executing any action. This preserves
    # the denominator and lets a failed child return control to the next step.
    $script:PlanningSteps = $false
    if ($WorkerStep) {
        # Worker mode: run exactly one planned step and report it to the parent.
        $planned = @($script:PlannedSteps | Where-Object { $_.Name -eq $WorkerStep })
        if ($planned.Count -ne 1 -or [string]::IsNullOrWhiteSpace($WorkerResultPath)) {
            throw "Check worker requires one planned step and a result path: $WorkerStep"
        }
        try { Invoke-Step -Name $planned[0].Name -Action $planned[0].Action } catch {
            $record = $script:StepResults[$WorkerStep]
            $record.status = 'FAIL'
            if (-not $record.error) { $record.error = $_.Exception.Message }
            if ($_.Exception -is [OperationCanceledException]) { $script:Interrupted = $true }
        }
        $record = $script:StepResults[$WorkerStep]
        [ordered]@{
            status = $record.status; error = $record.error; elapsed_seconds = $record.elapsed_seconds
            log = $record.log; interrupted = [bool]$script:Interrupted
        } | ConvertTo-Json | Set-Content -LiteralPath $WorkerResultPath -Encoding UTF8
        $repoCheckExitCode = if ($script:Interrupted) { 130 } elseif ($record.status -eq 'PASS') { 0 } else { 1 }
    } else {
        $prefix = @($script:PlannedSteps | Where-Object { $_.Name -in $serialPrefixSteps })
        $concurrent = @($script:PlannedSteps | Where-Object { $_.Name -in $parallelSafeSteps })
        if ((Get-RepoCheckParallelism) -le 1 -or $concurrent.Count -le 1) { $concurrent = @() }
        $serial = @($script:PlannedSteps | Where-Object { $_.Name -notin $serialPrefixSteps -and $_ -notin $concurrent })
        foreach ($planned in $prefix) { Invoke-PlannedRepoCheckStep -Planned $planned }
        if ($concurrent.Count -gt 0) { Invoke-RepoCheckParallelSteps -Steps $concurrent }
        foreach ($planned in $serial) { Invoke-PlannedRepoCheckStep -Planned $planned }

        Write-Host ""
        if ($OnlyStep.Count -gt 0) {
            $missing = @($OnlyStep | Where-Object { -not $script:StepResults.Contains($_) })
            if ($missing.Count -gt 0) { throw ("Requested steps were not executed (check Skip/Include and Office options): " + ($missing -join ", ")) }
        }
        if (@($script:StepResults.Values | Where-Object status -ne 'PASS').Count -gt 0) {
            throw 'One or more selected checks failed; see the summary.'
        }
    }
}
catch {
    $repoCheckExitCode = if ($script:Interrupted -or $_.Exception -is [OperationCanceledException]) { 130 } else { 1 }
    $script:RunError = $_.Exception.Message
    Write-Host ""
    Write-Host ("Repo checks failed: {0}" -f $_.Exception.Message) -ForegroundColor Red
    Write-Host "Failed or unexecuted checks cannot establish release acceptance."
    Write-Host ("Repository check logs: {0}" -f $repoCheckLogRoot)
}
finally {
    # A worker reports through its result file; only the parent summarizes.
    try { if (-not $WorkerStep) { Write-RepoCheckSummary } }
    catch {
        $repoCheckExitCode = 1
        Write-Host ("Unable to write repository check summary: " + $_.Exception.Message) -ForegroundColor Red
    }
    Pop-Location
}

if ($repoCheckExitCode -ne 0) {
    exit $repoCheckExitCode
}
