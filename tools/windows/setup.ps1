<#
.SYNOPSIS
    Installs what psychic-ui needs to build on Windows, with winget.

.DESCRIPTION
    Visual Studio's Build Tools 2026 with the components listed in .vsconfig (clang-cl, CMake, Ninja, vcpkg, the Windows
    SDK) and Python 3.13. What is already there is left as it is, so it can be run again. An installation of Visual Studio
    2026 that has the components does as well as the Build Tools.

    The libraries aren't its business: vcpkg.json, FetchContent and the git submodules bring them.

.PARAMETER Doxygen
    Also installs Doxygen, for the `doc` target.

.PARAMETER Node
    Also installs Node.js, to run Prettier on the Markdown files (npx prettier@3 --write "**/*.md").

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File tools\windows\setup.ps1 -WhatIf

    Says what it would install, and installs nothing.
#>
[CmdletBinding(SupportsShouldProcess)]
param(
    [switch] $Doxygen,
    [switch] $Node
)

$ErrorActionPreference = 'Stop'

$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$config = Join-Path $root '.vsconfig'
$installer = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer'
$vswhere = Join-Path $installer 'vswhere.exe'
$buildTools = 'Microsoft.VisualStudio.Product.BuildTools'
$notFound = -1978335212 # winget's APPINSTALLER_CLI_ERROR_NO_APPLICATIONS_FOUND

# The workload isn't checked: the full Visual Studio has the components under another one
$components = @((Get-Content $config -Raw | ConvertFrom-Json).components | Where-Object { $_ -like '*.Component.*' })

if (-not (Get-Command winget -ErrorAction SilentlyContinue)) {
    throw 'winget is missing: install "App Installer" from the Microsoft Store.'
}

# The path of a Visual Studio 2026 or newer matching vswhere's arguments, or nothing
function Find-VisualStudio([string[]] $Arguments) {
    if (Test-Path $vswhere) {
        & $vswhere -latest -version '[18.0,)' -property installationPath @Arguments
    }
}

function Find-Toolchain {
    Find-VisualStudio (@('-products', '*', '-requires') + $components)
}

# Start-Process takes the command line as it is: Windows PowerShell drops the quotes inside a native command's arguments
function Install-BuildTools {
    $options = '--passive --wait --norestart'
    $existing = Find-VisualStudio @('-products', $buildTools)
    if ($existing) {
        if (-not $PSCmdlet.ShouldProcess($existing, 'Add the components of .vsconfig')) { return }
        $arguments = "modify --installPath `"$existing`" --config `"$config`" --passive --norestart"
        $process = Start-Process (Join-Path $installer 'setup.exe') $arguments -Verb RunAs -Wait -PassThru
    } else {
        if (-not $PSCmdlet.ShouldProcess('Microsoft.VisualStudio.BuildTools', 'winget install')) { return }
        $arguments = 'install --id Microsoft.VisualStudio.BuildTools --exact --source winget ' +
            "--override `"$options --config \`"$config\`"`""
        $process = Start-Process winget $arguments -NoNewWindow -Wait -PassThru
    }

    if (-not (Find-Toolchain)) {
        throw "The Build Tools still lack components of .vsconfig (the installer returned $($process.ExitCode))."
    }
    if ($process.ExitCode -eq 3010) {
        Write-Warning 'The Build Tools ask for a restart of Windows.'
    }
}

function Install-Package([string] $Id) {
    winget list --id $Id --exact --source winget --accept-source-agreements --disable-interactivity | Out-Null
    $listed = $LASTEXITCODE
    if ($listed -eq 0) {
        Write-Host "${Id}: already installed"
    } elseif ($listed -ne $notFound) {
        throw "winget couldn't tell whether $Id is installed (it returned $listed): try again."
    } elseif ($PSCmdlet.ShouldProcess($Id, 'winget install')) {
        winget install --id $Id --exact --source winget
        if ($LASTEXITCODE -ne 0) {
            throw "winget couldn't install $Id (it returned $LASTEXITCODE)."
        }
    }
}

$toolchain = Find-Toolchain
if ($toolchain) {
    Write-Host "Visual Studio: already has every component ($toolchain)"
} else {
    Install-BuildTools
}

Install-Package 'Python.Python.3.13'
if ($Doxygen) { Install-Package 'DimitriVanHeesch.Doxygen' }
if ($Node) { Install-Package 'OpenJS.NodeJS.LTS' }

Write-Host @'

Then, from the "x64 Native Tools Command Prompt" (a new one, for the PATH):
    git submodule update --init --recursive
    cmake --preset windows
    cmake --build --preset windows
    ctest --preset windows
'@
