param(
    [string]$IniPath = ''
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

Add-Type -AssemblyName PresentationFramework
Add-Type -AssemblyName PresentationCore
Add-Type -AssemblyName WindowsBase

function Resolve-IniPath {
    param([string]$Explicit)
    if ($Explicit -and (Test-Path -LiteralPath $Explicit)) { return (Resolve-Path -LiteralPath $Explicit).Path }
    $scriptDir = Split-Path -Parent $PSCommandPath
    $candidates = @(
        (Join-Path (Split-Path -Parent $scriptDir) 'plugins\discord-rpc.ini'),
        (Join-Path $scriptDir 'plugins\discord-rpc.ini')
    )
    foreach ($c in $candidates) {
        if (Test-Path -LiteralPath $c) { return (Resolve-Path -LiteralPath $c).Path }
    }
    return $candidates[0]
}

function Resolve-AssetPath {
    param([string]$FileName)
    return (Join-Path (Split-Path -Parent $PSCommandPath) "assets\$FileName")
}

function Load-BitmapSafe {
    param([string]$Path)
    if (-not $Path -or -not (Test-Path -LiteralPath $Path)) { return $null }
    try {
        $bmp = New-Object System.Windows.Media.Imaging.BitmapImage
        $bmp.BeginInit()
        $bmp.CacheOption = [System.Windows.Media.Imaging.BitmapCacheOption]::OnLoad
        $bmp.UriSource = New-Object System.Uri($Path, [System.UriKind]::Absolute)
        $bmp.EndInit()
        $bmp.Freeze()
        return $bmp
    } catch { return $null }
}

$targetIni = Resolve-IniPath $IniPath
$testExeCandidates = @(
    (Join-Path (Split-Path -Parent $PSCommandPath) 'test_ipc.exe'),
    (Join-Path (Split-Path -Parent $PSCommandPath) '..\..\build\Release\test_ipc.exe') # from the repository
)
$testExe = $testExeCandidates | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1

function Read-DrpcIni {
    param([string]$Path)
    $cfg = [ordered]@{
        client_id             = '1584918930001100951'
        enabled               = $true
        language              = 'en'
        activity_type         = 'playing'
        update_interval_sec   = 5
        show_character        = $true
        show_vehicle          = $true
        show_speed            = $true
        show_wanted           = $true
        show_location         = $true
        show_time_weather     = $true
        show_small_image      = $false
        large_image_key       = 'gtavi_logo'
        large_image_text      = 'Grand Theft Auto VI'
        custom_character_name = ''
        names_lines           = @()
    }
    if (-not (Test-Path -LiteralPath $Path)) { return $cfg }
    $lines = [System.IO.File]::ReadAllLines($Path, [System.Text.UTF8Encoding]::new($false))
    $inNames = $false
    foreach ($raw in $lines) {
        $line = $raw.Trim()
        if ($line -eq '' -or $line.StartsWith(';') -or $line.StartsWith('#')) { continue }
        if ($line.StartsWith('[')) {
            $inNames = ($line.ToLowerInvariant() -eq '[names]')
            continue
        }
        $eq = $line.IndexOf('=')
        if ($eq -lt 1) { continue }
        $k = $line.Substring(0, $eq).Trim().ToLowerInvariant()
        $v = $line.Substring($eq + 1).Trim()
        if ($inNames) {
            $cfg.names_lines += "$($line.Substring(0, $eq).Trim()) = $v"
            continue
        }
        switch ($k) {
            'client_id'             { $cfg.client_id = $v }
            'enabled'               { $cfg.enabled = ($v -match '^(?i:true|1|yes|on)$') }
            'language'              { if ($v -match '^(?i:fr|en)$') { $cfg.language = $v.ToLowerInvariant() } }
            'activity_type'         { if ($v -match '^(?i:playing|watching|listening|competing)$') { $cfg.activity_type = $v.ToLowerInvariant() } }
            'update_interval_sec'   { $n = 5; if ([int]::TryParse($v, [ref]$n)) { $cfg.update_interval_sec = [Math]::Max(5, [Math]::Min(300, $n)) } }
            'show_character'        { $cfg.show_character = ($v -match '^(?i:true|1|yes|on)$') }
            'show_vehicle'          { $cfg.show_vehicle = ($v -match '^(?i:true|1|yes|on)$') }
            'show_speed'            { $cfg.show_speed = ($v -match '^(?i:true|1|yes|on)$') }
            'show_wanted'           { $cfg.show_wanted = ($v -match '^(?i:true|1|yes|on)$') }
            'show_location'         { $cfg.show_location = ($v -match '^(?i:true|1|yes|on)$') }
            'show_time_weather'     { $cfg.show_time_weather = ($v -match '^(?i:true|1|yes|on)$') }
            'show_small_image'      { $cfg.show_small_image = ($v -match '^(?i:true|1|yes|on)$') }
            'large_image_key'       { $cfg.large_image_key = $v }
            'large_image_text'      { $cfg.large_image_text = $v }
            'custom_character_name' { $cfg.custom_character_name = $v }
        }
    }
    return $cfg
}

function Write-DrpcIni {
    param([string]$Path, [hashtable]$Cfg)
    $b = { param([bool]$x) if ($x) { 'true' } else { 'false' } }
    $sb = [System.Text.StringBuilder]::new()
    [void]$sb.AppendLine('; Discord Rich Presence for GTA VI (VISE plugin). Save as UTF-8.')
    [void]$sb.AppendLine('; A comment needs its own line. Changes apply live in-game (no restart needed).')
    [void]$sb.AppendLine('')
    [void]$sb.AppendLine('[discord-rpc]')
    [void]$sb.AppendLine('; Application ID from https://discord.com/developers/applications (locked)')
    [void]$sb.AppendLine("client_id = $($Cfg.client_id)")
    [void]$sb.AppendLine("enabled = $(& $b $Cfg.enabled)")
    [void]$sb.AppendLine('; en or fr')
    [void]$sb.AppendLine("language = $($Cfg.language)")
    [void]$sb.AppendLine('; playing, watching, listening, or competing')
    [void]$sb.AppendLine("activity_type = $($Cfg.activity_type)")
    [void]$sb.AppendLine('; Minimum time between two updates, 5 to 300 seconds')
    [void]$sb.AppendLine("update_interval_sec = $($Cfg.update_interval_sec)")
    [void]$sb.AppendLine('')
    [void]$sb.AppendLine("show_character = $(& $b $Cfg.show_character)")
    [void]$sb.AppendLine("show_vehicle = $(& $b $Cfg.show_vehicle)")
    [void]$sb.AppendLine("show_speed = $(& $b $Cfg.show_speed)")
    [void]$sb.AppendLine("show_wanted = $(& $b $Cfg.show_wanted)")
    [void]$sb.AppendLine("show_location = $(& $b $Cfg.show_location)")
    [void]$sb.AppendLine("show_time_weather = $(& $b $Cfg.show_time_weather)")
    [void]$sb.AppendLine('')
    [void]$sb.AppendLine('; Art asset key and hover text of the large image')
    [void]$sb.AppendLine("large_image_key = $($Cfg.large_image_key)")
    [void]$sb.AppendLine("large_image_text = $($Cfg.large_image_text)")
    [void]$sb.AppendLine('; Small character icon. Before setting it to true, upload art assets named jason and lucia.')
    [void]$sb.AppendLine("show_small_image = $(& $b $Cfg.show_small_image)")
    [void]$sb.AppendLine('')
    [void]$sb.AppendLine('; Name shown when the player model is neither Jason nor Lucia.')
    [void]$sb.AppendLine('; Empty = use the protagonist reported by the game.')
    [void]$sb.AppendLine("custom_character_name = $($Cfg.custom_character_name)")
    [void]$sb.AppendLine('')
    [void]$sb.AppendLine('[names]')
    [void]$sb.AppendLine('; Names for add-on vehicles, or to replace the built-in name of a vehicle or a street:')
    [void]$sb.AppendLine('; 0x1234ABCD = Ocean Drive')
    [void]$sb.AppendLine('; Set log_level = debug in vise.ini to see the unknown hashes in vise.log.')
    foreach ($nline in $Cfg.names_lines) {
        $t = $nline.Trim()
        if ($t -ne '' -and -not $t.StartsWith(';') -and -not $t.StartsWith('#')) {
            [void]$sb.AppendLine($t)
        }
    }

    $parent = Split-Path -Parent $Path
    if ($parent -and -not (Test-Path -LiteralPath $parent)) {
        New-Item -ItemType Directory -Force -Path $parent | Out-Null
    }
    $tmp = "$Path.tmp"
    [System.IO.File]::WriteAllText($tmp, $sb.ToString(), [System.Text.UTF8Encoding]::new($false))
    Move-Item -Force -LiteralPath $tmp -Destination $Path
}

$iniStamp = [System.IO.File]::GetLastWriteTimeUtc($targetIni)
$cfg = Read-DrpcIni $targetIni
$bmpLogo  = Load-BitmapSafe (Resolve-AssetPath 'gtavi_logo.png')
$bmpJason = Load-BitmapSafe (Resolve-AssetPath 'jason.png')
$bmpLucia = Load-BitmapSafe (Resolve-AssetPath 'lucia.png')

[xml]$xaml = @"
<Window xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
        xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml"
        Title="GTA VI · Discord Rich Presence"
        Width="820" Height="644"
        WindowStartupLocation="CenterScreen"
        WindowStyle="None" AllowsTransparency="True" Background="Transparent"
        ResizeMode="NoResize" FontFamily="Segoe UI">

  <Window.Resources>
    <!-- Modern Pill Toggle Switch -->
    <Style x:Key="PillToggle" TargetType="CheckBox">
      <Setter Property="Foreground" Value="#E3E5E8"/>
      <Setter Property="FontSize" Value="13"/>
      <Setter Property="Cursor" Value="Hand"/>
      <Setter Property="Margin" Value="0,4,0,4"/>
      <Setter Property="Template">
        <Setter.Value>
          <ControlTemplate TargetType="CheckBox">
            <DockPanel LastChildFill="True">
              <Border x:Name="Track" DockPanel.Dock="Right" Width="40" Height="22" CornerRadius="11"
                      Background="#4E5058" VerticalAlignment="Center" Margin="10,0,0,0">
                <Ellipse x:Name="Thumb" Width="16" Height="16" Fill="#FFFFFF"
                         HorizontalAlignment="Left" Margin="3,0,0,0"/>
              </Border>
              <ContentPresenter VerticalAlignment="Center" HorizontalAlignment="Left"/>
            </DockPanel>
            <ControlTemplate.Triggers>
              <Trigger Property="IsChecked" Value="True">
                <Setter TargetName="Track" Property="Background" Value="#23A55A"/>
                <Setter TargetName="Thumb" Property="HorizontalAlignment" Value="Right"/>
                <Setter TargetName="Thumb" Property="Margin" Value="0,0,3,0"/>
              </Trigger>
              <Trigger Property="IsMouseOver" Value="True">
                <Setter Property="Foreground" Value="#FFFFFF"/>
              </Trigger>
            </ControlTemplate.Triggers>
          </ControlTemplate>
        </Setter.Value>
      </Setter>
    </Style>

    <!-- Segmented Pill RadioButton -->
    <Style x:Key="SegPill" TargetType="RadioButton">
      <Setter Property="Foreground" Value="#B5BAC1"/>
      <Setter Property="FontSize" Value="12"/>
      <Setter Property="FontWeight" Value="SemiBold"/>
      <Setter Property="Cursor" Value="Hand"/>
      <Setter Property="Margin" Value="2"/>
      <Setter Property="Template">
        <Setter.Value>
          <ControlTemplate TargetType="RadioButton">
            <Border x:Name="Bg" CornerRadius="7" Padding="10,6" Background="Transparent">
              <ContentPresenter HorizontalAlignment="Center" VerticalAlignment="Center"/>
            </Border>
            <ControlTemplate.Triggers>
              <Trigger Property="IsChecked" Value="True">
                <Setter TargetName="Bg" Property="Background" Value="#5865F2"/>
                <Setter Property="Foreground" Value="#FFFFFF"/>
              </Trigger>
              <MultiTrigger>
                <MultiTrigger.Conditions>
                  <Condition Property="IsMouseOver" Value="True"/>
                  <Condition Property="IsChecked" Value="False"/>
                </MultiTrigger.Conditions>
                <Setter TargetName="Bg" Property="Background" Value="#35373C"/>
                <Setter Property="Foreground" Value="#F2F3F5"/>
              </MultiTrigger>
            </ControlTemplate.Triggers>
          </ControlTemplate>
        </Setter.Value>
      </Setter>
    </Style>

    <!-- Rounded Dark TextBox -->
    <Style x:Key="DarkInput" TargetType="TextBox">
      <Setter Property="Background" Value="#141518"/>
      <Setter Property="Foreground" Value="#F2F3F5"/>
      <Setter Property="CaretBrush" Value="#FFFFFF"/>
      <Setter Property="BorderBrush" Value="#2E3035"/>
      <Setter Property="BorderThickness" Value="1"/>
      <Setter Property="Padding" Value="9,6"/>
      <Setter Property="FontSize" Value="12.5"/>
      <Setter Property="Template">
        <Setter.Value>
          <ControlTemplate TargetType="TextBox">
            <Border x:Name="Bd" CornerRadius="7" Background="{TemplateBinding Background}"
                    BorderBrush="{TemplateBinding BorderBrush}" BorderThickness="{TemplateBinding BorderThickness}">
              <ScrollViewer x:Name="PART_ContentHost" Margin="{TemplateBinding Padding}"/>
            </Border>
            <ControlTemplate.Triggers>
              <Trigger Property="IsKeyboardFocused" Value="True">
                <Setter TargetName="Bd" Property="BorderBrush" Value="#5865F2"/>
              </Trigger>
              <Trigger Property="IsReadOnly" Value="True">
                <Setter TargetName="Bd" Property="Background" Value="#18191D"/>
                <Setter Property="Foreground" Value="#80848E"/>
              </Trigger>
            </ControlTemplate.Triggers>
          </ControlTemplate>
        </Setter.Value>
      </Setter>
    </Style>

    <!-- Primary Blurple Button -->
    <Style x:Key="PrimaryBtn" TargetType="Button">
      <Setter Property="Background" Value="#5865F2"/>
      <Setter Property="Foreground" Value="#FFFFFF"/>
      <Setter Property="FontSize" Value="13"/>
      <Setter Property="FontWeight" Value="SemiBold"/>
      <Setter Property="Cursor" Value="Hand"/>
      <Setter Property="Template">
        <Setter.Value>
          <ControlTemplate TargetType="Button">
            <Border x:Name="Bd" CornerRadius="8" Background="{TemplateBinding Background}" Padding="18,9">
              <ContentPresenter HorizontalAlignment="Center" VerticalAlignment="Center"/>
            </Border>
            <ControlTemplate.Triggers>
              <Trigger Property="IsMouseOver" Value="True">
                <Setter TargetName="Bd" Property="Background" Value="#4752C4"/>
              </Trigger>
              <Trigger Property="IsPressed" Value="True">
                <Setter TargetName="Bd" Property="Background" Value="#3C45A5"/>
              </Trigger>
            </ControlTemplate.Triggers>
          </ControlTemplate>
        </Setter.Value>
      </Setter>
    </Style>

    <!-- Secondary Dark Button -->
    <Style x:Key="SecondaryBtn" TargetType="Button">
      <Setter Property="Background" Value="#2B2D31"/>
      <Setter Property="Foreground" Value="#E3E5E8"/>
      <Setter Property="FontSize" Value="12.5"/>
      <Setter Property="FontWeight" Value="SemiBold"/>
      <Setter Property="Cursor" Value="Hand"/>
      <Setter Property="Template">
        <Setter.Value>
          <ControlTemplate TargetType="Button">
            <Border x:Name="Bd" CornerRadius="8" Background="{TemplateBinding Background}"
                    BorderBrush="#3F4147" BorderThickness="1" Padding="14,8">
              <ContentPresenter HorizontalAlignment="Center" VerticalAlignment="Center"/>
            </Border>
            <ControlTemplate.Triggers>
              <Trigger Property="IsMouseOver" Value="True">
                <Setter TargetName="Bd" Property="Background" Value="#383A40"/>
                <Setter Property="Foreground" Value="#FFFFFF"/>
              </Trigger>
              <Trigger Property="IsEnabled" Value="False">
                <Setter Property="Opacity" Value="0.45"/>
              </Trigger>
            </ControlTemplate.Triggers>
          </ControlTemplate>
        </Setter.Value>
      </Setter>
    </Style>

    <!-- Titlebar Window Button -->
    <Style x:Key="WinBtn" TargetType="Button">
      <Setter Property="Width" Value="30"/>
      <Setter Property="Height" Value="26"/>
      <Setter Property="Foreground" Value="#B5BAC1"/>
      <Setter Property="Background" Value="Transparent"/>
      <Setter Property="FontSize" Value="13"/>
      <Setter Property="Cursor" Value="Hand"/>
      <Setter Property="Template">
        <Setter.Value>
          <ControlTemplate TargetType="Button">
            <Border x:Name="Bd" CornerRadius="6" Background="{TemplateBinding Background}">
              <ContentPresenter HorizontalAlignment="Center" VerticalAlignment="Center"/>
            </Border>
            <ControlTemplate.Triggers>
              <Trigger Property="IsMouseOver" Value="True">
                <Setter TargetName="Bd" Property="Background" Value="#35373C"/>
                <Setter Property="Foreground" Value="#FFFFFF"/>
              </Trigger>
            </ControlTemplate.Triggers>
          </ControlTemplate>
        </Setter.Value>
      </Setter>
    </Style>
  </Window.Resources>

  <!-- Outer Rounded Shell with DropShadow -->
  <Border CornerRadius="14" Background="#1A1B1E" BorderBrush="#2E3038" BorderThickness="1" Margin="10">
    <Border.Effect>
      <DropShadowEffect Color="#000000" BlurRadius="18" ShadowDepth="4" Opacity="0.55"/>
    </Border.Effect>
    <Grid>
      <Grid.RowDefinitions>
        <RowDefinition Height="3"/>
        <RowDefinition Height="52"/>
        <RowDefinition Height="*"/>
        <RowDefinition Height="56"/>
      </Grid.RowDefinitions>

      <!-- Vice City Sunset Top Accent Bar -->
      <Border Grid.Row="0" CornerRadius="14,14,0,0">
        <Border.Background>
          <LinearGradientBrush StartPoint="0,0" EndPoint="1,0">
            <GradientStop Color="#FF5E9C" Offset="0.0"/>
            <GradientStop Color="#A855F7" Offset="0.5"/>
            <GradientStop Color="#5865F2" Offset="1.0"/>
          </LinearGradientBrush>
        </Border.Background>
      </Border>

      <!-- Custom Draggable Header -->
      <Grid x:Name="DragBar" Grid.Row="1" Background="Transparent" Margin="20,0,14,0">
        <StackPanel Orientation="Horizontal" VerticalAlignment="Center">
          <Border Width="28" Height="28" CornerRadius="7" Background="#25272C" Margin="0,0,10,0">
            <Image x:Name="HdrLogo" Width="22" Height="22" RenderOptions.BitmapScalingMode="HighQuality"/>
          </Border>
          <StackPanel VerticalAlignment="Center">
            <StackPanel Orientation="Horizontal">
              <TextBlock Text="GTA VI" FontSize="15" FontWeight="Bold" Foreground="#FFFFFF"/>
              <TextBlock Text=" · Discord Rich Presence" FontSize="15" FontWeight="SemiBold" Foreground="#B5BAC1"/>
            </StackPanel>
            <TextBlock x:Name="TxtPath" FontSize="10.5" Foreground="#6D6F78" TextTrimming="CharacterEllipsis" MaxWidth="560"/>
          </StackPanel>
        </StackPanel>
        <StackPanel Orientation="Horizontal" HorizontalAlignment="Right" VerticalAlignment="Center">
          <Button x:Name="BtnMin" Content="—" Style="{StaticResource WinBtn}" Margin="0,0,4,0"/>
          <Button x:Name="BtnClose" Content="✕" Style="{StaticResource WinBtn}"/>
        </StackPanel>
      </Grid>

      <!-- Main 2-Column Content -->
      <Grid Grid.Row="2" Margin="20,4,20,10">
        <Grid.ColumnDefinitions>
          <ColumnDefinition Width="1.08*"/>
          <ColumnDefinition Width="14"/>
          <ColumnDefinition Width="0.92*"/>
        </Grid.ColumnDefinitions>

        <!-- LEFT COLUMN: Live Preview + Mode/Language + Assets -->
        <StackPanel Grid.Column="0">
          <!-- Discord Activity Card Preview -->
          <Border CornerRadius="12" Padding="15" Margin="0,0,0,12" BorderBrush="#312A42" BorderThickness="1">
            <Border.Background>
              <LinearGradientBrush StartPoint="0,0" EndPoint="1,1">
                <GradientStop Color="#1F162B" Offset="0.0"/>
                <GradientStop Color="#131419" Offset="0.65"/>
                <GradientStop Color="#111216" Offset="1.0"/>
              </LinearGradientBrush>
            </Border.Background>
            <StackPanel>
              <DockPanel Margin="0,0,0,10">
                <TextBlock x:Name="PrevHeader" Text="PLAYING A GAME" FontSize="10.5" FontWeight="Bold" Foreground="#B5BAC1" VerticalAlignment="Center"/>
                <StackPanel Orientation="Horizontal" HorizontalAlignment="Right">
                  <RadioButton x:Name="RbPrevJason" Content="Jason" GroupName="PrevChar" IsChecked="True" Style="{StaticResource SegPill}" Padding="6,2" FontSize="10.5"/>
                  <RadioButton x:Name="RbPrevLucia" Content="Lucia" GroupName="PrevChar" Style="{StaticResource SegPill}" Padding="6,2" FontSize="10.5"/>
                </StackPanel>
              </DockPanel>
              <Grid>
                <Grid.ColumnDefinitions>
                  <ColumnDefinition Width="82"/>
                  <ColumnDefinition Width="*"/>
                </Grid.ColumnDefinitions>
                <!-- Large Image + Small Avatar Badge -->
                <Grid Grid.Column="0" Width="72" Height="72" HorizontalAlignment="Left">
                  <Border Width="70" Height="70" CornerRadius="12" Background="#232429" HorizontalAlignment="Left" VerticalAlignment="Top" Padding="4">
                    <Image x:Name="ImgPrevLarge" RenderOptions.BitmapScalingMode="HighQuality" Stretch="Uniform"/>
                  </Border>
                  <Border x:Name="SmallBadge" Width="26" Height="26" CornerRadius="13" Background="#111216"
                          BorderBrush="#111216" BorderThickness="2" HorizontalAlignment="Right" VerticalAlignment="Bottom">
                    <Ellipse Width="22" Height="22">
                      <Ellipse.Fill>
                        <ImageBrush x:Name="BrushSmallAvatar" Stretch="UniformToFill"/>
                      </Ellipse.Fill>
                    </Ellipse>
                  </Border>
                </Grid>
                <StackPanel Grid.Column="1" VerticalAlignment="Center">
                  <TextBlock x:Name="PrevTitle" Text="Grand Theft Auto VI" FontWeight="Bold" FontSize="14.5" Foreground="#FFFFFF"/>
                  <TextBlock x:Name="PrevDetails" FontSize="12.5" Foreground="#DBDEE1" Margin="0,2,0,0" TextTrimming="CharacterEllipsis"/>
                  <TextBlock x:Name="PrevState" FontSize="12.5" Foreground="#B5BAC1" Margin="0,1,0,0" TextTrimming="CharacterEllipsis"/>
                  <TextBlock x:Name="PrevTimer" Text="🎮 04:01" FontSize="11.5" FontWeight="SemiBold" Foreground="#23A55A" Margin="0,3,0,0"/>
                </StackPanel>
              </Grid>
            </StackPanel>
          </Border>

          <!-- Mode & Language Segmented Card -->
          <Border Background="#22242A" CornerRadius="10" Padding="13" Margin="0,0,0,12" BorderBrush="#2D2F36" BorderThickness="1">
            <StackPanel>
              <TextBlock Text="STATUS MODE" FontSize="10.5" FontWeight="Bold" Foreground="#80848E" Margin="0,0,0,6"/>
              <Border Background="#141518" CornerRadius="9" Padding="3" Margin="0,0,0,10">
                <UniformGrid Columns="4">
                  <RadioButton x:Name="RbModePlay" Content="Playing" GroupName="Mode" Style="{StaticResource SegPill}"/>
                  <RadioButton x:Name="RbModeWatch" Content="Watching" GroupName="Mode" Style="{StaticResource SegPill}"/>
                  <RadioButton x:Name="RbModeListen" Content="Listening" GroupName="Mode" Style="{StaticResource SegPill}"/>
                  <RadioButton x:Name="RbModeCompete" Content="Competing" GroupName="Mode" Style="{StaticResource SegPill}"/>
                </UniformGrid>
              </Border>
              <Grid>
                <Grid.ColumnDefinitions>
                  <ColumnDefinition Width="*"/>
                  <ColumnDefinition Width="12"/>
                  <ColumnDefinition Width="118"/>
                </Grid.ColumnDefinitions>
                <StackPanel Grid.Column="0">
                  <TextBlock Text="LANGUAGE" FontSize="10.5" FontWeight="Bold" Foreground="#80848E" Margin="0,0,0,5"/>
                  <Border Background="#141518" CornerRadius="9" Padding="3">
                    <UniformGrid Columns="2">
                      <RadioButton x:Name="RbLangEn" Content="English (EN)" GroupName="Lang" Style="{StaticResource SegPill}"/>
                      <RadioButton x:Name="RbLangFr" Content="Français (FR)" GroupName="Lang" Style="{StaticResource SegPill}"/>
                    </UniformGrid>
                  </Border>
                </StackPanel>
                <StackPanel Grid.Column="2">
                  <TextBlock Text="INTERVAL (5-300s)" FontSize="10.5" FontWeight="Bold" Foreground="#80848E" Margin="0,0,0,5"/>
                  <TextBox x:Name="TxtInterval" Style="{StaticResource DarkInput}" Height="34" Padding="9,4" VerticalContentAlignment="Center"/>
                </StackPanel>
              </Grid>
            </StackPanel>
          </Border>

          <!-- Locked Client ID + Assets -->
          <Border Background="#22242A" CornerRadius="10" Padding="13" BorderBrush="#2D2F36" BorderThickness="1">
            <Grid>
              <Grid.ColumnDefinitions>
                <ColumnDefinition Width="*"/>
                <ColumnDefinition Width="10"/>
                <ColumnDefinition Width="*"/>
              </Grid.ColumnDefinitions>
              <Grid.RowDefinitions>
                <RowDefinition Height="Auto"/>
                <RowDefinition Height="Auto"/>
              </Grid.RowDefinitions>
              <StackPanel Grid.Row="0" Grid.Column="0" Margin="0,0,0,8">
                <TextBlock x:Name="LblClientId" Text="CLIENT ID (LOCKED)" FontSize="10" FontWeight="Bold" Foreground="#80848E" Margin="0,0,0,4"/>
                <TextBox x:Name="TxtClientId" Style="{StaticResource DarkInput}" IsReadOnly="True"/>
              </StackPanel>
              <StackPanel Grid.Row="0" Grid.Column="2" Margin="0,0,0,8">
                <TextBlock Text="LARGE IMAGE KEY" FontSize="10" FontWeight="Bold" Foreground="#80848E" Margin="0,0,0,4"/>
                <TextBox x:Name="TxtLargeKey" Style="{StaticResource DarkInput}"/>
              </StackPanel>
              <StackPanel Grid.Row="1" Grid.Column="0">
                <TextBlock Text="TOOLTIP TEXT" FontSize="10" FontWeight="Bold" Foreground="#80848E" Margin="0,0,0,4"/>
                <TextBox x:Name="TxtLargeText" Style="{StaticResource DarkInput}"/>
              </StackPanel>
              <StackPanel Grid.Row="1" Grid.Column="2">
                <TextBlock Text="CUSTOM PED NAME" FontSize="10" FontWeight="Bold" Foreground="#80848E" Margin="0,0,0,4"/>
                <TextBox x:Name="TxtCustomChar" Style="{StaticResource DarkInput}"/>
              </StackPanel>
            </Grid>
          </Border>
        </StackPanel>

        <!-- RIGHT COLUMN: Master Switch + Display Toggles + Custom [names] -->
        <StackPanel Grid.Column="2">
          <!-- Master Enable Card -->
          <Border Background="#22242A" CornerRadius="10" Padding="13,10" Margin="0,0,0,12" BorderBrush="#2D2F36" BorderThickness="1">
            <CheckBox x:Name="ChkEnabled" Content="Discord RPC Enabled (live)" Style="{StaticResource PillToggle}" FontWeight="SemiBold"/>
          </Border>

          <!-- Display Toggles Card -->
          <Border Background="#22242A" CornerRadius="10" Padding="13,11" Margin="0,0,0,12" BorderBrush="#2D2F36" BorderThickness="1">
            <StackPanel>
              <TextBlock x:Name="LblDisplayed" Text="DISPLAYED INFO" FontSize="10.5" FontWeight="Bold" Foreground="#80848E" Margin="0,0,0,6"/>
              <CheckBox x:Name="ChkChar" Content="Character (Jason / Lucia)" Style="{StaticResource PillToggle}"/>
              <CheckBox x:Name="ChkSmallImg" Content="Small avatar icon (jason / lucia)" Style="{StaticResource PillToggle}"/>
              <CheckBox x:Name="ChkVeh" Content="Vehicle name" Style="{StaticResource PillToggle}"/>
              <CheckBox x:Name="ChkSpeed" Content="Driving speed (km/h)" Style="{StaticResource PillToggle}"/>
              <CheckBox x:Name="ChkWanted" Content="Wanted stars" Style="{StaticResource PillToggle}"/>
              <CheckBox x:Name="ChkLoc" Content="Location (district &amp; street)" Style="{StaticResource PillToggle}"/>
              <CheckBox x:Name="ChkTimeWeather" Content="In-game time &amp; weather" Style="{StaticResource PillToggle}"/>
            </StackPanel>
          </Border>

          <!-- Custom [names] Overrides Card -->
          <Border Background="#22242A" CornerRadius="10" Padding="13,10" BorderBrush="#2D2F36" BorderThickness="1">
            <StackPanel>
              <TextBlock x:Name="LblNames" Text="CUSTOM [names] (0xHASH = Name)" FontSize="10" FontWeight="Bold" Foreground="#80848E" Margin="0,0,0,5"/>
              <TextBox x:Name="TxtNames" Style="{StaticResource DarkInput}" AcceptsReturn="True" Height="108"
                       VerticalScrollBarVisibility="Auto" FontFamily="Consolas" FontSize="11.5"/>
            </StackPanel>
          </Border>
        </StackPanel>
      </Grid>

      <!-- Bottom Action Footer -->
      <Border Grid.Row="3" Background="#141518" CornerRadius="0,0,14,14" BorderBrush="#26282E" BorderThickness="0,1,0,0" Padding="20,0">
        <DockPanel VerticalAlignment="Center">
          <TextBlock x:Name="TxtStatus" VerticalAlignment="Center" Foreground="#23A55A" FontSize="12" DockPanel.Dock="Left" Text="Ready · live sync with game"/>
          <StackPanel Orientation="Horizontal" HorizontalAlignment="Right">
            <Button x:Name="BtnTest" Content="Test Live (15s)" Style="{StaticResource SecondaryBtn}" Margin="0,0,10,0"/>
            <Button x:Name="BtnSave" Content="Save &amp; Apply Live" Style="{StaticResource PrimaryBtn}"/>
          </StackPanel>
        </DockPanel>
      </Border>
    </Grid>
  </Border>
</Window>
"@

$reader = New-Object System.Xml.XmlNodeReader $xaml
$window = [Windows.Markup.XamlReader]::Load($reader)

$el = @{}
foreach ($name in @(
    'DragBar','HdrLogo','TxtPath','BtnMin','BtnClose',
    'PrevHeader','RbPrevJason','RbPrevLucia','ImgPrevLarge','SmallBadge','BrushSmallAvatar',
    'PrevTitle','PrevDetails','PrevState','PrevTimer',
    'RbModePlay','RbModeWatch','RbModeListen','RbModeCompete',
    'RbLangEn','RbLangFr','TxtInterval',
    'TxtClientId','LblClientId','TxtLargeKey','TxtLargeText','TxtCustomChar',
    'ChkEnabled','LblDisplayed','ChkChar','ChkSmallImg','ChkVeh','ChkSpeed','ChkWanted','ChkLoc','ChkTimeWeather',
    'LblNames','TxtNames','TxtStatus','BtnTest','BtnSave'
)) {
    $el[$name] = $window.FindName($name)
}

# Window drag & chrome buttons
$el.DragBar.Add_MouseLeftButtonDown({ $window.DragMove() })
$el.BtnMin.Add_Click({ $window.WindowState = 'Minimized' })
$el.BtnClose.Add_Click({ $window.Close() })

if ($bmpLogo) {
    $el.HdrLogo.Source = $bmpLogo
    $el.ImgPrevLarge.Source = $bmpLogo
}

$el.TxtPath.Text = $targetIni
if (-not $testExe) { $el.BtnTest.IsEnabled = $false }

# ini key -> control
$textBoxes = @{
    client_id = 'TxtClientId'; update_interval_sec = 'TxtInterval'; names_lines = 'TxtNames'
    large_image_key = 'TxtLargeKey'; large_image_text = 'TxtLargeText'; custom_character_name = 'TxtCustomChar'
}
$checkBoxes = @{
    enabled = 'ChkEnabled'; show_character = 'ChkChar'; show_small_image = 'ChkSmallImg'; show_vehicle = 'ChkVeh'
    show_speed = 'ChkSpeed'; show_wanted = 'ChkWanted'; show_location = 'ChkLoc'; show_time_weather = 'ChkTimeWeather'
}
$radioButtons = @{
    activity_type = @{ playing = 'RbModePlay'; watching = 'RbModeWatch'; listening = 'RbModeListen'; competing = 'RbModeCompete' }
    language      = @{ en = 'RbLangEn'; fr = 'RbLangFr' }
}

# Shows $New in the window. With $Old, touches only the settings that differ between the two, so that
# unsaved choices stay, and skips a text box that no longer shows $Old: the user is editing it.
$showConfig = {
    param($Old, $New)
    foreach ($key in $textBoxes.Keys) {
        $box = $el[$textBoxes[$key]]
        if ($Old -and $box.Text -cne ($Old[$key] -join "`r`n")) { continue }
        $text = $New[$key] -join "`r`n"
        if ($box.Text -cne $text) { $box.Text = $text }
    }
    foreach ($key in $checkBoxes.Keys) {
        if (-not $Old -or $Old[$key] -ne $New[$key]) { $el[$checkBoxes[$key]].IsChecked = $New[$key] }
    }
    foreach ($key in $radioButtons.Keys) {
        if (-not $Old -or $Old[$key] -ne $New[$key]) { $el[$radioButtons[$key][$New[$key]]].IsChecked = $true }
    }
}
& $showConfig $null $cfg

$getMode = {
    if ($el.RbModeWatch.IsChecked)   { return 'watching' }
    if ($el.RbModeListen.IsChecked)  { return 'listening' }
    if ($el.RbModeCompete.IsChecked) { return 'competing' }
    return 'playing'
}

$updateUiLang = {
    $isFr = [bool]$el.RbLangFr.IsChecked
    if ($isFr) {
        $el.LblClientId.Text     = 'CLIENT ID (VERROUILLÉ)'
        $el.ChkEnabled.Content   = 'Discord RPC actif (live)'
        $el.LblDisplayed.Text    = 'INFORMATIONS AFFICHÉES'
        $el.ChkChar.Content      = 'Personnage (Jason / Lucia)'
        $el.ChkSmallImg.Content  = 'Petite icône avatar (jason / lucia)'
        $el.ChkVeh.Content       = 'Nom du véhicule'
        $el.ChkSpeed.Content     = 'Vitesse (km/h)'
        $el.ChkWanted.Content    = 'Étoiles de recherche'
        $el.ChkLoc.Content       = 'Quartier & rue (Leonida)'
        $el.ChkTimeWeather.Content = 'Heure en jeu & météo'
        $el.LblNames.Text        = 'NOMS PERSO [names] (0xHASH = Nom)'
        $el.BtnSave.Content      = 'Enregistrer & Appliquer'
        $el.TxtStatus.Text       = 'Prêt · synchro en direct avec le jeu'
    } else {
        $el.LblClientId.Text     = 'CLIENT ID (LOCKED)'
        $el.ChkEnabled.Content   = 'Discord RPC Enabled (live)'
        $el.LblDisplayed.Text    = 'DISPLAYED INFO'
        $el.ChkChar.Content      = 'Character (Jason / Lucia)'
        $el.ChkSmallImg.Content  = 'Small avatar icon (jason / lucia)'
        $el.ChkVeh.Content       = 'Vehicle name'
        $el.ChkSpeed.Content     = 'Driving speed (km/h)'
        $el.ChkWanted.Content    = 'Wanted stars'
        $el.ChkLoc.Content       = 'Location (district & street)'
        $el.ChkTimeWeather.Content = 'In-game time & weather'
        $el.LblNames.Text        = 'CUSTOM [names] (0xHASH = Name)'
        $el.BtnSave.Content      = 'Save & Apply Live'
        $el.TxtStatus.Text       = 'Ready · live sync with game'
    }
    $el.TxtStatus.Foreground = '#23A55A'
}

$updatePreview = {
    $isFr = [bool]$el.RbLangFr.IsChecked
    $mode = & $getMode
    $isLucia = [bool]$el.RbPrevLucia.IsChecked
    $charName = if ($isLucia) { 'Lucia' } else { 'Jason' }

    $headerMapEn = @{ playing = 'PLAYING A GAME'; watching = 'WATCHING'; listening = 'LISTENING TO'; competing = 'COMPETING IN' }
    $headerMapFr = @{ playing = 'JOUE À'; watching = 'REGARDE'; listening = 'ÉCOUTE'; competing = 'PARTICIPE À' }
    $el.PrevHeader.Text = if ($isFr) { $headerMapFr[$mode] } else { $headerMapEn[$mode] }

    $showBadge = ([bool]$el.ChkEnabled.IsChecked) -and ([bool]$el.ChkChar.IsChecked) -and ([bool]$el.ChkSmallImg.IsChecked)
    $el.SmallBadge.Visibility = if ($showBadge) { 'Visible' } else { 'Collapsed' }
    if ($showBadge) {
        $avatarBmp = if ($isLucia) { $bmpLucia } else { $bmpJason }
        if ($avatarBmp) { $el.BrushSmallAvatar.ImageSource = $avatarBmp }
    }

    if (-not $el.ChkEnabled.IsChecked) {
        $el.PrevTitle.Text = 'Grand Theft Auto VI'
        $el.PrevDetails.Text = if ($isFr) { '(Discord RPC désactivé)' } else { '(Discord RPC disabled)' }
        $el.PrevState.Text = ''
        $el.PrevTimer.Text = ''
        return
    }

    $details = @()
    if ($el.ChkChar.IsChecked) { $details += $charName }
    if ($el.ChkVeh.IsChecked) {
        $v = if ($isFr) { 'En véhicule : Grotti Itali RSX' } else { 'Driving Grotti Itali RSX' }
        if ($el.ChkSpeed.IsChecked) { $v += ' (142 km/h)' }
        $details += $v
    } else {
        $v = if ($isFr) { 'En véhicule' } else { 'In a vehicle' }
        if ($el.ChkSpeed.IsChecked) { $v += ' (142 km/h)' }
        $details += $v
    }

    $state = @()
    if ($el.ChkWanted.IsChecked) { $state += ([char]0x2605 + [char]0x2605) }
    if ($el.ChkLoc.IsChecked) { $state += 'Ocean Beach, Vice City' }
    if ($el.ChkTimeWeather.IsChecked) {
        $tw = if ($isFr) { '13:09 · Ensoleillé' } else { '13:09 · Sunny' }
        $state += $tw
    }

    $el.PrevTitle.Text = if ($el.TxtLargeText.Text.Trim()) { $el.TxtLargeText.Text.Trim() } else { 'Grand Theft Auto VI' }
    $el.PrevDetails.Text = ($details -join ' · ')
    $el.PrevState.Text = ($state -join ' · ')
    $el.PrevTimer.Text = if ($isFr) { '04:01 écoulé' } else { '04:01 elapsed' }
}

foreach ($chk in @($el.ChkEnabled,$el.ChkChar,$el.ChkSmallImg,$el.ChkVeh,$el.ChkSpeed,$el.ChkWanted,$el.ChkLoc,$el.ChkTimeWeather)) {
    $chk.Add_Checked($updatePreview)
    $chk.Add_Unchecked($updatePreview)
}
foreach ($rb in @($el.RbModePlay,$el.RbModeWatch,$el.RbModeListen,$el.RbModeCompete,$el.RbPrevJason,$el.RbPrevLucia)) {
    $rb.Add_Checked($updatePreview)
}
foreach ($rb in @($el.RbLangEn,$el.RbLangFr)) {
    $rb.Add_Checked({ & $updateUiLang; & $updatePreview })
}
$el.TxtLargeText.Add_TextChanged($updatePreview)
& $updateUiLang
& $updatePreview

# Brings in a change made outside this window: the in-game menu (F4) or a text editor.
$syncFromIni = {
    if (-not (Test-Path -LiteralPath $targetIni)) { return }
    $stamp = [System.IO.File]::GetLastWriteTimeUtc($targetIni)
    if ($stamp -eq $script:iniStamp) { return }
    $new = Read-DrpcIni $targetIni
    & $showConfig $script:cfg $new
    $script:cfg = $new
    $script:iniStamp = $stamp
    $t = Get-Date -Format 'HH:mm:ss'
    $el.TxtStatus.Foreground = '#23A55A'
    $el.TxtStatus.Text = if ($el.RbLangFr.IsChecked) { "Actualisé à $t · modifié hors de cette fenêtre" } else { "Refreshed at $t · changed outside this window" }
}

$timer = New-Object System.Windows.Threading.DispatcherTimer
$timer.Interval = [TimeSpan]::FromSeconds(2)
# File busy: the stamp stays the same, so the next tick tries again.
$timer.Add_Tick({ try { & $syncFromIni } catch { } })
$timer.Start()

$el.BtnSave.Add_Click({
    try {
        & $syncFromIni # never write over an in-game change that the timer has not seen yet
        $isFr = [bool]$el.RbLangFr.IsChecked
        $interval = 5
        if (-not [int]::TryParse($el.TxtInterval.Text.Trim(), [ref]$interval)) {
            $el.TxtStatus.Foreground = '#F23F43'
            $el.TxtStatus.Text = if ($isFr) { 'Intervalle invalide (5 à 300)' } else { 'Invalid interval (5 to 300)' }
            return
        }
        $interval = [Math]::Max(5, [Math]::Min(300, $interval))
        $el.TxtInterval.Text = [string]$interval

        $newCfg = @{
            client_id             = $cfg.client_id # locked
            enabled               = [bool]$el.ChkEnabled.IsChecked
            language              = if ($el.RbLangFr.IsChecked) { 'fr' } else { 'en' }
            activity_type         = (& $getMode)
            update_interval_sec   = $interval
            show_character        = [bool]$el.ChkChar.IsChecked
            show_vehicle          = [bool]$el.ChkVeh.IsChecked
            show_speed            = [bool]$el.ChkSpeed.IsChecked
            show_wanted           = [bool]$el.ChkWanted.IsChecked
            show_location         = [bool]$el.ChkLoc.IsChecked
            show_time_weather     = [bool]$el.ChkTimeWeather.IsChecked
            show_small_image      = [bool]$el.ChkSmallImg.IsChecked
            large_image_key       = $el.TxtLargeKey.Text.Trim()
            large_image_text      = $el.TxtLargeText.Text.Trim()
            custom_character_name = $el.TxtCustomChar.Text.Trim()
            names_lines           = @($el.TxtNames.Text -split "`r?`n")
        }
        Write-DrpcIni -Path $targetIni -Cfg $newCfg
        $script:iniStamp = [System.IO.File]::GetLastWriteTimeUtc($targetIni)
        $script:cfg = Read-DrpcIni $targetIni
        & $showConfig $null $script:cfg
        $el.TxtStatus.Foreground = '#23A55A'
        $t = Get-Date -Format 'HH:mm:ss'
        $el.TxtStatus.Text = if ($isFr) { "Enregistré à $t · appliqué en direct" } else { "Saved at $t · applied live" }
    } catch {
        $el.TxtStatus.Foreground = '#F23F43'
        $el.TxtStatus.Text = "Error: $($_.Exception.Message)"
    }
})

$el.BtnTest.Add_Click({
    if (-not $testExe) { return }
    $isFr = [bool]$el.RbLangFr.IsChecked
    if (-not $cfg.client_id) {
        $el.TxtStatus.Foreground = '#F23F43'
        $el.TxtStatus.Text = if ($isFr) { 'client_id est vide dans discord-rpc.ini' } else { 'client_id is empty in discord-rpc.ini' }
        return
    }
    $el.TxtStatus.Foreground = '#949BA4'
    $el.TxtStatus.Text = if ($isFr) { 'Test envoyé sur Discord (15s)...' } else { 'Sending 15s live test to Discord...' }
    Start-Process -FilePath $testExe -ArgumentList @('--live', $cfg.client_id, '15', "`"$targetIni`"") -WindowStyle Hidden
})

[void]$window.ShowDialog()
