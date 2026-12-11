# Measures what a client costs while it shows a YouTube page: CPU, memory and GPU of its whole process tree.
# Usage: powershell -File scripts\bench\compare.ps1 -Client boxtube|chrome|chrome-h264 -Page home|watch [-Video id] [-Seconds 60]
#   boxtube      build\desktop-x64\boxtube.exe [video]
#   chrome       a separate Chrome with youtube.com (scripts\bench\chrome-yt.mjs), the player asked for 1080p
#   chrome-h264  the same, VP9 and AV1 hidden from the page so it streams H.264 as BoxTube does here
#   mpv          the standalone mpv of the build playing a local file (-File, looped, -MpvArgs added), without Qt
# The window is put at 100,100 with -Width x -Height pixels (1600x1000). After the client has settled (Chrome: playing, no ad) it
# samples for -Seconds and appends one JSON line to -Out.
param(
  [ValidateSet("boxtube", "chrome", "chrome-h264", "mpv")][string]$Client = "boxtube",
  [ValidateSet("home", "watch")][string]$Page = "watch",
  [string]$Video = "aqz-KE-bpKQ",
  [int]$Settle = 20,
  [int]$Seconds = 60,
  [string]$Out = "",
  [string]$File = "",
  [string]$MpvArgs = "",
  [int]$Width = 1600,
  [int]$Height = 1000
)
$ErrorActionPreference = "Stop"
$root = Resolve-Path "$PSScriptRoot\..\.."
Set-Location $root
if (-not $Out) { $Out = "results\$(Get-Date -Format yyyy-MM-dd)\bench-desktop.jsonl" }
New-Item -ItemType Directory -Force (Split-Path $Out) | Out-Null
Add-Type -Name Win -Namespace Bench -MemberDefinition '[DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int w, int cx, uint f);'
$cores = [Environment]::ProcessorCount

function Get-Tree([int]$rootPid) {
  $all = Get-CimInstance Win32_Process -Property ProcessId, ParentProcessId
  $kids = @{}; foreach ($p in $all) { $kids[[int]$p.ParentProcessId] += @([int]$p.ProcessId) }
  $alive = @{}; foreach ($p in $all) { $alive[[int]$p.ProcessId] = $true }
  $out = @(); $todo = @($rootPid)
  while ($todo.Count) { $id = $todo[0]; $todo = $todo[1..$todo.Count]; if ($alive[$id] -and $out -notcontains $id) { $out += $id; $todo += @($kids[$id] | Where-Object { $_ -and $_ -ne $id }) } }
  return $out
}

