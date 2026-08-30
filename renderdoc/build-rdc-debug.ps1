[CmdletBinding()]
param(
    [ValidateSet("debug", "release")]
    [string]$Mode = "debug",

    [string]$RenderDocDirectory = "C:\Program Files\RenderDoc",

    [string]$Target = "rmRenderer",

    [switch]$ConfigureOnly
)

$ErrorActionPreference = "Stop"

$rdcWorkspaceDirectory = (Resolve-Path -LiteralPath $PSScriptRoot).Path
$repositoryRoot = (Resolve-Path -LiteralPath (Join-Path $rdcWorkspaceDirectory "..")).Path
$renderDocPath = [System.IO.Path]::GetFullPath($RenderDocDirectory)
$renderDocHeader = Join-Path $renderDocPath "renderdoc_app.h"
if (-not (Test-Path -LiteralPath $renderDocHeader -PathType Leaf))
{
    throw "RenderDoc App API header is unavailable: $renderDocHeader"
}

$env:RENDERDOC_DIR = $renderDocPath
Push-Location $repositoryRoot
try
{
    & xmake f -m $Mode --rdc_debug=y
    if ($LASTEXITCODE -ne 0)
    {
        throw "xmake configuration failed."
    }
    if (-not $ConfigureOnly)
    {
        & xmake build $Target
        if ($LASTEXITCODE -ne 0)
        {
            throw "xmake build failed for target '$Target'."
        }
    }
}
finally
{
    Pop-Location
}
