# Overload VR Setup: sets up Mario Kart Wii: Retro Overload for a VR headset on a PC.
# It writes only into the Overload folder you choose (and a desktop shortcut, if you want one).
# With -Quiet it does the same without windows: setup.ps1 -Quiet -Game x.wbfs -Pack folder [-Zip dolphin.zip] [-NoShortcut]
param([switch]$Quiet, [string]$Game, [string]$Pack, [string]$Zip, [switch]$NoShortcut, [int]$Sharpness = 3, [string]$Shots)
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path

$XR = @{
    Name   = 'DolphinXR 0.6.6'
    Url    = 'https://github.com/iChris4/dolphinXR/releases/download/v0.6.6/DolphinVR-Redux-v0.6.6-Windows.zip'
    Size   = 36402175
    Zip    = '26CB7648B7AC7D2DAC329B76BD1D1B1BD021A720FA3AD7E00CC111181F9A9394'
    Exe    = 'B47471AE88049E5B68C78CA0FB3B0EB8BC4C368B3EB92CF4F48D3867BF69076F'
}
$Regions = @{ 'P' = 'Europe'; 'E' = 'America'; 'J' = 'Japan' }

# ---- The work ----

function Get-Hash([string]$path) { (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash }

# The game's ID from a disc image, whichever way it is packed. $null: not one we can read.
function Get-GameId([string]$path) {
    $s = [IO.File]::Open($path, 'Open', 'Read', 'ReadWrite')
    try {
        $b = New-Object byte[] 0x8010
        $n = 0
        while ($n -lt $b.Length) { $r = $s.Read($b, $n, $b.Length - $n); if ($r -le 0) { break }; $n += $r }
        $magic = [Text.Encoding]::ASCII.GetString($b, 0, 4)
        if ($magic -ceq 'WBFS') { $at = [int](1 -shl $b[8]); if ($at -gt 0x8000) { return $null } }
        elseif ($magic -clike 'RVZ*' -or $magic -clike 'WIA*') { $at = 0x58 }
        elseif ($magic -ceq 'CISO') { $at = 0x8000 }
        else { $at = 0 }
        $id = [Text.Encoding]::ASCII.GetString($b, $at, 6)
        if ($id -cmatch '^[A-Z0-9]{6}$') { return $id }
        return $null
    } finally { $s.Close() }
}

# What is wrong with the game file, or '' if it is right.
function Test-Game([string]$path) {
    if (-not $path) { return 'Choose your Mario Kart Wii game file.' }
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { return 'That file does not exist.' }
    try { $id = Get-GameId $path } catch { return "That file cannot be opened: $($_.Exception.Message)" }
    if (-not $id) { return 'That is not a game file this setup can read. Use an ISO, WBFS, RVZ, WIA or CISO file.' }
    if ($id -notlike 'RMC*') { return "That is another game ($id), not Mario Kart Wii." }
    if ($id -eq 'RMCK01') { return 'That is the Korean version. Overload needs the European, American or Japanese one.' }
    if ($id -notmatch '^RMC[PEJ]01$') { return "That is an already changed copy of the game ($id). Use a clean Mario Kart Wii." }
    return ''
}

# The Overload folder: the one with MKWRU and Riivolution in it. Choosing one of those two, or a folder with one single
# Overload in it, is understood too. More than one: not guessed.
function Test-IsPack([string]$p) {
    (Test-Path -LiteralPath (Join-Path $p 'MKWRU\Binaries\Code.pul')) -and (Test-Path -LiteralPath (Join-Path $p 'Riivolution\MKWRU.xml'))
}
function Find-Pack([string]$path) {
    if (-not $path -or -not (Test-Path -LiteralPath $path -PathType Container)) { return $null }
    $path = (Get-Item -LiteralPath $path).FullName
    if (Test-IsPack $path) { return $path }
    $up = Split-Path -Parent $path
    if ($up -and (Split-Path -Leaf $path) -in 'MKWRU', 'Riivolution' -and (Test-IsPack $up)) { return $up }
    $in = @(Get-ChildItem -LiteralPath $path -Directory -ErrorAction SilentlyContinue | Where-Object { Test-IsPack $_.FullName })
    if ($in.Count -eq 1) { return $in[0].FullName }
    return $null
}
# The file name inside Code.pul only the version that puts items in your hand has.
function Test-HandItems([string]$pack) {
    $text = [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes((Join-Path $pack 'MKWRU\Binaries\Code.pul')))
    return $text.Contains('itemBoxNiseMip')
}

function Test-Pack([string]$path) {
    if (-not $path) { return 'Choose your Overload folder.' }
    if ($path -like '*.zip') { return 'Unzip Overload first, then choose the folder it is in.' }
    $p = Find-Pack $path
    if (-not $p) { return 'Overload is not in that folder. Choose the one with "MKWRU" and "Riivolution" in it.' }
    try { $t = Join-Path $p '.vrsetup'; [IO.File]::WriteAllText($t, ''); Remove-Item -LiteralPath $t }
    catch { return 'Windows does not let this setup write into that folder. Move Overload to another place, such as your Documents.' }
    $free = (New-Object IO.DriveInfo ([IO.Path]::GetPathRoot($p))).AvailableFreeSpace
    if ($free -lt 600MB) { return "That drive has only $([int]($free / 1MB)) MB left. The setup needs about 600 MB." }
    return ''
}

function Test-Zip([string]$path) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { return 'That file does not exist.' }
    if ((Get-Hash $path) -ne $XR.Zip) { return "That is not the file this setup needs: DolphinVR-Redux-v0.6.6-Windows.zip." }
    return ''
}

