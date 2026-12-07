param([string]$Exe, [string[]]$ExeArgs)
$p = Start-Process -FilePath $Exe -ArgumentList $ExeArgs -PassThru -NoNewWindow
Start-Sleep -Milliseconds 2500
$p.Refresh()
"{0}: workingSet={1:N2} MB privateBytes={2:N2} MB" -f (Split-Path $Exe -Leaf), ($p.WorkingSet64/1MB), ($p.PrivateMemorySize64/1MB)
$p.WaitForExit()
