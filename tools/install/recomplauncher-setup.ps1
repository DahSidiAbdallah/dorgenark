# Dorgenark: the setup step RecompLauncher runs (recomplauncher.json, prepare).
#
# Does what Install.bat does, without a window and without questions: the
# pinned build tools into toolchain\, then `python setup.py install` (verify
# the disc image, extract it into disc\, recompile, build). The launcher
# reads the lines printed here: "progress <0-1> <text>" moves its bar,
# "wrong-input game <reason>" sends the player back to pick another disc
# image, and on a failure it shows the last lines, so the reason comes last.
#
#   recomplauncher-setup.bat --iso=<disc image>
#
# The image is optional once disc\ holds the extracted disc: the launcher
# runs the step again without it (keeps_copy). It never moves or copies this
# folder, never makes a shortcut and never starts the game. Install.bat and
# install.ps1 are unchanged; their functions are dot-sourced from there.
#
# Windows PowerShell 5.1, so no newer syntax; plain ASCII.

$ErrorActionPreference = "Stop"
$LauncherIso = ""
foreach ($argument in $args) {
    if ("$argument".StartsWith("--iso=")) { $LauncherIso = "$argument".Substring(6) }
}

# install.ps1's settings and functions only: dot-sourced, it does not run.
. (Join-Path $PSScriptRoot "install.ps1")

$StampFile = Join-Path $Root "build\recomplauncher-build.txt"

function Write-LauncherProgress([double]$Fraction, [string]$Text) {
    Write-Host ("progress {0} {1}" -f $Fraction.ToString("0.##", [Globalization.CultureInfo]::InvariantCulture), $Text)
}

function Stop-WrongDisc([string]$Reason) {
    Write-Host "wrong-input game $Reason"
    exit 1
}

# What this release is: REVISION in a release zip (source_zip.py); a clone has none.
function Get-Revision {
    $file = Join-Path $Root "REVISION"
    if (Test-Path -LiteralPath $file) { return (Get-Content -LiteralPath $file -Raw).Trim() }
    return ""
}

