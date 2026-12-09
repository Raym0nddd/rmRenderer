[CmdletBinding()]
param(
    [ValidateSet('All', 'Blender', 'Falcor', 'Filament')]
    [string]$Renderer = 'All',
    [switch]$BuildFalcor
)

$ErrorActionPreference = 'Stop'

function Invoke-CheckedCommand {
    param([string]$Program, [string[]]$Arguments)

    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Program failed with exit code $LASTEXITCODE ($($Arguments[0]))."
    }
}

function Install-RendererArchive {
    param([string]$Name, $Distribution, [string]$CacheDirectory)

    $installRoot = Join-Path $CacheDirectory $Name.ToLowerInvariant()
    $installPath = Join-Path $installRoot $Distribution.version
    New-Item -ItemType Directory -Path $installPath -Force | Out-Null
    $archive = Join-Path $installPath 'release.archive'
    $payload = Join-Path $installPath 'payload'
    $checksumPath = Join-Path $installPath 'installed.sha256'
    $lockPath = Join-Path $installPath 'setup.lock'
    $installLock = [IO.File]::Open($lockPath, 'OpenOrCreate', 'ReadWrite', 'None')
    try {
        $installedChecksum = if (Test-Path -LiteralPath $checksumPath -PathType Leaf) {
            Get-Content -LiteralPath $checksumPath -TotalCount 1
        }
        if ($installedChecksum -ne $Distribution.sha256) {
            $archiveHash = if (Test-Path -LiteralPath $archive -PathType Leaf) {
                (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash
            }
            if ($archiveHash -ne $Distribution.sha256) {
                Write-Host "Downloading $Name $($Distribution.version) ..."
                Invoke-CheckedCommand 'curl.exe' @('--fail', '--location', '--http1.1', '--silent', '--show-error', '--continue-at', '-', '--connect-timeout', '30', '--speed-limit', '1024', '--speed-time', '240', '--output', $archive, $Distribution.url)
                $archiveHash = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash
                if ($archiveHash -ne $Distribution.sha256) {
                    Remove-Item -LiteralPath $archive
                    throw "$Name archive SHA-256 mismatch. Expected $($Distribution.sha256), got $archiveHash."
                }
            }

            Write-Host "Extracting verified $Name archive ..."
            New-Item -ItemType Directory -Path $payload -Force | Out-Null
            Invoke-CheckedCommand 'tar.exe' @('-xf', $archive, '-C', $payload)
        }

        $executable = Join-Path $payload $Distribution.executable
        if (!(Test-Path -LiteralPath $executable -PathType Leaf)) {
            $roots = @(Get-ChildItem -LiteralPath $payload -Directory | Where-Object {
                Test-Path -LiteralPath (Join-Path $_.FullName $Distribution.executable) -PathType Leaf
            })
            if ($roots.Count -ne 1) {
                throw "Expected a unique $($Distribution.executable) in $payload."
            }
            $executable = Join-Path $roots[0].FullName $Distribution.executable
        }

        if ($installedChecksum -ne $Distribution.sha256) {
            Set-Content -LiteralPath $checksumPath -Encoding ASCII -Value $Distribution.sha256
        }
    }
    finally {
        $installLock.Dispose()
    }
    Write-Host "$Name executable: $executable"
    return $executable
}

function Assert-BlenderVersion {
    param([string]$Executable, [string]$Version)

    $versionOutput = @(& $Executable --version)
    $versionPattern = '^Blender ' + [regex]::Escape($Version) + '(\s|$)'
    if ($LASTEXITCODE -ne 0 -or $versionOutput[0] -notmatch $versionPattern) {
        throw "The cached executable did not report Blender ${Version}: $Executable"
    }
    Write-Host $versionOutput[0]
}

function Assert-FalcorCommit {
    param([string]$Checkout, [string]$Commit)

    if (!(Test-Path -LiteralPath (Join-Path $Checkout '.git'))) {
        throw "Falcor cache is not a Git checkout: $Checkout"
    }
    $gitDirectory = $Checkout.Replace('\', '/')
    $head = & git -c "safe.directory=$gitDirectory" -C $Checkout rev-parse --verify HEAD
    if ($LASTEXITCODE -ne 0 -or $head -ne $Commit) {
        throw "Expected Falcor commit $Commit at $Checkout."
    }
}

function Install-Falcor {
    param($Falcor, [string]$CacheDirectory, [switch]$Build)

    $installRoot = Join-Path $CacheDirectory 'falcor'
    $checkout = Join-Path $installRoot $Falcor.commit
    if (!(Test-Path -LiteralPath $checkout)) {
        New-Item -ItemType Directory -Path $installRoot -Force | Out-Null
        Write-Host "Fetching Falcor $($Falcor.tag) ..."
        Invoke-CheckedCommand 'git' @('-c', 'http.version=HTTP/1.1', 'clone', '--config', 'core.longpaths=true', '--depth', '1', '--branch', $Falcor.tag, '--', $Falcor.repository, $checkout)
    }

    Assert-FalcorCommit $checkout $Falcor.commit
    Write-Host "Falcor source: $checkout"

    if ($Build) {
        $previousPackmanRoot = $env:PM_PACKAGES_ROOT
        $packmanRoot = Join-Path $CacheDirectory 'packman'
        New-Item -ItemType Directory -Path $packmanRoot -Force | Out-Null
        Push-Location -LiteralPath $checkout
        try {
            $env:PM_PACKAGES_ROOT = $packmanRoot
            $gitDirectory = $checkout.Replace('\', '/')
            $sourceChanges = & git -c "safe.directory=$gitDirectory" status --porcelain --untracked-files=no --ignore-submodules=all
            if ($LASTEXITCODE -ne 0 -or $sourceChanges) {
                throw "Falcor has tracked changes or its Git status is unavailable at $checkout."
            }
            Invoke-CheckedCommand 'git' @('-c', "safe.directory=$gitDirectory", '-c', 'http.version=HTTP/1.1', '-c', 'core.longpaths=true', 'submodule', 'update', '--init', '--recursive', '--depth', '1', '--jobs', '6')
            $dependencyChanges = & git -c "safe.directory=$gitDirectory" status --porcelain --untracked-files=no --ignore-submodules=untracked
            if ($LASTEXITCODE -ne 0 -or $dependencyChanges) {
                throw "Falcor source or submodules have tracked changes at $checkout."
            }
            Invoke-CheckedCommand 'cmake' @('--preset', $Falcor.cmakePreset, "-DCMAKE_SYSTEM_VERSION=$($Falcor.windowsSdk)")
            $buildDirectory = Join-Path 'build' $Falcor.cmakePreset
            Invoke-CheckedCommand 'cmake' @('--build', $buildDirectory, '--config', $Falcor.configuration, '--target', 'Mogwai', '--parallel')
            $mogwai = Join-Path $buildDirectory "bin/$($Falcor.configuration)/Mogwai.exe"
            if (!(Test-Path -LiteralPath $mogwai -PathType Leaf)) {
                throw "The Falcor build did not produce $mogwai."
            }
            Write-Host "Mogwai executable: $((Resolve-Path -LiteralPath $mogwai).ProviderPath)"
        }
        finally {
            $env:PM_PACKAGES_ROOT = $previousPackmanRoot
            Pop-Location
        }
    }
}

if (!$IsWindows -and $env:OS -ne 'Windows_NT') {
    throw 'Verify setup currently provides Windows x64 renderer dependencies.'
}
if ($BuildFalcor -and $Renderer -notin @('All', 'Falcor')) {
    throw '-BuildFalcor requires -Renderer All or Falcor.'
}

$rendererLock = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'renderers.lock.json') -Encoding UTF8 -Raw | ConvertFrom-Json
$cacheDirectory = Join-Path $PSScriptRoot '.cache'
New-Item -ItemType Directory -Path $cacheDirectory -Force | Out-Null

if ($Renderer -in @('All', 'Blender')) {
    $blenderExecutable = Install-RendererArchive 'Blender' $rendererLock.blender $cacheDirectory
    Assert-BlenderVersion $blenderExecutable $rendererLock.blender.version
}
if ($Renderer -in @('All', 'Falcor')) {
    Install-Falcor $rendererLock.falcor $cacheDirectory -Build:$BuildFalcor
}
if ($Renderer -in @('All', 'Filament')) {
    Install-RendererArchive 'Filament' $rendererLock.filament $cacheDirectory | Out-Null
}
