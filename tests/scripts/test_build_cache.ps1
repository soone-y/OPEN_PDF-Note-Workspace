# Incremental, parallel compilation for native test executables.
#
# Each translation unit is compiled separately with -MMD, like the
# application build. A unit is reused only when its object and dependency
# file exist, the dependency file names the source, and no dependency is
# newer than the object. The object directory is keyed by a hash of the
# compiler identity and flags, so changed flags never reuse old objects.
# Objects are written under temporary names and renamed only after success:
# an interrupted compile leaves no object that looks current. The executable
# is always relinked, so its contents never depend on a link-time decision.

Set-StrictMode -Version Latest

function ConvertTo-TestBuildArgument {
    param([Parameter(Mandatory)][AllowEmptyString()][string]$Value)
    # CommandLineToArgvW quoting: double backslashes that precede a quote.
    if ($Value -ne '' -and $Value -notmatch '[\s"]') { return $Value }
    $escaped = [regex]::Replace($Value, '(\\*)"', { param($m) ($m.Groups[1].Value * 2) + '\"' })
    $escaped = [regex]::Replace($escaped, '(\\+)$', { param($m) $m.Groups[1].Value * 2 })
    return '"' + $escaped + '"'
}

function Get-TestBuildDependencyPaths {
    param([Parameter(Mandatory)][string]$DependencyFile)
    if (-not (Test-Path -LiteralPath $DependencyFile -PathType Leaf)) { return @() }
    $raw = [System.IO.File]::ReadAllText($DependencyFile)
    if ([string]::IsNullOrWhiteSpace($raw)) { return @() }
    $singleLine = $raw -replace '\\\r?\n', ' '
    $separator = [regex]::Match($singleLine, ':\s')
    if (-not $separator.Success) { return @() }
    $depsPart = $singleLine.Substring($separator.Index + 1).Trim()
    # Escaped spaces ("\ ") belong to the path; split only on bare whitespace.
    return @([regex]::Split($depsPart, '(?<!\\)\s+') |
        Where-Object { -not [string]::IsNullOrWhiteSpace($_) } |
        ForEach-Object { $_ -replace '\\ ', ' ' })
}

