[CmdletBinding()]
param(
    [string]$PythonExecutable = "python"
)

$ErrorActionPreference = "Stop"

$toolDirectory = Split-Path -Parent $MyInvocation.MyCommand.Path
$renderdocDirectory = (Resolve-Path -LiteralPath (Join-Path $toolDirectory "..")).Path
$repositoryRoot = (Resolve-Path -LiteralPath (Join-Path $renderdocDirectory "..")).Path
$rdcCliDirectory = Join-Path $renderdocDirectory "rdc-cli"

if (-not (Test-Path -LiteralPath (Join-Path $rdcCliDirectory "pyproject.toml")))
{
    throw "rdc-cli submodule is unavailable. Run git submodule update --init --recursive first."
}

$pythonIdentity = & $PythonExecutable -c "import platform,sys; print(f'{sys.implementation.name}|{sys.version_info.major}.{sys.version_info.minor}|{platform.architecture()[0]}')"
if ($LASTEXITCODE -ne 0)
{
    throw "Unable to execute Python through '$PythonExecutable'."
}

if ($pythonIdentity.Trim() -ne "cpython|3.13|64bit")
{
    throw "Expected CPython 3.13 x64, found '$pythonIdentity'."
}

$venvDirectory = Join-Path $renderdocDirectory ".venv"
$venvPython = Join-Path $venvDirectory "Scripts\python.exe"
$rdcExecutable = Join-Path $venvDirectory "Scripts\rdc.exe"
$runtimeDirectory = Join-Path $renderdocDirectory "runtime-v1.45-cp313-x64"
$buildDirectory = Join-Path $renderdocDirectory "build-v1.45-cp313-x64"
$toolEntry = Join-Path $toolDirectory "rdc_tool.py"

if (-not (Test-Path -LiteralPath $venvPython))
{
    & $PythonExecutable -m venv $venvDirectory
    if ($LASTEXITCODE -ne 0)
    {
        throw "Failed to create RenderDoc Python environment."
    }
}

$expectedRdcSource = (Resolve-Path -LiteralPath (Join-Path $rdcCliDirectory "src\rdc")).Path
$installedRdcSource = & $venvPython -c "import pathlib,rdc; print(pathlib.Path(rdc.__file__).resolve().parent)" 2>$null
$rdcEnvironmentReady = $LASTEXITCODE -eq 0 `
    -and (Test-Path -LiteralPath $rdcExecutable) `
    -and $installedRdcSource.Trim() -eq $expectedRdcSource

if (-not $rdcEnvironmentReady)
{
    & $venvPython -m pip install -e "${rdcCliDirectory}[dev]"
    if ($LASTEXITCODE -ne 0)
    {
        throw "Failed to install the project rdc-cli fork."
    }
}

& $rdcExecutable setup-renderdoc $runtimeDirectory `
    --build-dir $buildDirectory `
    --version v1.45
if ($LASTEXITCODE -ne 0)
{
    throw "Failed to prepare the RenderDoc 1.45 native replay runtime."
}

& $venvPython $toolEntry doctor
if ($LASTEXITCODE -ne 0)
{
    throw "RenderDoc wrapper doctor did not report a ready environment."
}
