# The feel course: a hidden run from the test save that pushes the stick, turns round,
# jumps standing and running, sprints and walks, logging the leader every frame.
#   run_course.ps1 -Name tag [-Original] [-Shots]
# -Original measures the game's own movement (RG_FEEL_ORIGINAL); -Shots also saves a
# frame every 2 game frames through the course for a picture strip.
param([string]$Name = "feel", [switch]$Original, [switch]$Shots, [hashtable]$Extra = @{})
$course = "300:CROSS:8,500:CROSS:8,700:CROSS:8,820:CROSS:8,1300:CROSS:8," +
          "3400:LUP:90,3560:LDOWN:90,3720:LRIGHT:60,3850:CIRCLE:6," +
          "3980:LUP:41,4021:LUP+CIRCLE:6,4028:LUP:50,4150:R2+LUP:90,4320:LUP:8,4400:L2+LUP:60"
$envs = @{ RG_MOVE_PROBE = '1'; DQ8_GFX_HIDDEN_WINDOW = '1'; RG_INPUT = $course }
if ($Original) { $envs.RG_FEEL_ORIGINAL = '1' }
if ($Shots) {
    $envs.DQ8_GFX_SCREENSHOT_DIR = "C:\RGRecomp\test-shots\$Name"
    $envs.DQ8_GFX_SCREENSHOT_FROM = '5400'; $envs.DQ8_GFX_SCREENSHOT_EVERY = '2'; $envs.DQ8_GFX_SCREENSHOT_UNTIL = '7300'
}
foreach ($k in $Extra.Keys) { $envs[$k] = $Extra[$k] }
& "$PSScriptRoot\..\bench\perfrun.ps1" -Name $Name -Seconds 100 -Env $envs | Out-Null
