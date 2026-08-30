[CmdletBinding()]
param(
    [string]$DestinationRoot,
    [switch]$Force
)

$ErrorActionPreference = "Stop"

$extensionRoot = (Resolve-Path -LiteralPath $PSScriptRoot).Path
$source = Join-Path $extensionRoot "rmrenderer_rdc_debug"
if (-not (Test-Path -LiteralPath (Join-Path $source "extension.json")))
{
    throw "rmRenderer qrenderdoc extension source is incomplete: $source"
}

if ([string]::IsNullOrWhiteSpace($DestinationRoot))
{
    if ([string]::IsNullOrWhiteSpace($env:APPDATA))
    {
        throw "APPDATA is unavailable; pass -DestinationRoot explicitly."
    }
    $DestinationRoot = Join-Path $env:APPDATA "qrenderdoc\extensions"
}

$destinationRootPath = [System.IO.Path]::GetFullPath($DestinationRoot)
$destination = Join-Path $destinationRootPath "rmrenderer_rdc_debug"
New-Item -ItemType Directory -Path $destinationRootPath -Force | Out-Null

if (Test-Path -LiteralPath $destination)
{
    if (-not $Force)
    {
        throw "Extension already exists at $destination. Re-run with -Force to replace it."
    }

    $backup = "${destination}.backup.$([DateTime]::UtcNow.ToString('yyyyMMddHHmmss'))"
    Move-Item -LiteralPath $destination -Destination $backup
    Write-Host "Previous extension moved to $backup"
}

Copy-Item -LiteralPath $source -Destination $destination -Recurse
Write-Host "Installed rmRenderer RDC Debug extension to $destination"
Write-Host "Load it from RenderDoc: Tools -> Manage Extensions."
