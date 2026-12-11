# A hidden battle from the bench card: walks till one starts, then a fixed script counted
# from its first frame (lock on, strafe left and right, one blow then move, a full string
# then move, twice).  battle.ps1 -Name tag [-Original] [-Extra @{}]
param([string]$Name, [switch]$Original, [hashtable]$Extra = @{})
$e = @{ RG_MC0_DIR = 'C:\RGRecomp\recomp\build\run\mc0-feel'; RG_ENCOUNTER_RATE = '3000'; RG_UNHURT = '1'; RG_BATTLE_INPUT = "90:UP:4,150:LLEFT:50,200:LRIGHT:50,250:LUP:20,330:CROSS:4,338:LLEFT:80,440:CROSS:4,458:CROSS:4,476:CROSS:4,494:CROSS:4,512:CROSS:4,530:CROSS:4,540:LLEFT:90,680:UP:4,700:LLEFT:50,750:LRIGHT:50,830:CROSS:4,838:LLEFT:80,940:CROSS:4,958:CROSS:4,976:CROSS:4,994:CROSS:4,1012:CROSS:4,1030:CROSS:4,1040:LLEFT:90" }
if (Test-Path $e.RG_MC0_DIR) { Remove-Item -Recurse -Force $e.RG_MC0_DIR }
Copy-Item 'C:\RGRecomp\recomp\build\run\mc0-bench' $e.RG_MC0_DIR -Recurse
if ($Original) { $e.RG_MORE_COMBOS = '0' }
foreach ($k in $Extra.Keys) { $e[$k] = $Extra[$k] }
& "$PSScriptRoot\quiet.ps1" -Name $Name -Original:$Original -Extra $e -Course "300:CROSS:8,500:CROSS:8,700:CROSS:8,820:CROSS:8,1300:CROSS:8,2600:LDOWN:350,2960:LLEFT:300,3270:LDOWN:300,3600:LUP:300,3910:LRIGHT:300"
