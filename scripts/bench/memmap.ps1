# What a process's memory is made of: committed bytes by kind (private, mapped files, program images), private
# allocations by size, the largest of them with their protection (0x404 = write-combined: graphics driver), and the
# largest mapped files.
# Usage: powershell -File scripts\bench\memmap.ps1 -Id <pid> [-Top 25]
param([Parameter(Mandatory)][int]$Id, [int]$Top = 25)
. "$PSScriptRoot\memmap-lib.ps1"
$p = Get-Process -Id $Id
$blocks = [MemMap]::Scan($Id)
$MB = 1MB
"{0} pid {1}: private bytes {2:N0} MB, working set {3:N0} MB, threads {4}, handles {5}" -f $p.Name, $Id, ($p.PrivateMemorySize64 / $MB), ($p.WorkingSet64 / $MB), $p.Threads.Count, $p.HandleCount
""
"Committed and resident by kind (MB):"
$blocks | Group-Object Kind | ForEach-Object { "  {0,-8} {1,8:N1} committed {2,8:N1} resident  in {3} allocations" -f $_.Name, (($_.Group | Measure-Object Committed -Sum).Sum / $MB), (($_.Group | Measure-Object Resident -Sum).Sum / $MB), $_.Count }
""
"Private allocations by size (MB committed):"
$priv = $blocks | Where-Object Kind -eq "private"
foreach ($r in @(@(0, 64KB), @(64KB, 1MB), @(1MB, 4MB), @(4MB, 16MB), @(16MB, 1TB))) {
  $g = $priv | Where-Object { $_.Committed -gt $r[0] -and $_.Committed -le $r[1] }
  "  {0,6} - {1,-6} {2,8:N1} MB in {3} allocations" -f ("{0}K" -f ($r[0] / 1KB)), $(if ($r[1] -ge 1TB) { "more" } else { "{0}K" -f ($r[1] / 1KB) }), (($g | Measure-Object Committed -Sum).Sum / $MB), @($g).Count
}
""
"Largest private allocations:"
$priv | Sort-Object Committed -Descending | Select-Object -First $Top | ForEach-Object { "  0x{0:X12} {1,8:N2} MB committed, {2,8:N1} MB reserved, protect 0x{3:X}" -f $_.Base, ($_.Committed / $MB), ($_.Reserved / $MB), $_.Protect }
""
"Largest mapped files (committed, resident):"
$blocks | Where-Object Kind -eq "mapped" | Sort-Object Committed -Descending | Select-Object -First 12 | ForEach-Object { "  {0,8:N1} MB {1,7:N2} MB {2}" -f ($_.Committed / $MB), ($_.Resident / $MB), $(if ($_.File) { Split-Path $_.File -Leaf } else { "(section)" }) }
""
$fonts = $blocks | Where-Object { $_.Kind -eq "mapped" -and $_.File -match "\\Fonts\\|FontCache" }
"Font files: {0} mapped, {1:N1} MB committed, {2:N1} MB resident" -f @($fonts).Count, (($fonts | Measure-Object Committed -Sum).Sum / $MB), (($fonts | Measure-Object Resident -Sum).Sum / $MB)
