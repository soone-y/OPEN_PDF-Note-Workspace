[CmdletBinding()]
param()
Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot 'app_test_desktop.ps1')
if (Invoke-AppTestDesktop -ScriptPath $PSCommandPath -Parameters $PSBoundParameters) { return }

$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$testDir = Join-Path $repoRoot "out\tests\startup_instance"
$compiler = Get-Command g++ -ErrorAction Stop
New-Item -ItemType Directory -Force -Path $testDir | Out-Null
Push-Location -LiteralPath $repoRoot
try {
  # Both configurations: the test build (automation policy) and the distributed
  # build (automation requests from the environment are ignored).
  foreach ($uiAutomation in 1, 0) {
    $testExe = Join-Path $testDir ("startup_instance_tests_ui{0}.exe" -f $uiAutomation)
    & $compiler.Source -std=gnu++17 -O2 -Wall -Isrc -municode -static-libgcc -static-libstdc++ `
        ("-DPDF_NOTE_ENABLE_UI_AUTOMATION={0}" -f $uiAutomation) `
        tests/unit/startup_instance_tests.cpp src/app/startup_instance.cpp src/app/startup_last_open.cpp -luser32 -lshell32 -lgdi32 -o $testExe
    if ($LASTEXITCODE -ne 0) { throw "Startup instance test compilation failed (ui_automation=$uiAutomation)." }
    $testLog = Join-Path $testDir ("startup_instance_ui{0}.log" -f $uiAutomation)
    $testErrorLog = Join-Path $testDir ("startup_instance_ui{0}_errors.log" -f $uiAutomation)
    $testProcess = Start-Process -FilePath $testExe -WorkingDirectory $testDir -WindowStyle Hidden -PassThru `
        -RedirectStandardOutput $testLog -RedirectStandardError $testErrorLog
    $ownedProcessHandle = $testProcess.Handle
    if (-not $testProcess.WaitForExit(60000)) {
        $testProcess.Kill()
        $testProcess.WaitForExit()
        throw "Startup instance tests timed out; only the owned fixture parent was stopped."
    }
    $testProcess.Refresh()
    if ($null -eq $testProcess.ExitCode -or $testProcess.ExitCode -ne 0) {
        $detail = Get-Content -LiteralPath $testErrorLog -Raw
        throw "Startup instance tests failed (ui_automation=$uiAutomation, exit=$($testProcess.ExitCode)): $detail"
    }
  }
    Write-Host "[PASS] Startup instance tests" -ForegroundColor Green
}
finally { Pop-Location }
