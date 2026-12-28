# SPDX-License-Identifier: GPL-2.0-or-later
<#
.SYNOPSIS
  Makes a folder to try the launcher in: this checkout, an installed Project Tiger release's third-party programs, and your own builds.
.DESCRIPTION
  It has the shape of a release (README.md, "The folder it lives in"), so the launcher in it needs no setting but the game's folder. It is no
  release: nothing is pinned or signed, and it is not to be passed on. Reads -Release and never writes there. Fetches nothing.

    pwsh launcher/tools/Make-TryFolder.ps1 -Release <unpacked Project Tiger release> -Runner <d1native.exe> -Servers <folder> -Launcher <the launcher's exe> -Out <new folder>

  -OpenXrLoader  openxr_loader.dll (default: the one beside -Runner)
  -Numpy         a folder with numpy in it, for the release's Python (its site-packages): made for that Python's version. Without it nobody of the AI
                 players comes, and the launcher says so
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Release,
    [Parameter(Mandatory)][string]$Runner,
    [Parameter(Mandatory)][string]$Servers,
    [Parameter(Mandatory)][string]$Launcher,
    [Parameter(Mandatory)][string]$Out,
    [string]$OpenXrLoader,
    [string]$Numpy
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
if (-not $OpenXrLoader) { $OpenXrLoader = Join-Path (Split-Path $Runner) 'openxr_loader.dll' }
foreach ($p in $Release, $Runner, $Servers, $Launcher, $OpenXrLoader) { if (-not (Test-Path -LiteralPath $p)) { throw "missing: $p" } }
if ((Test-Path -LiteralPath $Out) -and @(Get-ChildItem -LiteralPath $Out -Force).Count) { throw "$Out is not empty" }

# The checkout as git knows it: what is tracked, and what is new and not ignored. No build output, no notes of the lab's runs.
$n = 0
foreach ($rel in ((& git -C $repo -c core.quotepath=off ls-files -z -c -o --exclude-standard) -join "`n") -split "`0") {
    if (-not $rel -or $rel -match '^(emulator|website|\.github)/') { continue }
    $from = Join-Path $repo $rel
    if (-not (Test-Path -LiteralPath $from -PathType Leaf)) { continue }
    $to = Join-Path $Out $rel
    [IO.Directory]::CreateDirectory((Split-Path $to)) | Out-Null
    [IO.File]::Copy($from, $to)
    $n++
}
"$n files of the checkout"

foreach ($d in 'bin\pwsh', 'bin\node', 'bin\python', 'third-party') {
    if (Test-Path -LiteralPath (Join-Path $Release $d)) {
        [IO.Directory]::CreateDirectory((Split-Path (Join-Path $Out $d))) | Out-Null
        Copy-Item -LiteralPath (Join-Path $Release $d) -Destination (Join-Path $Out $d) -Recurse
    }
}
$native = Join-Path $Out 'bin\native'
[IO.Directory]::CreateDirectory($native) | Out-Null
foreach ($f in 'SDL3.dll', 'libssl-3.dll', 'libcrypto-3.dll', 'LICENSE.txt') { Copy-Item -LiteralPath (Join-Path $Release "bin\native\$f") -Destination $native }
Copy-Item -LiteralPath (Join-Path $repo 'mods') -Destination (Join-Path $native 'mods') -Recurse
Copy-Item -LiteralPath $Runner -Destination (Join-Path $native 'shadPS4.exe')   # the name the release's scripts look for
Copy-Item -LiteralPath $OpenXrLoader -Destination (Join-Path $native 'openxr_loader.dll')
$bin = Join-Path $Out 'bin\servers'
[IO.Directory]::CreateDirectory($bin) | Out-Null
foreach ($s in 'd1-responder', 'd1-activity-host', 'shadnet-server', 'd1-oracle', 'd1-pkg', 'd1-world-geometry') { Copy-Item -LiteralPath (Join-Path $Servers "$s.exe") -Destination $bin }   # no d1-relay: it leads to other servers
Copy-Item -LiteralPath $Launcher -Destination $Out

# The release's Python looks only where its ._pth file says. The AI players' own folders go in there, and a place for numpy.
$pth = @(Get-ChildItem -LiteralPath (Join-Path $Out 'bin\python') -Filter 'python*._pth')[0]
$lines = @(Get-Content -LiteralPath $pth.FullName) + 'Lib\site-packages' + ('bodylab', 'lab', 'director' | ForEach-Object { "..\..\lab\crucible-bots\$_" })
[IO.File]::WriteAllLines($pth.FullName, $lines)
if ($Numpy) {
    $site = Join-Path $Out 'bin\python\Lib\site-packages'
    [IO.Directory]::CreateDirectory($site) | Out-Null
    foreach ($d in Get-ChildItem -LiteralPath $Numpy -Directory -Filter 'numpy*') { Copy-Item -LiteralPath $d.FullName -Destination $site -Recurse }
}
[IO.File]::WriteAllLines((Join-Path $Out 'RELEASE.txt'), @('A folder to try the launcher in. Not a release: do not pass it on.', "Third-party programs from: $(@(Get-Content -LiteralPath (Join-Path $Release 'RELEASE.txt') -TotalCount 1)[0])"))
"ready: $Out"
