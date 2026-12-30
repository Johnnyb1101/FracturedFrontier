#Requires -Version 7.0
<#
.SYNOPSIS
Runs Fractured Frontier on Windows with a batch-safe temporary directory.
.EXAMPLE
pwsh -File Tools/Invoke-FFUnreal.ps1 Validate
.EXAMPLE
pwsh -File Tools/Invoke-FFUnreal.ps1 Build -EngineRoot "D:\Epic Games\UE_5.9"
.EXAMPLE
pwsh -File Tools/Invoke-FFUnreal.ps1 Python -ScriptPath .\MyScript.py
.EXAMPLE
pwsh -File Tools/Invoke-FFUnreal.ps1 Test -TestFilter FracturedFrontier.Combat.SwordMotion
.EXAMPLE
pwsh -File Tools/Invoke-FFUnreal.ps1 Test -TestFilter FracturedFrontier
.EXAMPLE
pwsh -File Tools/Invoke-FFUnreal.ps1 EditorSmoke
.EXAMPLE
pwsh -File Tools/Invoke-FFUnreal.ps1 Editor
.NOTES
Editor opens the interactive editor and returns its PID. EditorSmoke starts the
same executable headlessly and quits. Python runs the supplied script as-is,
including any asset writes. Close the interactive editor before rebuilding.
In Codex, run one mode per shell call. UBT rotates a per-user Trace.uba before
its own mutex, and a reused sandbox can deny that rename on the next call.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory, Position = 0)]
    [ValidateSet('Validate', 'Build', 'Python', 'Test', 'EditorSmoke', 'Editor')]
    [string]$Mode,
    [string]$EngineRoot,
    [string]$ScriptPath,
    [ValidatePattern('^FracturedFrontier(\.[A-Za-z0-9_]+)*$')]
    [string]$TestFilter = 'FracturedFrontier.Combat.SwordMotion',
    [ValidateRange(1, 86400)]
    [int]$TimeoutSeconds = $(switch ($Mode) {
        'Build' { 900 }
        'Test' { 600 }
        default { 120 }
    })
)

