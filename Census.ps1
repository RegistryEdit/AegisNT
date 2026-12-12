 $files = Get-ChildItem -Path . -Recurse -File |
      Where-Object { $_.Extension -in '.cpp', '.h', ".inc", ".hpp", ".ps1"}

  $stats = foreach ($file in $files) {
      $lineCount = (Get-Content -Path $file.FullName | Measure-Object -Line).Lines
      [PSCustomObject]@{
          Extension = $file.Extension.ToLower()
          File      = $file.FullName
          Lines     = $lineCount
      }
  }

  $summary = foreach ($ext in '.cpp', '.h', ".inc", ".hpp", ".ps1") {
      $group = $stats | Where-Object { $_.Extension -eq $ext }
      [PSCustomObject]@{
          Extension = $ext
          Files     = @($group).Count
          Lines     = (@($group) | Measure-Object -Property Lines -Sum).Sum
      }
  }

  $summary | Format-Table -AutoSize

  $totalLines = ($stats | Measure-Object -Property Lines -Sum).Sum
  "`nTOTAL LINES: $totalLines"