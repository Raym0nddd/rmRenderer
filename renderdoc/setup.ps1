[CmdletBinding()]
param(
    [string]$PythonExecutable = "python",

    [string]$ExtensionDestinationRoot,

    [switch]$SkipToolchain,

    [switch]$SkipExtension,

    [switch]$NoForceExtension
)

$ErrorActionPreference = "Stop"

$renderdocDirectory = (Resolve-Path -LiteralPath $PSScriptRoot).Path
$toolSetup = Join-Path $renderdocDirectory "tools\setup.ps1"
$extensionSetup = Join-Path $renderdocDirectory "qrenderdoc-extension\install.ps1"

if (-not $SkipToolchain)
{
    & $toolSetup -PythonExecutable $PythonExecutable
}

if (-not $SkipExtension)
{
    $extensionArguments = @{}
    if (-not [string]::IsNullOrWhiteSpace($ExtensionDestinationRoot))
    {
        $extensionArguments["DestinationRoot"] = $ExtensionDestinationRoot
    }
    if (-not $NoForceExtension)
    {
        $extensionArguments["Force"] = $true
    }
    & $extensionSetup @extensionArguments
}

Write-Host "rmRenderer RenderDoc setup completed."
Write-Host "Next: build with xmake f -m debug --rdc_debug=y, then run renderdoc\capture-run.cmd."