$ErrorActionPreference = 'Stop'
$project = (Get-Item -LiteralPath "$PSScriptRoot\..\Game\FracturedFrontier\FracturedFrontier.uproject").FullName
$projectDir = Split-Path -Parent $project
if (!$EngineRoot) {
    $version = (Get-Content -LiteralPath $project -Raw | ConvertFrom-Json).EngineAssociation
    $EngineRoot = @("$env:USERPROFILE\Epic Games\UE_$version", "$env:ProgramFiles\Epic Games\UE_$version") |
        Where-Object { Test-Path -LiteralPath "$_\Engine\Build\BatchFiles\Build.bat" } |
        Select-Object -First 1
    if (!$EngineRoot) { throw "Specify -EngineRoot with the path to UE_$version." }
}
$engine = (Get-Item -LiteralPath "$EngineRoot\Engine").FullName
$batch = (Get-Item -LiteralPath "$engine\Build\BatchFiles\Build.bat").FullName
if ($project -match '[!%&^]' -or $batch -match '[!%&^]') {
    throw 'Unreal batch files require project and engine paths without !, %, & or ^.'
}
if ($Mode -eq 'Python') {
    if (!$ScriptPath -or [IO.Path]::GetExtension($ScriptPath) -ne '.py') {
        throw 'Python requires -ScriptPath pointing to an existing .py file.'
    }
    # The Python commandlet interprets backslashes in quoted paths as escape sequences.
    $scriptFile = (Get-Item -LiteralPath $ScriptPath).FullName.Replace('\', '/')
} elseif ($ScriptPath) {
    throw 'Use -ScriptPath only with Python.'
}

$work = "$projectDir\Saved\Automation"
# Build.bat expands ! in TMP and retries forever if it cannot open its lock.
# Share this directory across runs so concurrent calls still serialize.
$temp = [IO.Directory]::CreateDirectory("$work\Temp").FullName
$start = [Diagnostics.ProcessStartInfo]::new()
$start.WorkingDirectory = $projectDir
$start.UseShellExecute = $false
$start.CreateNoWindow = $true
$start.Environment['TEMP'] = $temp
$start.Environment['TMP'] = $temp
$start.Environment['DOTNET_CLI_TELEMETRY_OPTOUT'] = '1'
$start.Environment['VSCMD_SKIP_SENDTELEMETRY'] = '1'

if ($Mode -eq 'Editor') {
    $start.FileName = "$engine\Binaries\Win64\UnrealEditor.exe"
    $start.ArgumentList.Add($project)
    $start.ArgumentList.Add('-NoAnalytics')
    $editor = [Diagnostics.Process]::Start($start)
    Write-Output "Started Unreal Editor (PID $($editor.Id))."
    return
}

$run = [IO.Directory]::CreateDirectory("$work\$Mode-$(Get-Date -Format yyyyMMdd-HHmmss-fff)-$PID").FullName
$log = "$run\$Mode.log"
if ($Mode -in 'Validate', 'Build') {
    $options = if ($Mode -eq 'Validate') {
        '-Mode=ValidatePlatforms -OutputSDKs -AllPlatforms -verbose -timestamps'
    } else {
        'FracturedFrontierEditor Win64 Development -WaitMutex -NoHotReloadFromIDE -NoXGE -MaxParallelActions=2 -UBARootDir="{0}\UBA"' -f $work
    }
    $start.FileName = $env:ComSpec
    $start.Arguments = '/d /s /c ""{0}" {1} -Project="{2}" -Log="{3}""' -f $batch, $options, $project, $log
} else {
    $exe = if ($Mode -eq 'EditorSmoke') { 'UnrealEditor.exe' } else { 'UnrealEditor-Cmd.exe' }
    $start.FileName = "$engine\Binaries\Win64\$exe"
    $arguments = @($project)
    if ($Mode -eq 'Test') {
        # A forced Quit can discard the final test result before the log is flushed.
        $arguments += '-game', '/Game/FracturedFrontier/Tests/L_FFInteractionTest',
            "-ExecCmds=Automation RunTests $TestFilter;SoftQuit"
    } elseif ($Mode -eq 'Python') {
        $arguments += '-EnablePlugins=PythonScriptPlugin,SequencerScripting', '-run=pythonscript', "-script=$scriptFile"
    } else {
        $arguments += '-ExecCmds=QUIT_EDITOR'
    }
    # Keep the installed engine pak and a bounded writable cache for this process.
    # A filesystem cache has a short root-path limit in UE 5.9.
    $arguments += '-unattended', '-NoSplash', '-NoSound', '-NoP4', '-NoLiveCoding', '-NoPythonPipInstall',
        '-NoTraceServer', '-ini:EditorPerProjectUserSettings:[/Script/ModelContextProtocol.ModelContextProtocolSettings]:bAutoStartServer=False',
        '-NullRHI', '-NoZenAutoLaunch', '-NoAnalytics',
        '-DDC=(EnginePak=InstalledEnginePak,Automation=(Type=Memory,MaxCacheSize=512))',
        "-UserDir=$run", "-abslog=$log",
        '-DisablePlugins=ModelContextProtocol,VisualStudioSourceCodeAccess,VisualStudioTools'
    foreach ($arg in $arguments) { $start.ArgumentList.Add($arg) }
}

Write-Output "Log: $log"
$process = [Diagnostics.Process]::Start($start)
try {
    if (!$process.WaitForExit(1000 * $TimeoutSeconds)) {
        $process.Kill($true)
        $process.WaitForExit()
        throw "$Mode exceeded $TimeoutSeconds seconds. Check $temp for the build lock and $run for logs."
    }
    if ($process.ExitCode -ne 0) {
        throw "$Mode exited with code $($process.ExitCode). See $log or the batch output in $temp if startup failed."
    }
} finally {
    $process.Dispose()
}

$report = Get-Content -LiteralPath $log -Raw
if ($Mode -in 'Python', 'Test', 'EditorSmoke') {
    if ($report -notmatch 'UBT AutoSDK ReturnCode: 0\b' -or
        !(Select-String -LiteralPath "$run\Saved\Logs\AutoSDKInfo.txt" -Pattern '##PlatformValidate: Win64 VALID ' -Quiet)) {
        throw "Unconfirmed Win64 SDK validation. Check $run\Saved\Logs\AutoSDKInfo.txt"
    }
}
switch ($Mode) {
    'Validate' {
        if ($report -notmatch '##PlatformValidate: Win64 VALID [\d.]+') { throw 'Win64 SDK validation failed.' }
        Write-Output $Matches[0]
    }
    'Build' {
        if ($report -notmatch 'Result: Succeeded') { throw 'Build did not report success.' }
    }
    'Python' {
        if ($report -notmatch 'LogPythonScriptCommandlet: Display: Python script executed successfully') {
            throw 'The Python script did not report success.'
        }
    }
    'EditorSmoke' {
        if ($report -notmatch 'LogInit: Display: Engine is initialized' -or $report -notmatch 'LogExit: Exiting\.') {
            throw 'Editor startup or shutdown was incomplete.'
        }
    }
    'Test' {
        if ($report -notmatch 'LogAutomationCommandLine: Display: Found ([1-9]\d*) automation tests? based on') {
            throw "No tests discovered for $TestFilter."
        }
        $expected = [int]$Matches[1]
        $successes = [regex]::Matches($report, 'LogAutomationController: Display: Test Completed\. Result=\{Success\}.*?Path=\{([^}]+)\}')
        $passed = @($successes | ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique)
        if ($passed.Count -ne $expected -or $report -match 'Test Completed\. Result=\{(?!Success\})' -or
            $report -notmatch 'LogAutomationCommandLine: Display: .*TEST COMPLETE\. EXIT CODE: 0\b') {
            throw "Found $($passed.Count)/$expected successes without a clean test run. See $log"
        }
        foreach ($test in $passed) { Write-Output "Passed $test" }
    }
}
Write-Output "$Mode succeeded."
