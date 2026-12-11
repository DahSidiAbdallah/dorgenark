# One quiet feel run: the course given, nothing printed.  quiet.ps1 -Name tag -Course "..." [-Original] [-Extra @{}]
param([string]$Name, [string]$Course, [switch]$Original, [hashtable]$Extra = @{})
if (Get-Process | Where-Object { $_.ProcessName -match 'rogue' }) { 'GAME OPEN'; exit 1 }
$Extra.RG_INPUT = $Course
& "$PSScriptRoot\run_course.ps1" -Name $Name -Original:$Original -Extra $Extra *> $null
