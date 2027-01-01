# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
# How much computer a game needs, measured: its program run as fast as it goes, in a window, with made-up play, and the time taken
# between pictures at fixed frames. The launcher shows the result as low, medium or high.
#   measure.ps1 -Programs FOLDER -Out FOLDER -List FILE
# LIST: a line a game: id|ROM set|the board's frames a second|first frame counted|the options that play it. A line of results a game goes to OUT\results.txt:
#   id|frames a second in each stretch of 1000|processor milliseconds a frame|renderer line|exit
param([string]$Programs, [string]$Out, [string]$List, [int]$Stretches = 3, [int]$Limit = 150, [scriptblock]$Before = {})
New-Item -ItemType Directory -Force $Out | Out-Null
foreach ($line in Get-Content $List) {
  $id, $rom, $rate, $first, $play = $line -split '\|'
  if (-not $id -or $id.StartsWith('#')) { continue }
  & $Before
  if (Test-Path "$rom.zip") { $rom = "$rom.zip" }
  $first = [int]$first
  $files = 0..$Stretches | % { "$Out\$id-$_.png" }
  $files | ? { Test-Path $_ } | Remove-Item
  $shots = (0..$Stretches | % { "--shot $($first + 1000 * $_):$($files[$_])" }) -join ' '
  $last = $first + 1000 * $Stretches + 1
  $p = Start-Process "$Programs\$id.exe" "--roms `"$rom`" --settings `"$Out\$id.ini`" --saves `"$Out\$id-saves`" --mute --frames $last $shots $play" -PassThru `
    -RedirectStandardOutput "$Out\$id.log" -RedirectStandardError "$Out\$id.err"
  $null = $p.Handle
  $clock = [Diagnostics.Stopwatch]::StartNew(); $at = @(); $cpu = @()
  while (-not $p.HasExited -and $clock.Elapsed.TotalSeconds -lt $Limit -and $at.Count -le $Stretches) {
    if (Test-Path $files[$at.Count]) { $at += $clock.Elapsed.TotalSeconds; $p.Refresh(); $cpu += $p.TotalProcessorTime.TotalSeconds } else { Start-Sleep -Milliseconds 5 }
  }
  $exit = if ($p.WaitForExit(5000)) { '0x{0:X}' -f $p.ExitCode } else { Stop-Process -Id $p.Id -Force; 'stopped' }
  if ($at.Count -le $Stretches -and (Test-Path $files[$Stretches])) { $at += $clock.Elapsed.TotalSeconds } # (it ended between two looks)
  $speeds = @(); for ($i = 1; $i -lt $at.Count; $i++) { $speeds += [math]::Round(1000 / ($at[$i] - $at[$i - 1]), 1) }
  $ms = if ($cpu.Count -gt 1) { [math]::Round(($cpu[-1] - $cpu[0]) / ($cpu.Count - 1), 2) } else { '' }
  $gpu = (Get-Content "$Out\$id.log", "$Out\$id.err" -ea 0 | ? { $_ -match '^(gpu|renderer):' } | select -First 1)
  "$id|$($speeds -join ' ')|$ms|$gpu|$exit" | Add-Content "$Out\results.txt"
}