function Write-Text([string]$path, [string]$text) {
    [IO.Directory]::CreateDirectory((Split-Path -Parent $path)) | Out-Null
    [IO.File]::WriteAllText($path, ($text -replace "`r?`n", "`r`n"), (New-Object Text.UTF8Encoding $false))
}

function Get-Download([string]$dest, [scriptblock]$tell) {
    [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
    $req = [Net.HttpWebRequest]::Create($XR.Url)
    $req.UserAgent = 'OverloadVRSetup'; $req.Timeout = 30000; $req.ReadWriteTimeout = 30000
    $res = $req.GetResponse()
    try {
        $in = $res.GetResponseStream(); $out = [IO.File]::Create($dest)
        try {
            $buf = New-Object byte[] 262144; $done = 0; $last = -1
            while (($n = $in.Read($buf, 0, $buf.Length)) -gt 0) {
                $out.Write($buf, 0, $n); $done += $n
                $mb = [int]($done / 1MB)
                if ($mb -ne $last) { $last = $mb; & $tell "Downloading $($XR.Name): $mb of $([int]($XR.Size / 1MB)) MB" ([int](60 * $done / $XR.Size)) }
            }
        } finally { $out.Close(); $in.Close() }
    } finally { $res.Close() }
}

function Expand-Zip([string]$zip, [string]$dest, [scriptblock]$tell) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $root = [IO.Path]::GetFullPath($dest).TrimEnd('\') + '\'
    $z = [IO.Compression.ZipFile]::OpenRead($zip)
    try {
        $i = 0; $made = @{}
        foreach ($e in $z.Entries) {
            $i++
            $to = [IO.Path]::GetFullPath((Join-Path $root $e.FullName))
            if (-not $to.StartsWith($root, 'OrdinalIgnoreCase')) { throw 'The download is damaged.' }
            if ($e.FullName.EndsWith('/')) { continue }
            $d = [IO.Path]::GetDirectoryName($to)
            if (-not $made[$d]) { [IO.Directory]::CreateDirectory($d) | Out-Null; $made[$d] = 1 }
            [IO.Compression.ZipFileExtensions]::ExtractToFile($e, $to, $true)
            if ($i % 25 -eq 0) { & $tell 'Unpacking it' (60 + [int](30 * $i / $z.Entries.Count)) }
        }
    } finally { $z.Dispose() }
}

function Test-Running([string]$folder) {
    foreach ($p in @(Get-Process -Name Dolphin -ErrorAction SilentlyContinue)) {
        try { if ($p.Path -and $p.Path.StartsWith($folder, 'OrdinalIgnoreCase')) { return $true } } catch { }
    }
    return $false
}

# Does it all. $tell gets a line of text and 0 to 100.
function Install-VR([string]$game, [string]$pack, [string]$zip, [int]$sharpness, [bool]$shortcut, [scriptblock]$tell) {
    $pack = Find-Pack $pack
    $app = Join-Path $pack 'Dolphin VR'; $user = Join-Path $pack 'Dolphin VR User'
    if (Test-Running $app) { throw 'Overload is running in VR. Close it, then try again.' }

    $exe = Join-Path $app 'Dolphin.exe'
    if ((Test-Path -LiteralPath $exe) -and (Get-Hash $exe) -eq $XR.Exe) { & $tell "$($XR.Name) is already there" 90 }
    else {
        $temp = $null
        try {
            if (-not $zip) {
                $temp = Join-Path $pack 'DolphinXR download.tmp'
                & $tell "Downloading $($XR.Name)" 0
                Get-Download $temp $tell
                $zip = $temp
            }
            & $tell 'Checking the file' 60
            if ((Get-Hash $zip) -ne $XR.Zip) { throw 'The file is not the right one, or the download was cut short. Nothing was installed. Try again.' }
            Expand-Zip $zip $app $tell
        } finally { if ($temp -and (Test-Path -LiteralPath $temp)) { Remove-Item -LiteralPath $temp } }
        if (-not (Test-Path -LiteralPath $exe) -or (Get-Hash $exe) -ne $XR.Exe) { throw 'Dolphin.exe is missing after unpacking. Your antivirus may have taken it.' }
    }

    & $tell 'Writing the settings' 92
    if (-not (Test-Path -LiteralPath (Join-Path $user 'Config\Dolphin.ini'))) {
        Write-Text (Join-Path $user 'Config\Dolphin.ini') @'
[Analytics]
PermissionAsked = True
Enabled = False
[AutoUpdate]
UpdateTrack = 
[Interface]
ConfirmStop = False
PauseOnFocusLost = False
[Core]
EnableCheats = False
CPUThread = True
GFXBackend = D3D12
SIDevice0 = 0
WiimoteContinuousScanning = False
WiimoteEnableSpeaker = False
[Display]
PAL60 = True
'@
        Write-Text (Join-Path $user 'Config\GFX.ini') @"
[Settings]
InternalResolution = $sharpness
MSAA = 0x00000001
ShaderCompilationMode = 2
AspectRatio = 0
[Enhancements]
MaxAnisotropy = 2
[Hacks]
EFBToTextureEnable = True
EFBAccessEnable = True
[VR]
EnableOpenXR = True
EnableCameraAnchor = True
LibraryAtStart = False
LibraryAfterGame = False
"@
        Write-Text (Join-Path $user 'Config\WiimoteNew.ini') @'
[Wiimote1]
Source = 1
Device = OpenXR/0/OpenXR Controller
Buttons/A = `Right Button A`
Buttons/B = `Right Trigger`
Buttons/1 = `Right Thumbstick Y+`
Buttons/2 = `Right Thumbstick Y-`
Buttons/- = `Right Thumbstick X-`
Buttons/+ = `Right Thumbstick X+`
Buttons/Home = `Left Button Menu`
IMUIR/Enabled = False
Extension = Nunchuk
Nunchuk/Buttons/C = `Left Button Squeeze`&`Left Squeeze`
Nunchuk/Buttons/Z = `Left Trigger`
Nunchuk/Stick/Up = `Left Thumbstick Y+`
Nunchuk/Stick/Down = `Left Thumbstick Y-`
Nunchuk/Stick/Left = `Left Thumbstick X-`
Nunchuk/Stick/Right = `Left Thumbstick X+`
Rumble/Motor = Motor
[Wiimote2]
Source = 0
[Wiimote3]
Source = 0
[Wiimote4]
Source = 0
[BalanceBoard]
Source = 0
'@
    }

    & $tell 'Adding the VR cockpit' 95
    $lua = Join-Path $user 'VRPatches\RMC\first-person.lua'
    [IO.Directory]::CreateDirectory((Split-Path -Parent $lua)) | Out-Null
    Copy-Item -LiteralPath (Join-Path $here 'first-person.lua') -Destination $lua -Force

    $slash = { param($p) $p.Replace('\', '/') }
    $json = [ordered]@{
        'type' = 'dolphin-game-mod-descriptor'; 'version' = 1; 'base-file' = (& $slash $game)
        'display-name' = 'Mario Kart Wii: Retro Overload in VR'
        'riivolution' = [ordered]@{ 'patches' = @([ordered]@{
            'xml' = (& $slash (Join-Path $pack 'Riivolution\MKWRU.xml')); 'root' = (& $slash $pack).TrimEnd('/')
            'options' = @([ordered]@{ 'section-name' = 'MKWRU'; 'option-name' = 'Pack'; 'choice' = 1 },
                          [ordered]@{ 'section-name' = 'MKWRU'; 'option-name' = 'My Stuff'; 'choice' = 0 }) }) }
    }
    Write-Text (Join-Path $pack 'Overload in VR.json') ($json | ConvertTo-Json -Depth 8)
    # E60: the 60 Hz picture. DolphinXR's fixes for this game do not match the 50 Hz one of European discs (black flashing).
    $bat = Join-Path $pack 'Overload in VR.bat'
    Write-Text $bat @'
@echo off
rem Put the headset on and start SteamVR or your headset's own PC program first.
cd /d "%~dp0"
start "" "Dolphin VR\Dolphin.exe" -u "%~dp0Dolphin VR User" -C SYSCONF.IPL.E60=True -b -e "%~dp0Overload in VR.json"
'@
    if ($shortcut) {
        & $tell 'Making the shortcut' 98
        $s = (New-Object -ComObject WScript.Shell).CreateShortcut((Join-Path ([Environment]::GetFolderPath('Desktop')) 'Overload in VR.lnk'))
        $s.TargetPath = $bat; $s.WorkingDirectory = $pack; $s.IconLocation = "$exe,0"; $s.WindowStyle = 7
        $s.Save()
    }
    & $tell 'Done' 100
    return $bat
}

# The PC's VR program, as Windows knows it (only read).
function Get-VRProgram {
    try { $r = (Get-ItemProperty 'HKLM:\SOFTWARE\Khronos\OpenXR\1' -ErrorAction Stop).ActiveRuntime } catch { return $null }
    if (-not $r) { return $null }
    if ($r -like '*steamxr*') { return 'SteamVR' }
    if ($r -like '*oculus*') { return 'Meta Quest Link' }
    if ($r -like '*virtualdesktop*') { return 'Virtual Desktop' }
    if ($r -like '*MixedReality*') { return 'Windows Mixed Reality' }
    return [IO.Path]::GetFileNameWithoutExtension($r)
}
function Test-Runtime { (Test-Path "$env:WINDIR\System32\vcruntime140_1.dll") -and (Test-Path "$env:WINDIR\System32\msvcp140_atomic_wait.dll") }

if ($Quiet) {
    try {
        foreach ($e in @((Test-Game $Game), (Test-Pack $Pack))) { if ($e) { throw $e } }
        if ($Zip) { $e = Test-Zip $Zip; if ($e) { throw $e } }
        $bat = Install-VR $Game $Pack $Zip $Sharpness (-not $NoShortcut) { param($t, $n) Write-Host ("{0,3}% {1}" -f $n, $t) }
        Write-Host "OK $bat"; exit 0
    } catch { Write-Host "ERROR $($_.Exception.Message)"; exit 1 }
}

# ---- The windows ----

Add-Type -AssemblyName System.Windows.Forms, System.Drawing
[Windows.Forms.Application]::EnableVisualStyles()
$font = New-Object Drawing.Font 'Segoe UI', 10
$form = New-Object Windows.Forms.Form -Property @{
    Text = 'Overload VR Setup'; ClientSize = '600,440'; FormBorderStyle = 'FixedDialog'; MaximizeBox = $false
    StartPosition = 'CenterScreen'; Font = $font; BackColor = 'White'; AutoScaleMode = 'Dpi' }
$title = New-Object Windows.Forms.Label -Property @{ Location = '24,18'; Size = '552,34'; Font = (New-Object Drawing.Font 'Segoe UI Semibold', 16) }
$bottom = New-Object Windows.Forms.Panel -Property @{ Location = '0,384'; Size = '600,56'; BackColor = '#F0F0F0' }
$back = New-Object Windows.Forms.Button -Property @{ Text = 'Back'; Location = '290,13'; Size = '90,30' }
$next = New-Object Windows.Forms.Button -Property @{ Text = 'Next'; Location = '386,13'; Size = '90,30' }
$cancel = New-Object Windows.Forms.Button -Property @{ Text = 'Cancel'; Location = '486,13'; Size = '90,30' }
$bottom.Controls.AddRange(@($back, $next, $cancel))
$form.Controls.AddRange(@($title, $bottom)); $form.AcceptButton = $next

$pages = @()
function Add-Page([string]$name) {
    $p = New-Object Windows.Forms.Panel -Property @{ Location = '24,60'; Size = '552,318'; Visible = $false; Tag = $name }
    $form.Controls.Add($p); $script:pages += $p; return $p
}
function Add-Text($page, [string]$text, [int]$y, [int]$h, [string]$color = 'Black') {
    $l = New-Object Windows.Forms.Label -Property @{ Text = $text; Location = "0,$y"; Size = "552,$h"; ForeColor = $color }
    $page.Controls.Add($l); return $l
}
function Add-Path($page, [int]$y) {
    $t = New-Object Windows.Forms.TextBox -Property @{ Location = "0,$y"; Size = '440,26' }
    $b = New-Object Windows.Forms.Button -Property @{ Text = 'Browse...'; Location = "450,$($y - 2)"; Size = '100,30' }
    $page.Controls.AddRange(@($t, $b)); return @($t, $b)
}

$p1 = Add-Page 'Play Overload in VR'
$null = Add-Text $p1 "This sets up Mario Kart Wii: Retro Overload for a VR headset: you sit in the kart and hold the wheel with your own hands.`n`nYou need:`n   -  a VR headset that works with this PC, and its two controllers`n   -  your own Mario Kart Wii game file (ISO, WBFS or RVZ)`n   -  Overload, already unzipped`n`nYour other Dolphin and your game file are not changed." 0 190
$vr = Get-VRProgram
if ($vr) { $null = Add-Text $p1 "VR program found on this PC: $vr" 200 24 '#107C10' }
else { $null = Add-Text $p1 'No VR program was found on this PC. You can go on, but before you play, install SteamVR or the PC program of your headset.' 200 44 '#B00020' }
if (-not (Test-Runtime)) { $null = Add-Text $p1 'Microsoft''s "Visual C++ 2015-2022 Redistributable (x64)" is missing. Dolphin needs it: get it from Microsoft''s website.' 250 44 '#B00020' }

$p2 = Add-Page 'Your game file'
$null = Add-Text $p2 'Choose your Mario Kart Wii file. The European, American and Japanese versions work.' 0 44
$gameBox, $gameBtn = Add-Path $p2 50
$gameMsg = Add-Text $p2 '' 90 60

$p3 = Add-Page 'Your Overload folder'
$null = Add-Text $p3 'Choose the folder with "MKWRU" and "Riivolution" in it. The VR version is added next to them.' 0 44
$packBox, $packBtn = Add-Path $p3 50
$packMsg = Add-Text $p3 '' 90 120

$p4 = Add-Page 'Dolphin for VR'
$null = Add-Text $p4 "Overload in VR runs in DolphinXR, a free version of the Dolphin emulator for VR headsets, made by iChris4. It gets its own folder and settings." 0 48
$dl = New-Object Windows.Forms.RadioButton -Property @{ Text = 'Download DolphinXR 0.6.6 from GitHub (35 MB)'; Location = '0,56'; Size = '552,26'; Checked = $true }
$own = New-Object Windows.Forms.RadioButton -Property @{ Text = 'I already have DolphinVR-Redux-v0.6.6-Windows.zip:'; Location = '0,86'; Size = '552,26' }
$p4.Controls.AddRange(@($dl, $own))
$zipBox, $zipBtn = Add-Path $p4 116
$zipMsg = Add-Text $p4 '' 150 24 '#B00020'
$sharpText = Add-Text $p4 'Picture:' 188 26; $sharpText.Size = '60,26'
$sharp = New-Object Windows.Forms.ComboBox -Property @{ Location = '66,184'; Size = '374,28'; DropDownStyle = 'DropDownList' }
$null = $sharp.Items.AddRange(@('Lighter, for a weaker graphics card', 'Sharp (recommended)', 'Sharpest, for a strong graphics card')); $sharp.SelectedIndex = 1
$desk = New-Object Windows.Forms.CheckBox -Property @{ Text = 'Put a shortcut on the desktop'; Location = '0,226'; Size = '552,26'; Checked = $true }
$p4.Controls.AddRange(@($sharp, $desk))

$p5 = Add-Page 'Setting up'
$status = Add-Text $p5 '' 20 60
$bar = New-Object Windows.Forms.ProgressBar -Property @{ Location = '0,90'; Size = '552,22' }
$p5.Controls.Add($bar)

$p6 = Add-Page 'Ready to play'
$doneText = Add-Text $p6 '' 0 280
$go = New-Object Windows.Forms.CheckBox -Property @{ Text = 'Start it now (my headset is on and connected)'; Location = '0,286'; Size = '552,26' }
$p6.Controls.Add($go)

$state = @{ At = 0; Busy = $false; Bat = $null }

function Show-Page([int]$i) {
    $state.At = $i
    for ($k = 0; $k -lt $pages.Count; $k++) { $pages[$k].Visible = $k -eq $i }
    $title.Text = $pages[$i].Tag
    $back.Visible = $i -gt 0 -and $i -lt 4; $next.Visible = $i -ne 4; $cancel.Visible = $i -lt 4
    $next.Text = @('Next', 'Next', 'Next', 'Install', '', 'Finish')[$i]
    Update-Page
}
function Update-Page {
    $ok = $true
    switch ($state.At) {
        1 {
            $e = if ($gameBox.Text) { Test-Game $gameBox.Text } else { ' ' }
            $ok = -not $e; $gameMsg.ForeColor = if ($ok) { '#107C10' } else { '#B00020' }
            $gameMsg.Text = if ($ok) { "Mario Kart Wii, $($Regions[(Get-GameId $gameBox.Text).Substring(3, 1)]). That works." } else { $e }
        }
        2 {
            $e = if ($packBox.Text) { Test-Pack $packBox.Text } else { ' ' }
            $ok = -not $e; $packMsg.ForeColor = if ($ok) { '#107C10' } else { '#B00020' }
            $packMsg.Text = if (-not $ok) { $e }
                elseif (Test-HandItems (Find-Pack $packBox.Text)) { "Found: $(Find-Pack $packBox.Text)`nWith items you can hold and throw." }
                else { "Found: $(Find-Pack $packBox.Text)`nThis version has no items in your hand yet: driving in VR works, and you use items with the button. Update Overload to hold and throw them." }
        }
        3 {
            $zipBox.Enabled = $zipBtn.Enabled = $own.Checked
            $ok = $dl.Checked -or [bool]$zipBox.Text; $zipMsg.Text = ''
        }
    }
    $next.Enabled = $ok
}
function Start-Install {
    $zip = $null
    if ($own.Checked) {
        $form.UseWaitCursor = $true
        $e = Test-Zip $zipBox.Text; $form.UseWaitCursor = $false
        if ($e) { $zipMsg.Text = $e; return }
        $zip = $zipBox.Text
    }
    Show-Page 4; $state.Busy = $true
    try {
        $state.Bat = Install-VR $gameBox.Text $packBox.Text $zip ($sharp.SelectedIndex + 2) $desk.Checked {
            param($t, $n) $status.Text = $t; $bar.Value = [Math]::Max(0, [Math]::Min(100, $n)); [Windows.Forms.Application]::DoEvents() }
        $items = if (Test-HandItems (Find-Pack $packBox.Text)) { "   -  Items: they sit in your right hand. Squeeze the grip away from the wheel, swing and let go to throw one. The others are used with the item button.`n" } else { '' }
        $doneText.Text = "Start your headset's PC program first, then `"Overload in VR`"" + $(if ($desk.Checked) { ' on your desktop' } else { ' in your Overload folder' }) + ".`n`n" +
            "   -  Drive: hold A on the right controller.`n   -  Steer: squeeze both grips and turn your hands like a wheel, or use the left thumbstick.`n" +
            "   -  Drift and hop: right trigger.   Item: left trigger.`n" + $items +
            "   -  Click the right thumbstick to switch between the cockpit and the normal view."
        $state.Busy = $false; Show-Page 5
    } catch {
        $state.Busy = $false
        [void][Windows.Forms.MessageBox]::Show($form, "It did not work:`n`n$($_.Exception.Message)", 'Overload VR Setup', 'OK', 'Warning')
        Show-Page 3
    }
}

$gameBox.Add_TextChanged({ Update-Page }); $packBox.Add_TextChanged({ Update-Page }); $zipBox.Add_TextChanged({ Update-Page })
$dl.Add_CheckedChanged({ Update-Page })
$gameBtn.Add_Click({
    $d = New-Object Windows.Forms.OpenFileDialog -Property @{ Title = 'Your Mario Kart Wii file'; Filter = 'Wii games|*.iso;*.wbfs;*.rvz;*.wia;*.ciso|All files|*.*' }
    if ($d.ShowDialog($form) -eq 'OK') { $gameBox.Text = $d.FileName } })
$packBtn.Add_Click({
    $d = New-Object Windows.Forms.FolderBrowserDialog -Property @{ Description = 'The folder with "MKWRU" and "Riivolution" in it'; ShowNewFolderButton = $false }
    if ($packBox.Text) { $d.SelectedPath = $packBox.Text }
    if ($d.ShowDialog($form) -eq 'OK') { $packBox.Text = $d.SelectedPath } })
$zipBtn.Add_Click({
    $d = New-Object Windows.Forms.OpenFileDialog -Property @{ Title = 'DolphinVR-Redux-v0.6.6-Windows.zip'; Filter = 'Zip files|*.zip' }
    if ($d.ShowDialog($form) -eq 'OK') { $zipBox.Text = $d.FileName } })
$back.Add_Click({ Show-Page ($state.At - 1) })
$cancel.Add_Click({ $form.Close() })
$next.Add_Click({
    if ($state.At -lt 3) { Show-Page ($state.At + 1) }
    elseif ($state.At -eq 3) { Start-Install }
    else { if ($go.Checked) { Start-Process -FilePath $state.Bat -WindowStyle Minimized }; $form.Close() } })
$form.Add_FormClosing({ param($s, $e) if ($state.Busy) { $e.Cancel = $true } })

# Overload next to this setup, or around it
$found = Find-Pack (Split-Path -Parent (Split-Path -Parent $here))
if ($found) { $packBox.Text = $found }
if ($Game) { $gameBox.Text = $Game }; if ($Pack) { $packBox.Text = $Pack }; if ($Zip) { $own.Checked = $true; $zipBox.Text = $Zip }; if ($NoShortcut) { $desk.Checked = $false }
Show-Page 0

if ($Shots) { # for checking the pages: a picture of each, going through the real buttons
    $form.StartPosition = 'Manual'; $form.Location = '-3000,-3000'; $form.ShowInTaskbar = $false; $form.Show()
    foreach ($i in 0..5) {
        [Windows.Forms.Application]::DoEvents()
        $bmp = New-Object Drawing.Bitmap $form.Width, $form.Height
        $form.DrawToBitmap($bmp, (New-Object Drawing.Rectangle 0, 0, $form.Width, $form.Height)); $bmp.Save("$Shots\page$($state.At).png"); $bmp.Dispose()
        if ($state.At -eq 5) { break }; $next.PerformClick()
    }
    $form.Close(); exit 0
}
[void]$form.ShowDialog()
