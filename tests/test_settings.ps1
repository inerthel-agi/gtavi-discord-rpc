# Drives the real settings window, without showing it, against a temporary discord-rpc.ini.
# powershell -NoProfile -STA -ExecutionPolicy Bypass -File tests\test_settings.ps1
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

# Runs inside the settings script, in place of ShowDialog().
$checks = {
    function Check([bool]$Ok, [string]$What) { if (-not $Ok) { throw "FAILED: $What" } }
    function Edit-Ini([hashtable]$Changes) {
        $c = Read-DrpcIni $targetIni
        foreach ($key in $Changes.Keys) { $c[$key] = $Changes[$key] }
        Write-DrpcIni $targetIni $c
    }
    function Wait-Refresh {
        $frame = New-Object System.Windows.Threading.DispatcherFrame
        $stop = New-Object System.Windows.Threading.DispatcherTimer
        $stop.Interval = [TimeSpan]::FromSeconds(2.5) # one refresh period and a margin
        $stop.Add_Tick({ $stop.Stop(); $frame.Continue = $false })
        $stop.Start()
        [System.Windows.Threading.Dispatcher]::PushFrame($frame)
    }

    $id = $el.TxtClientId.Text
    $el.TxtCustomChar.Text = 'Tommy' # unsaved work in the window
    $el.ChkWanted.IsChecked = $false
    Edit-Ini @{ activity_type = 'competing'; language = 'fr'; show_speed = $false; update_interval_sec = 30 }
    Wait-Refresh
    Check $el.RbModeCompete.IsChecked 'the mode follows the ini'
    Check $el.RbLangFr.IsChecked 'the language follows the ini'
    Check (-not $el.ChkSpeed.IsChecked) 'a toggle follows the ini'
    Check ($el.TxtInterval.Text -eq '30') 'an untouched text box follows the ini'
    Check ($el.TxtCustomChar.Text -ceq 'Tommy') 'a text being edited stays'
    Check (-not $el.ChkWanted.IsChecked) 'an unsaved toggle stays'

    $el.TxtInterval.Text = '12'
    Edit-Ini @{ update_interval_sec = 45; show_vehicle = $false }
    Wait-Refresh
    Check ($el.TxtInterval.Text -eq '12') 'a text being edited wins over the same setting in the ini'
    Check (-not $el.ChkVeh.IsChecked) 'the other settings still follow the ini'

    Edit-Ini @{ show_location = $false } # in-game change just before the click on Save
    $click = [System.Windows.Controls.Primitives.ButtonBase]::ClickEvent
    $el.BtnSave.RaiseEvent((New-Object System.Windows.RoutedEventArgs $click))
    Check ($el.TxtStatus.Text -notlike 'Error*') $el.TxtStatus.Text
    $saved = Read-DrpcIni $targetIni
    Check (-not $saved.show_location) 'Save keeps an in-game change'
    Check ($saved.update_interval_sec -eq 12 -and $saved.custom_character_name -ceq 'Tommy') 'Save writes the texts'
    Check (-not $saved.show_wanted -and $saved.activity_type -eq 'competing') 'Save writes the choices'
    Check ($saved.client_id -eq $id) 'Save never changes client_id'

    # In place of the real one: no program runs and no status reaches Discord.
    function Start-Process($FilePath, $ArgumentList, $WindowStyle) { $script:started = $ArgumentList -join ' ' }
    $script:testExe = 'test_ipc.exe'
    $el.BtnTest.RaiseEvent((New-Object System.Windows.RoutedEventArgs $click))
    Check ($started -ceq "--live $id 15 `"$targetIni`"") "Test Live quotes the path: $started"
    $script:started = ''
    Edit-Ini @{ client_id = '' }
    & $syncFromIni
    $el.BtnTest.RaiseEvent((New-Object System.Windows.RoutedEventArgs $click))
    Check (-not $started) 'Test Live needs a client_id'

    foreach ($mode in 'playing', 'watching', 'listening', 'competing') {
        Edit-Ini @{ activity_type = $mode }
        & $syncFromIni
        Check ((& $getMode) -eq $mode) "mode $mode"
    }
    Remove-Item -LiteralPath $targetIni
    & $syncFromIni
    Check ($el.TxtInterval.Text -eq '12') 'a missing ini changes nothing'
}

$folder = Join-Path ([IO.Path]::GetTempPath()) "drpc settings $PID"
New-Item -ItemType Directory -Path $folder | Out-Null
try {
    Copy-Item -LiteralPath "$PSScriptRoot\..\package\plugins\discord-rpc.ini" -Destination $folder
    $source = [IO.File]::ReadAllText("$PSScriptRoot\..\package\tools\discord-rpc-settings.ps1")
    $show = '[void]$window.ShowDialog()'
    if (-not $source.Contains($show)) { throw "'$show' not found in discord-rpc-settings.ps1" }
    [IO.File]::WriteAllText("$folder\settings.ps1", $source.Replace($show, $checks.ToString()),
        (New-Object System.Text.UTF8Encoding $true))
    & "$folder\settings.ps1" -IniPath "$folder\discord-rpc.ini"
    Write-Host 'all settings window tests passed'
} finally {
    Remove-Item -LiteralPath $folder -Recurse -Force
}