function Test-TestBuildObjectCurrent {
    param(
        [Parameter(Mandatory)][string]$RepoRoot,
        [Parameter(Mandatory)][string]$Source,
        [Parameter(Mandatory)][string]$Object,
        [Parameter(Mandatory)][string]$DependencyFile
    )
    $objectInfo = [System.IO.FileInfo]::new($Object)
    if (-not $objectInfo.Exists -or $objectInfo.Length -eq 0) { return $false }
    $dependencies = @(Get-TestBuildDependencyPaths -DependencyFile $DependencyFile)
    $normalizedSource = $Source.Replace('\', '/')
    if ($dependencies.Count -eq 0 -or
        -not ($dependencies | Where-Object { $_.Replace('\', '/') -eq $normalizedSource })) {
        return $false
    }
    try {
        foreach ($dependency in $dependencies) {
            $info = [System.IO.FileInfo]::new([System.IO.Path]::Combine($RepoRoot, $dependency))
            if (-not $info.Exists -or $info.LastWriteTimeUtc -gt $objectInfo.LastWriteTimeUtc) { return $false }
        }
    }
    catch [System.ArgumentException], [System.IO.IOException], [System.NotSupportedException], [System.UnauthorizedAccessException], [System.Security.SecurityException] {
        return $false
    }
    return $true
}

function Get-TestBuildJobCount {
    $requested = 0
    if ([int]::TryParse([string]$env:PDF_NOTE_TEST_COMPILE_JOBS, [ref]$requested) -and $requested -gt 0) {
        return $requested
    }
    return [Math]::Max(1, [Environment]::ProcessorCount)
}

function Start-TestBuildProcess {
    param(
        [Parameter(Mandatory)][string]$FilePath,
        [Parameter(Mandatory)][string[]]$Arguments,
        [Parameter(Mandatory)][string]$WorkingDirectory
    )
    $startInfo = [System.Diagnostics.ProcessStartInfo]::new()
    $startInfo.FileName = $FilePath
    $startInfo.Arguments = (($Arguments | ForEach-Object { ConvertTo-TestBuildArgument $_ }) -join ' ')
    $startInfo.WorkingDirectory = $WorkingDirectory
    $startInfo.UseShellExecute = $false
    $startInfo.CreateNoWindow = $true
    $startInfo.RedirectStandardOutput = $true
    $startInfo.RedirectStandardError = $true
    $process = [System.Diagnostics.Process]::new()
    $process.StartInfo = $startInfo
    if (-not $process.Start()) { throw "Cannot start compiler: $FilePath" }
    # Read both streams asynchronously so a full pipe never blocks the child.
    return [pscustomobject]@{
        Process = $process
        Stdout = $process.StandardOutput.ReadToEndAsync()
        Stderr = $process.StandardError.ReadToEndAsync()
    }
}

# Compiles Sources incrementally and in parallel, then links Output.
# CFlags apply to .c sources and CxxFlags to the others; both precede -c.
# LinkArguments follow the objects on the link command line.
function Invoke-TestBuild {
    param(
        [Parameter(Mandatory)][string]$Name,
        [Parameter(Mandatory)][string]$RepoRoot,
        [Parameter(Mandatory)][string]$Compiler,
        [Parameter(Mandatory)][string[]]$Sources,
        [string[]]$CxxFlags = @(),
        [string[]]$CFlags = @(),
        [string[]]$LinkArguments = @(),
        [Parameter(Mandatory)][string]$Output
    )
    if ($Name -notmatch '^[A-Za-z0-9._-]+$') { throw "Test build name must be file-name safe: $Name" }
    $compilerInfo = [System.IO.FileInfo]::new($Compiler)
    if (-not $compilerInfo.Exists) { throw "Compiler not found: $Compiler" }
    $identity = @(
        'test-build-cache-v1', $compilerInfo.FullName,
        $compilerInfo.LastWriteTimeUtc.Ticks.ToString([Globalization.CultureInfo]::InvariantCulture),
        'c:' + ($CFlags -join "`n"), 'cxx:' + ($CxxFlags -join "`n")
    ) -join "`n"
    $sha = [System.Security.Cryptography.SHA256]::Create()
    try {
        $digest = [System.BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($identity))).Replace('-', '').Substring(0, 16).ToLowerInvariant()
    }
    finally { $sha.Dispose() }
    $nameRoot = Join-Path $RepoRoot "out\tests\obj\$Name"
    $objectDir = Join-Path $nameRoot $digest
    New-Item -ItemType Directory -Force -Path $objectDir | Out-Null
    # Objects for other flag sets of this name are never reused; drop them.
    Get-ChildItem -LiteralPath $nameRoot -Directory |
        Where-Object { $_.Name -ne $digest } |
        ForEach-Object { Remove-Item -LiteralPath $_.FullName -Recurse -Force }

    $units = [System.Collections.Generic.List[object]]::new()
    $objects = [System.Collections.Generic.List[string]]::new()
    $seenObjects = @{}
    foreach ($source in $Sources) {
        $relative = $source.Replace('\', '/')
        $flat = ($relative -replace '[\\/:]', '_') -replace '\.(cpp|cc|c)$', '.o'
        if ($seenObjects.ContainsKey($flat)) { throw "Duplicate test build source: $source" }
        $seenObjects[$flat] = $true
        $object = Join-Path $objectDir $flat
        $objects.Add($object)
        $dependency = "$object.d"
        if (Test-TestBuildObjectCurrent -RepoRoot $RepoRoot -Source $relative -Object $object -DependencyFile $dependency) {
            continue
        }
        $isC = [IO.Path]::GetExtension($relative).ToLowerInvariant() -eq '.c'
        $flags = if ($isC) { $CFlags } else { $CxxFlags }
        $tempObject = "$object.tmp"
        $tempDependency = "$dependency.tmp"
        $units.Add([pscustomobject]@{
            Source = $relative; Object = $object; Dependency = $dependency
            TempObject = $tempObject; TempDependency = $tempDependency
            Arguments = @($flags) + @('-c', $relative, '-o', $tempObject, '-MMD', '-MF', $tempDependency, '-MT', $object)
        })
    }

    $jobs = Get-TestBuildJobCount
    $stopwatch = [System.Diagnostics.Stopwatch]::StartNew()
    $running = [System.Collections.Generic.List[object]]::new()
    $failures = [System.Collections.Generic.List[string]]::new()
    $next = 0
    try {
        while ($next -lt $units.Count -or $running.Count -gt 0) {
            while ($failures.Count -eq 0 -and $next -lt $units.Count -and $running.Count -lt $jobs) {
                $unit = $units[$next]
                $next++
                foreach ($path in @($unit.TempObject, $unit.TempDependency)) {
                    if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path -Force }
                }
                $started = Start-TestBuildProcess -FilePath $Compiler -Arguments $unit.Arguments -WorkingDirectory $RepoRoot
                $running.Add([pscustomobject]@{ Unit = $unit; Started = $started })
            }
            if ($running.Count -eq 0) { break }
            if (-not ($running | Where-Object { $_.Started.Process.HasExited })) {
                Start-Sleep -Milliseconds 25
                continue
            }
            foreach ($entry in @($running)) {
                $process = $entry.Started.Process
                if (-not $process.HasExited) { continue }
                $process.WaitForExit()
                [void]$running.Remove($entry)
                $text = ($entry.Started.Stdout.Result + $entry.Started.Stderr.Result).TrimEnd()
                if ($text) { Write-Host $text }
                $unit = $entry.Unit
                if ($process.ExitCode -ne 0) {
                    $failures.Add($unit.Source)
                    foreach ($path in @($unit.TempObject, $unit.TempDependency)) {
                        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path -Force }
                    }
                    continue
                }
                # Drop the old object first, then publish the dependency file,
                # then the object: every interrupted state recompiles.
                if (Test-Path -LiteralPath $unit.Object) { Remove-Item -LiteralPath $unit.Object -Force }
                Move-Item -LiteralPath $unit.TempDependency -Destination $unit.Dependency -Force
                Move-Item -LiteralPath $unit.TempObject -Destination $unit.Object -Force
            }
        }
    }
    finally {
        foreach ($entry in $running) {
            try { if (-not $entry.Started.Process.HasExited) { $entry.Started.Process.Kill() } } catch { }
        }
    }
    $stopwatch.Stop()
    if ($failures.Count -gt 0) {
        throw ("{0}: compile failed: {1}" -f $Name, ($failures -join ', '))
    }
    Write-Host ("{0}: compiled {1}, reused {2} of {3} units in {4}s (jobs={5})" -f $Name, $units.Count,
        ($Sources.Count - $units.Count), $Sources.Count, [Math]::Round($stopwatch.Elapsed.TotalSeconds, 1), $jobs)

    $outputDir = Split-Path -Parent $Output
    if ($outputDir) { New-Item -ItemType Directory -Force -Path $outputDir | Out-Null }
    $linkArgs = @($objects) + @($LinkArguments) + @('-o', $Output)
    $previousErrorAction = $ErrorActionPreference
    # Relative link inputs resolve against the repository, like compilation.
    Push-Location -LiteralPath $RepoRoot
    try {
        $ErrorActionPreference = 'Continue'
        & $Compiler @linkArgs 2>&1 | ForEach-Object { Write-Host ([string]$_) }
        $linkExit = $LASTEXITCODE
    }
    finally {
        $ErrorActionPreference = $previousErrorAction
        Pop-Location
    }
    if ($linkExit -ne 0) { throw "${Name}: link failed (exit=$linkExit)" }
}
