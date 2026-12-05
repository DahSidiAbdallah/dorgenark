# A measuring run on a COPY of the player's card (build\run\mc0-perf, made from
# disc\mc0 the first time): loads the Autosave and stands still, stats every
# 60 frames into C:\RGRecomp\test-shots\<Name>\err.log, GPU load sampled with
# nvidia-smi into gpu.txt. Never starts while the game is open.
#   perfrun.ps1 -Name tag [-Seconds 85] [-Visible] [-Exe path] [-Env @{K='V'}]
# Read it with tools\bench\abstats.py. Delete test-shots afterwards: screenshots
# (DQ8_GFX_SCREENSHOT_DIR) fill gigabytes.
param([string]$Name = "perf", [int]$Seconds = 85, [switch]$Visible,
      [string]$Exe = "C:\RGRecomp\recomp\build\game\src\roguegalaxy.exe", [hashtable]$Env = @{})
if (Get-Process roguegalaxy -ErrorAction SilentlyContinue) { "the game is open: not starting"; exit 1 }
$root = "C:\RGRecomp\recomp"
$out = "C:\RGRecomp\test-shots\$Name"
New-Item -ItemType Directory -Force $out | Out-Null
Get-ChildItem $out -ErrorAction SilentlyContinue | Remove-Item -Force -Recurse
$card = "$root\build\run\mc0-perf"
if (-not (Test-Path $card)) { Copy-Item "$root\disc\mc0" $card -Recurse }
Get-ChildItem Env:RG_*, Env:DQ8_* -ErrorAction SilentlyContinue | ForEach-Object { Remove-Item "Env:$($_.Name)" }
$env:RG_MC0_DIR = $card
$env:RG_SKIP_OPENING = "1"; $env:RG_ENCOUNTER_RATE = "0"; $env:RG_MUTE = "1"; $env:RG_INSTANT_RECAP = "1"
$env:RG_INPUT_CLOCK = "pad"
# Continue, the card, the Autosave row (the cursor starts on it), Yes, the recap.
$env:RG_INPUT = "300:CROSS:8,500:CROSS:8,700:CROSS:8,820:CROSS:8,1300:CROSS:8"
$env:DQ8_GFX_STATS_EVERY = "60"
# Never on screen unless -Visible: the window is created hidden (Dah 2026-12-05).
if (-not $Visible) { $env:DQ8_GFX_HIDDEN_WINDOW = "1" }
foreach ($k in $Env.Keys) { Set-Item "Env:$k" $Env[$k] }
$style = if ($Visible) { "Normal" } else { "Minimized" }
$p = Start-Process -FilePath $Exe -ArgumentList "disc\SCUS_974.90" -WorkingDirectory $root -PassThru -WindowStyle $style -RedirectStandardError "$out\err.log"
Start-Sleep 50
$g = Start-Process nvidia-smi -ArgumentList "--query-gpu=utilization.gpu,clocks.gr,temperature.gpu --format=csv,noheader -l 2" -NoNewWindow -PassThru -RedirectStandardOutput "$out\gpu.txt"
Start-Sleep ($Seconds - 50)
Stop-Process -Id $g.Id -Force -ErrorAction SilentlyContinue
Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
Start-Sleep 2