# Start the client
$state = "build\work\bench-chrome-state.json"
$driver = $null
if ($Client -eq "boxtube") {
  $argList = @(); if ($Page -eq "watch") { $argList += $Video }
  $env:QT_FORCE_STDERR_LOGGING = "1"
  $proc = Start-Process -FilePath build\desktop-x64\boxtube.exe -ArgumentList $argList -RedirectStandardError build\work\bench-boxtube.log -PassThru
  $rootPid = $proc.Id
} elseif ($Client -eq "mpv") {
  $argList = @("--no-config", "--loop-file=inf", "--volume=0", "--force-window=yes") + @($MpvArgs -split " " | Where-Object { $_ }) + @("`"$((Resolve-Path $File).Path)`"")
  $proc = Start-Process -FilePath build\third_party\mpv-x64-build\mpv.exe -ArgumentList $argList -PassThru
  $rootPid = $proc.Id
} else {
  Remove-Item $state -ErrorAction SilentlyContinue
  $url = if ($Page -eq "watch") { "https://www.youtube.com/watch?v=$Video" } else { "https://www.youtube.com/" }
  $a = @("scripts/bench/chrome-yt.mjs", "--url", $url, "--state", $state)
  if ($Page -eq "watch") { $a += @("--quality", "hd1080") }
  if ($Client -eq "chrome-h264") { $a += "--h264" }
  $si = New-Object System.Diagnostics.ProcessStartInfo
  $si.FileName = "$root\tools\node\node.exe"; $si.Arguments = ($a -join " "); $si.UseShellExecute = $false; $si.RedirectStandardInput = $true
  $driver = [System.Diagnostics.Process]::Start($si)
  for ($i = 0; $i -lt 30 -and -not (Test-Path $state); $i++) { Start-Sleep 1 }
  if (-not (Test-Path $state)) { throw "Chrome did not start" }
  $rootPid = (Get-Content $state | ConvertFrom-Json).pid
}
"$Client $Page, root process $rootPid"

# Same window rectangle for both
for ($i = 0; $i -lt 20; $i++) { $h = (Get-Process -Id $rootPid).MainWindowHandle; if ($h -ne [IntPtr]::Zero) { break }; Start-Sleep 1 }
[Bench.Win]::SetWindowPos($h, [IntPtr]::Zero, 100, 100, $Width, $Height, 0x0004) | Out-Null   # SWP_NOZORDER

# Settle: BoxTube a fixed time; Chrome until it plays the asked quality with no ad
Start-Sleep $Settle
$info = $null
if ($Client -like "chrome*" -and $Page -eq "watch") {
  for ($i = 0; $i -lt 60; $i++) {
    $info = Get-Content $state | ConvertFrom-Json
    if ($info.frames -gt 0 -and -not $info.ad -and $info.quality -eq "hd1080" -and -not $info.paused) { break }
    Start-Sleep 2
  }
  Start-Sleep 8
  $info = Get-Content $state | ConvertFrom-Json
  "playing: $($info.codecs) $($info.resolution) ad=$($info.ad) paused=$($info.paused)"
}

# Sample
$first = @{}; $last = @{}; $samples = @()
$t0 = Get-Date
$dropped0 = if ($info) { $info.dropped } else { $null }; $frames0 = if ($info) { $info.frames } else { $null }
while (((Get-Date) - $t0).TotalSeconds -lt $Seconds) {
  $pids = Get-Tree $rootPid
  $procs = Get-Process -Id $pids -ErrorAction SilentlyContinue
  foreach ($p in $procs) { $c = $p.TotalProcessorTime.TotalSeconds; if (-not $first.ContainsKey($p.Id)) { $first[$p.Id] = $c }; $last[$p.Id] = $c }
  $keys = $pids | ForEach-Object { "pid_$($_)_" }
  $ctr = (Get-Counter -Counter '\GPU Engine(*)\Utilization Percentage', '\GPU Process Memory(*)\Dedicated Usage', '\GPU Process Memory(*)\Shared Usage' -ErrorAction SilentlyContinue).CounterSamples
  $mine = $ctr | Where-Object { $n = $_.InstanceName; $keys | Where-Object { $n.StartsWith($_) } }
  $eng = @{}; $ded = 0; $sha = 0
  foreach ($s in $mine) {
    if ($s.Path -like "*utilization percentage") { $t = ($s.InstanceName -split "engtype_")[1]; $eng[$t] += $s.CookedValue }
    elseif ($s.Path -like "*dedicated usage") { $ded += $s.CookedValue } else { $sha += $s.CookedValue }
  }
  $samples += [pscustomobject]@{
    t = ((Get-Date) - $t0).TotalSeconds; n = @($procs).Count
    priv = ($procs | Measure-Object PrivateMemorySize64 -Sum).Sum; ws = ($procs | Measure-Object WorkingSet64 -Sum).Sum
    gpu3d = [double]$eng["3D"]; decode = [double]$eng["VideoDecode"]; ded = $ded; shared = $sha
  }
}
$wall = ((Get-Date) - $t0).TotalSeconds
$cpu = 0; foreach ($k in $last.Keys) { $cpu += $last[$k] - $first[$k] }
$avg = { param($f) [math]::Round((($samples | Measure-Object $f -Average).Average), 1) }
$max = { param($f) [math]::Round((($samples | Measure-Object $f -Maximum).Maximum), 1) }
$MB = 1MB
$r = [ordered]@{
  at = (Get-Date -Format s); client = $(if ($Client -eq "mpv") { "mpv $MpvArgs".Trim() } else { $Client }); window = "$($Width)x$($Height)"; page = $Page; video = $(if ($Page -eq "watch") { $Video } else { $null }); seconds = [math]::Round($wall)
  cpu_core_pct = [math]::Round(100 * $cpu / $wall, 1); cpu_machine_pct = [math]::Round(100 * $cpu / $wall / $cores, 2)
  processes = & $max "n"
  private_mb = [math]::Round((($samples | Measure-Object priv -Average).Average) / $MB); private_mb_max = [math]::Round((($samples | Measure-Object priv -Maximum).Maximum) / $MB)
  working_set_mb = [math]::Round((($samples | Measure-Object ws -Average).Average) / $MB)
  gpu_3d_pct = & $avg "gpu3d"; gpu_decode_pct = & $avg "decode"
  gpu_dedicated_mb = [math]::Round((($samples | Measure-Object ded -Average).Average) / $MB); gpu_shared_mb = [math]::Round((($samples | Measure-Object shared -Average).Average) / $MB)
}
if ($Client -like "chrome*" -and $Page -eq "watch") {
  $end = Get-Content $state | ConvertFrom-Json
  $r.codecs = $end.codecs; $r.resolution = $end.resolution; $r.ad_seen = $end.ad
  if ($frames0 -ne $null) { $r.frames = $end.frames - $frames0; $r.dropped = $end.dropped - $dropped0 }
  $r.valid = ($r.frames -ge 50 * $wall) -and -not $end.error   # played through the whole window at about 60 frames/s
  if ($end.error) { $r.error = $end.error }
}
if ($Client -eq "boxtube" -and $Page -eq "watch") { $m = Get-Content build\work\bench-boxtube.log | Select-String "decoder: (.+)$" | Select-Object -Last 1; if ($m) { $r.decoder = $m.Matches[0].Groups[1].Value } }
$line = $r | ConvertTo-Json -Compress
Add-Content -Path $Out -Value $line -Encoding utf8
$line

# Stop what this script started
if ($driver) { $driver.StandardInput.Close(); if (-not $driver.WaitForExit(10000)) { $driver.Kill() } }
else { Stop-Process -Id $rootPid -Confirm:$false }
Start-Sleep 2
