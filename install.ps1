# Installs TouchCursorKeeper for the current user. No admin rights needed.
# From the unpacked zip: run "Double-click to install.cmd"
# Or straight from GitHub: irm https://raw.githubusercontent.com/truplugg/TouchCursorKeeper/main/install.ps1 | iex
& {
    $ErrorActionPreference = 'Stop'
    $app = 'TouchCursorKeeper'
    $repo = 'truplugg/TouchCursorKeeper'
    $dst = Join-Path $env:LOCALAPPDATA "Programs\$app"
    $exe = Join-Path $dst "$app.exe"
    $here = $args[0]

    if (-not [Environment]::Is64BitOperatingSystem) { throw "$app needs 64-bit Windows 10 or 11." }

    # Get the files first, so a failed download never breaks an existing installation
    $tmp = Join-Path $env:TEMP "$app-setup"
    New-Item -ItemType Directory -Force $tmp | Out-Null
    $files = "$app.exe", 'uninstall.ps1'
    foreach ($f in $files) {
        $to = Join-Path $tmp $f
        if ($here -and (Test-Path (Join-Path $here $f))) {
            Copy-Item (Join-Path $here $f) $to -Force
            continue
        }
        [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor 3072
        $ProgressPreference = 'SilentlyContinue'
        for ($try = 1; ; $try++) {
            try {
                Invoke-WebRequest "https://github.com/$repo/releases/latest/download/$f" -OutFile $to -UseBasicParsing
                break
            } catch {
                if ($try -ge 4) { throw "Could not download ${f}: $($_.Exception.Message)" }
                Start-Sleep -Seconds $try
            }
        }
    }

    if (Get-Process $app -ErrorAction SilentlyContinue) {
        if (Test-Path $exe) { Start-Process $exe '/exit' -Wait }
        Start-Sleep -Milliseconds 700
        Get-Process $app -ErrorAction SilentlyContinue | Stop-Process -Force
        Start-Sleep -Milliseconds 300
    }

    New-Item -ItemType Directory -Force $dst | Out-Null
    foreach ($f in $files) {
        Copy-Item (Join-Path $tmp $f) $dst -Force
        Unblock-File (Join-Path $dst $f)
    }
    Remove-Item $tmp -Recurse -Force

    # Start with Windows (can be switched off in the tray menu)
    Set-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' $app "`"$exe`" /startup"

    # Entry in Settings > Apps > Installed apps
    $key = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\$app"
    New-Item $key -Force | Out-Null
    $un = "powershell.exe -NoProfile -ExecutionPolicy Bypass -File `"$dst\uninstall.ps1`""
    Set-ItemProperty $key DisplayName $app
    Set-ItemProperty $key DisplayVersion (Get-Item $exe).VersionInfo.ProductVersion
    Set-ItemProperty $key Publisher 'truplugg'
    Set-ItemProperty $key DisplayIcon $exe
    Set-ItemProperty $key InstallLocation $dst
    Set-ItemProperty $key URLInfoAbout "https://github.com/$repo"
    Set-ItemProperty $key UninstallString $un
    Set-ItemProperty $key QuietUninstallString $un
    Set-ItemProperty $key EstimatedSize 30 -Type DWord
    Set-ItemProperty $key NoModify 1 -Type DWord
    Set-ItemProperty $key NoRepair 1 -Type DWord

    Start-Process $exe
    Write-Host "$app is installed and running. Look for the yellow arrow icon in the tray." -ForegroundColor Green
    Write-Host "To remove it: Settings > Apps > Installed apps > $app > Uninstall."
} $PSScriptRoot
