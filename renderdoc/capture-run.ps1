[CmdletBinding()]
param(
    [Parameter(Position = 0)]
    [string]$CaseId,

    [ValidateRange(1, 100)]
    [int]$MaxCaptures = 3,

    [ValidateRange(0, 100)]
    [int]$CapturesOnStart = 0,

    [string]$Executable,

    [string]$WorkingDirectory,

    [ValidateRange(1, 3600)]
    [int]$Timeout = 60,

    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$ApplicationArguments
)

$ErrorActionPreference = "Stop"

$renderdocDirectory = (Resolve-Path -LiteralPath $PSScriptRoot).Path
$repositoryRoot = (Resolve-Path -LiteralPath (Join-Path $renderdocDirectory "..")).Path
$venvPython = Join-Path $renderdocDirectory ".venv\Scripts\python.exe"
$toolEntry = Join-Path $renderdocDirectory "tools\rdc_tool.py"

if ([string]::IsNullOrWhiteSpace($CaseId))
{
    $CaseId = "capture-$([DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))"
}

if ($CapturesOnStart -gt $MaxCaptures)
{
    throw "CapturesOnStart cannot exceed MaxCaptures."
}

if ([string]::IsNullOrWhiteSpace($Executable))
{
    $Executable = Join-Path $repositoryRoot "build\windows\x64\debug\rmRenderer.exe"
}
elseif (-not [System.IO.Path]::IsPathRooted($Executable))
{
    $Executable = Join-Path $repositoryRoot $Executable
}
$executablePath = [System.IO.Path]::GetFullPath($Executable)
if (-not (Test-Path -LiteralPath $executablePath -PathType Leaf))
{
    throw "rmRenderer executable is unavailable: $executablePath. Build with --rdc_debug=y first."
}

if ([string]::IsNullOrWhiteSpace($WorkingDirectory))
{
    $WorkingDirectory = $repositoryRoot
}
elseif (-not [System.IO.Path]::IsPathRooted($WorkingDirectory))
{
    $WorkingDirectory = Join-Path $repositoryRoot $WorkingDirectory
}
$workingDirectoryPath = [System.IO.Path]::GetFullPath($WorkingDirectory)
if (-not (Test-Path -LiteralPath $workingDirectoryPath -PathType Container))
{
    throw "Working directory is unavailable: $workingDirectoryPath"
}

if (-not (Test-Path -LiteralPath $venvPython -PathType Leaf))
{
    throw "RenderDoc tool environment is unavailable. Run renderdoc\setup.cmd first."
}

$toolArguments = @(
    $toolEntry,
    "capture-run",
    "--case", $CaseId,
    "--max-captures", $MaxCaptures,
    "--captures-on-start", $CapturesOnStart,
    "--timeout", $Timeout,
    "--workdir", $workingDirectoryPath,
    "--",
    $executablePath
)
if ($ApplicationArguments)
{
    $toolArguments += $ApplicationArguments
}

Write-Host "rmRenderer RDC capture configuration"
Write-Host "  Case:              $CaseId"
Write-Host "  Executable:        $executablePath"
Write-Host "  Working directory: $workingDirectoryPath"
Write-Host "  Max captures:      $MaxCaptures"
Write-Host "  Captures on start: $CapturesOnStart"

& $venvPython @toolArguments
exit $LASTEXITCODE