function Main-Launcher {
    try { [Console]::OutputEncoding = New-Object System.Text.UTF8Encoding($false) } catch { }
    if (-not (Test-Path -LiteralPath (Join-Path $Root "setup.py"))) {
        Stop-Install "setup.py is missing from the game's folder: the download is incomplete. Remove the game and add it again."
    }
    if (-not [Environment]::Is64BitOperatingSystem) { Stop-Install "The game needs 64-bit Windows 10 or later." }

    $revision = Get-Revision
    $game = Join-Path $Root "Dorgenark.exe"
    if ($revision -and (Test-Path -LiteralPath $game) -and (Test-Path -LiteralPath $StampFile) -and
        ((Get-Content -LiteralPath $StampFile -Raw).Trim() -eq $revision)) {
        Write-LauncherProgress 1 "Already built"
        exit 0
    }

    $problem = Get-PathProblem $Root
    if ($problem) {
        Stop-Install ("The game's folder cannot hold its build: $problem. " +
            "In RecompLauncher, choose a library folder on this PC's own drive, outside OneDrive, such as C:\Games, and add the game again.")
    }

    $hashes = Get-Content -LiteralPath (Join-Path $Root "config\SCUS_974.90\hashes.json") -Raw | ConvertFrom-Json
    $extracted = (Test-Path -LiteralPath (Join-Path $Root "disc\manifest.json")) -and
        (Test-Path -LiteralPath (Join-Path $Root "disc\$($hashes.elf)"))
    if (-not $extracted) {
        Write-LauncherProgress 0 "Checking your disc image"
        if (-not $LauncherIso) { Stop-WrongDisc "The game needs your disc image again to finish its setup." }
        if (-not (Test-Path -LiteralPath $LauncherIso -PathType Leaf)) { Stop-WrongDisc "There is no file $LauncherIso." }
        $size = (Get-Item -LiteralPath $LauncherIso).Length
        if ($size -ne $hashes.iso.size) {
            Stop-WrongDisc ("This is not the disc image the game supports: the USA disc (SCUS-97490) is " +
                "$($hashes.iso.size) bytes as an uncompressed .iso, this file is $size.")
        }
    }

    $needGB = 9
    if (-not $extracted) { $needGB += 7 }
    $freeGB = [math]::Floor((New-Object System.IO.DriveInfo((Get-Drive $Root))).AvailableFreeSpace / 1GB)
    if ($freeGB -lt $needGB) {
        Stop-Install "The drive has $freeGB GB free; building the game needs about $needGB GB. Free some space and try again."
    }

    # The build tools see the folder by a short name when its own is long or has
    # spaces or letters of any language; removed when the build ends (exit runs
    # the finally too).
    $shortName = Enter-ShortName
    if ($ShortNameProblem) {
        Stop-Install ("The game's folder cannot hold its build: $ShortNameProblem. " +
            "In RecompLauncher, choose a library folder with a short path without spaces, such as C:\Games, and add the game again.")
    }
    try {
        Write-LauncherProgress 0.02 "Getting the build tools"
        New-Item -ItemType Directory -Force -Path $Downloads | Out-Null
        $count = 0
        foreach ($tool in $Tools) {
            Write-LauncherProgress (0.02 + 0.08 * $count / $Tools.Count) "Getting $($tool.Label)"
            Install-Tool $tool
            $count++
        }
        Invoke-Patiently "delete $Downloads" { if (Test-Path -LiteralPath $Downloads) { Remove-Item -LiteralPath $Downloads -Recurse -Force } } -Optional
        $python = Join-Path $ToolDir "python\python.exe"
        Set-BuildEnvironment

        if (-not (Test-Path -LiteralPath (Join-Path $Root "thirdparty\PS2Recomp\CMakeLists.txt")) -or
            -not (Test-Path -LiteralPath (Join-Path $Root "thirdparty\imgui\imgui.h"))) {
            if (-not (Test-Path -LiteralPath (Join-Path $Root ".git"))) {
                Stop-Install "thirdparty\PS2Recomp or thirdparty\imgui is empty: the download is incomplete. Remove the game and add it again."
            }
            Write-LauncherProgress 0.1 "Getting the framework's source"
            & git -C $BuildRoot submodule update --init --recursive
            if ($LASTEXITCODE -ne 0) { Stop-Install "Fetching the git submodules failed." }
        }

        # Gone while the build runs: a stopped build never counts as done.
        if (Test-Path -LiteralPath $StampFile) { Remove-Item -LiteralPath $StampFile -Force }

        Write-LauncherProgress 0.1 "Building the game (20 minutes to an hour)"
        $log = Join-Path $Root "install.log"
        $arguments = @("-u", (Join-Path $BuildRoot "setup.py"), "install")
        if ($LauncherIso -and -not $extracted) { $arguments += @("--iso", $LauncherIso) }
        $writer = New-Object System.IO.StreamWriter($log, $false, (New-Object System.Text.UTF8Encoding($false)))
        $writer.AutoFlush = $true
        # setup.py's stage lines ("== ...") move the bar; the rest goes to install.log.
        $stages = @(
            @{ Match = "^== verify"; At = 0.12; Text = "Checking your disc image" },
            @{ Match = "^== extract"; At = 0.15; Text = "Extracting your disc image" },
            @{ Match = "^== (patches/ps2recomp|configure build/tools|build ps2_recomp)"; At = 0.25; Text = "Building the recompiler" },
            @{ Match = "^== recompile"; At = 0.35; Text = "Translating the game's code" },
            @{ Match = "^== (configure build/game|build the game)"; At = 0.6; Text = "Building the game" }
        )
        $last = 0.1
        $ErrorActionPreference = "Continue"
        Push-Location -LiteralPath $BuildRoot
        try {
            & $python @arguments 2>&1 | ForEach-Object {
                $line = "$_"
                $writer.WriteLine($line)
                foreach ($stage in $stages) {
                    if ($stage.At -gt $last -and $line -match $stage.Match) {
                        $last = $stage.At
                        Write-LauncherProgress $stage.At $stage.Text
                        break
                    }
                }
            }
            $code = $LASTEXITCODE
        } finally {
            Pop-Location
            $writer.Close()
        }
        $ErrorActionPreference = "Stop"

        if ($code -ne 0 -or -not (Test-Path -LiteralPath $game)) {
            $lines = @(Get-Content -LiteralPath $log -Tail 8)
            foreach ($line in $lines) { Write-Host $line }
            $hint = ""
            $text = Get-Content -LiteralPath $log -Raw
            if ($text -match "No such file or directory|is not recognized|Access is denied") {
                $hint = " A build tool went missing or was blocked: an antivirus may have quarantined it (restore it, or allow $ToolDir)."
            }
            if ($text -match "the dump is not the one this project supports") {
                Stop-WrongDisc "This disc image is not the USA Rogue Galaxy disc (SCUS-97490) the game supports."
            }
            Stop-Install "The build stopped (code $code).$hint The full output is in $log. Run the setup again to continue from where it stopped."
        }
    } finally {
        Remove-ShortName $shortName
    }

    # Written only now, after the build: what was built ("local" for a clone).
    $built = $revision
    if (-not $built) { $built = "local" }
    Set-Content -LiteralPath $StampFile -Value $built -Encoding Ascii
    Write-LauncherProgress 1 "Built"
    exit 0
}

Main-Launcher
