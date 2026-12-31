# VIcious Cycle's launcher window (WPF, nothing to install), started by "VIcious Cycle.exe" (launch\starter): splash,
# first-time setup, the Series S / Series X switch and the play button, every launch pick as a drop-down with what it
# does under it, the logo behind a sunset
# landscape, and a ride across it while the game gets ready. Playing and Prepare run launch.ps1 -Window (-PrepareOnly), which reads the picks this
# window writes to last-run.ini (shared with the test launcher, "VIcious Cycle Test.cmd").
#   powershell -STA -NoProfile -ExecutionPolicy Bypass -File launch\launcher.ps1 (no console window)
# Beside this script: launcher.ini (setup done, minimize while playing), game-dir.txt (the game's
# folder), last-run.ini (the picks), profiles.ini (the picks and game settings of the Xbox not in use).
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName PresentationFramework, PresentationCore, WindowsBase, System.Windows.Forms, System.Drawing
# A taskbar group of the launcher's own, not PowerShell's: its button shows the window's icon (our logo) and
# PowerShell's tasks are not listed on it. Set before any window is made; the launcher runs the same without it.
# A program library (DLL) lying in the folder it was started from is not taken for one of Windows' own, by it or by
# what it starts.
try {
    $shell = [AppDomain]::CurrentDomain.DefineDynamicAssembly((New-Object Reflection.AssemblyName 'ViciousShell'), 'Run')
    $shellType = $shell.DefineDynamicModule('ViciousShell').DefineType('ViciousShell', 'Public, Class')
    $setId = $shellType.DefinePInvokeMethod('SetCurrentProcessExplicitAppUserModelID', 'shell32.dll',
        [Reflection.MethodAttributes]'Public, Static, PinvokeImpl', [Reflection.CallingConventions]::Standard, [int], [Type[]]@([string]),
        [Runtime.InteropServices.CallingConvention]::Winapi, [Runtime.InteropServices.CharSet]::Unicode)
    $setId.SetImplementationFlags([Reflection.MethodImplAttributes]::PreserveSig)
    $setDir = $shellType.DefinePInvokeMethod('SetDllDirectoryW', 'kernel32.dll',
        [Reflection.MethodAttributes]'Public, Static, PinvokeImpl', [Reflection.CallingConventions]::Standard, [bool], [Type[]]@([string]),
        [Runtime.InteropServices.CallingConvention]::Winapi, [Runtime.InteropServices.CharSet]::Unicode)
    $setDir.SetImplementationFlags([Reflection.MethodImplAttributes]::PreserveSig)
    $shellType = $shellType.CreateType()
    [void]$shellType::SetDllDirectoryW('')
    [void]$shellType::SetCurrentProcessExplicitAppUserModelID('VIcious.Cycle.Launcher')
} catch { }
$here = $PSScriptRoot
$devKit = Test-Path -LiteralPath (Join-Path $here 'devkit.txt')
$root = Split-Path -Parent $here
. (Join-Path $here 'picks.ps1')
. (Join-Path $here 'fetch.ps1')
. (Join-Path $here 'gamefiles.ps1')
. (Join-Path $here 'update.ps1')
$cutOff = $false
try { $cutOff = Restore-CutOff } catch { }
$iniFile = Join-Path $here 'launcher.ini'
$gameFile = Join-Path $here 'game-dir.txt'
$launchPs = Join-Path $here 'launch.ps1'
$logoFile = Join-Path $root 'loading\logo.png'
$iconFile = Join-Path $root 'icon\vicious.ico'
$errFile = Join-Path $root 'logs\launcher-error.txt'
$progressFile = Join-Path $root 'logs\prepare-progress.txt'

[xml]$xaml = @'
<Window xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
        xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml"
        Title="VICIOUS CYCLE | by BvtterFvcker" Width="1268" Height="911" WindowStyle="None" AllowsTransparency="True"
        Background="Transparent" ResizeMode="NoResize" WindowStartupLocation="CenterScreen" FontFamily="Segoe UI">
  <Window.Resources>
    <LinearGradientBrush x:Key="Neon" StartPoint="0,0" EndPoint="1,1">
      <GradientStop Color="#9D4EDD" Offset="0"/><GradientStop Color="#FF2E97" Offset="1"/>
    </LinearGradientBrush>
    <SolidColorBrush x:Key="Cyan" Color="#00E5FF"/>
    <Style x:Key="Play" TargetType="Button">
      <Setter Property="Foreground" Value="White"/><Setter Property="FontSize" Value="20"/><Setter Property="FontWeight" Value="Bold"/>
      <Setter Property="Cursor" Value="Hand"/><Setter Property="Height" Value="64"/><Setter Property="Margin" Value="0,0,0,14"/>
      <Setter Property="Template"><Setter.Value>
        <ControlTemplate TargetType="Button">
          <Border x:Name="b" CornerRadius="14" Background="{StaticResource Neon}" BorderBrush="#40FFFFFF" BorderThickness="1">
            <Border.Effect><DropShadowEffect x:Name="g" Color="#B026FF" BlurRadius="18" ShadowDepth="0" Opacity="0.6"/></Border.Effect>
            <ContentPresenter HorizontalAlignment="Center" VerticalAlignment="Center"/>
          </Border>
          <ControlTemplate.Triggers>
            <Trigger Property="IsMouseOver" Value="True"><Setter TargetName="b" Property="Opacity" Value="0.92"/>
              <Setter TargetName="b" Property="BorderBrush" Value="#AAFFFFFF"/></Trigger>
            <Trigger Property="IsEnabled" Value="False"><Setter TargetName="b" Property="Opacity" Value="0.35"/></Trigger>
          </ControlTemplate.Triggers>
        </ControlTemplate></Setter.Value></Setter>
    </Style>
    <Style x:Key="Small" TargetType="Button">
      <Setter Property="Foreground" Value="#E6E6EE"/><Setter Property="FontSize" Value="13"/><Setter Property="Cursor" Value="Hand"/>
      <Setter Property="Margin" Value="0,0,10,0"/><Setter Property="Padding" Value="14,7"/>
      <Setter Property="Template"><Setter.Value>
        <ControlTemplate TargetType="Button">
          <Border x:Name="b" CornerRadius="9" Background="#22FFFFFF" BorderBrush="#559D4EDD" BorderThickness="1" Padding="{TemplateBinding Padding}">
            <ContentPresenter HorizontalAlignment="Center" VerticalAlignment="Center"/></Border>
          <ControlTemplate.Triggers>
            <Trigger Property="IsMouseOver" Value="True"><Setter TargetName="b" Property="Background" Value="#409D4EDD"/></Trigger>
            <Trigger Property="IsEnabled" Value="False"><Setter TargetName="b" Property="Opacity" Value="0.4"/></Trigger>
          </ControlTemplate.Triggers>
        </ControlTemplate></Setter.Value></Setter>
    </Style>
    <Style x:Key="KeySlot" TargetType="Button">
      <Setter Property="Foreground" Value="#F0F0F5"/><Setter Property="FontSize" Value="11.5"/><Setter Property="Cursor" Value="Hand"/>
      <Setter Property="Width" Value="58"/><Setter Property="Height" Value="26"/><Setter Property="Margin" Value="4,0,0,0"/>
      <Setter Property="Background" Value="#1FFFFFFF"/><Setter Property="BorderBrush" Value="#559D4EDD"/>
      <Setter Property="ToolTipService.InitialShowDelay" Value="300"/>
      <Setter Property="Template"><Setter.Value>
        <ControlTemplate TargetType="Button">
          <Border x:Name="b" CornerRadius="7" Background="{TemplateBinding Background}" BorderBrush="{TemplateBinding BorderBrush}" BorderThickness="1" Padding="3,0">
            <ContentPresenter HorizontalAlignment="Center" VerticalAlignment="Center"/></Border>
          <ControlTemplate.Triggers>
            <Trigger Property="IsMouseOver" Value="True"><Setter TargetName="b" Property="Background" Value="#409D4EDD"/></Trigger>
          </ControlTemplate.Triggers>
        </ControlTemplate></Setter.Value></Setter>
    </Style>
    <Style x:Key="Danger" TargetType="Button" BasedOn="{StaticResource Small}">
      <Setter Property="Foreground" Value="White"/>
      <Setter Property="Template"><Setter.Value>
        <ControlTemplate TargetType="Button">
          <Border x:Name="b" CornerRadius="9" Background="#B3C62828" BorderBrush="#FFFF5252" BorderThickness="1" Padding="{TemplateBinding Padding}">
            <ContentPresenter HorizontalAlignment="Center" VerticalAlignment="Center"/></Border>
          <ControlTemplate.Triggers>
            <Trigger Property="IsMouseOver" Value="True"><Setter TargetName="b" Property="Background" Value="#E6E53935"/></Trigger>
            <Trigger Property="IsEnabled" Value="False"><Setter TargetName="b" Property="Opacity" Value="0.4"/></Trigger>
          </ControlTemplate.Triggers>
        </ControlTemplate></Setter.Value></Setter>
    </Style>
    <Style x:Key="Switch" TargetType="CheckBox">
      <Setter Property="Foreground" Value="#F0F0F5"/><Setter Property="FontSize" Value="14"/><Setter Property="Cursor" Value="Hand"/>
      <Setter Property="Margin" Value="0,8,0,0"/>
      <Setter Property="Template"><Setter.Value>
        <ControlTemplate TargetType="CheckBox">
          <DockPanel LastChildFill="True">
            <Border x:Name="track" DockPanel.Dock="Right" Width="46" Height="24" CornerRadius="12" Background="#33FFFFFF">
              <Ellipse x:Name="knob" Width="18" Height="18" Fill="White" HorizontalAlignment="Left" Margin="3,0"/></Border>
            <ContentPresenter VerticalAlignment="Center"/>
          </DockPanel>
          <ControlTemplate.Triggers>
            <Trigger Property="IsChecked" Value="True"><Setter TargetName="track" Property="Background" Value="{StaticResource Neon}"/>
              <Setter TargetName="knob" Property="HorizontalAlignment" Value="Right"/></Trigger>
            <Trigger Property="IsEnabled" Value="False"><Setter Property="Opacity" Value="0.4"/></Trigger>
          </ControlTemplate.Triggers>
        </ControlTemplate></Setter.Value></Setter>
    </Style>
    <!-- Series S / Series X: the knob on the side in use, that side's name lit -->
    <Style x:Key="ConsoleSwitch" TargetType="CheckBox">
      <Setter Property="Cursor" Value="Hand"/><Setter Property="Margin" Value="0,16,0,0"/><Setter Property="HorizontalAlignment" Value="Left"/>
      <Setter Property="Template"><Setter.Value>
        <ControlTemplate TargetType="CheckBox">
          <StackPanel Orientation="Horizontal" Background="Transparent">
            <TextBlock x:Name="s" Text="Series S" FontSize="17" FontWeight="Bold" Foreground="White" VerticalAlignment="Center"/>
            <Border x:Name="track" Width="54" Height="28" CornerRadius="14" Margin="12,0" Background="{StaticResource Neon}" BorderBrush="#40FFFFFF" BorderThickness="1">
              <Border.Effect><DropShadowEffect Color="#B026FF" BlurRadius="12" ShadowDepth="0" Opacity="0.6"/></Border.Effect>
              <Ellipse x:Name="knob" Width="20" Height="20" Fill="White" HorizontalAlignment="Left" Margin="3,0"/></Border>
            <TextBlock x:Name="x" Text="Series X" FontSize="17" FontWeight="Bold" Foreground="#66667A" VerticalAlignment="Center"/>
          </StackPanel>
          <ControlTemplate.Triggers>
            <Trigger Property="IsChecked" Value="True"><Setter TargetName="knob" Property="HorizontalAlignment" Value="Right"/>
              <Setter TargetName="s" Property="Foreground" Value="#66667A"/><Setter TargetName="x" Property="Foreground" Value="White"/></Trigger>
            <Trigger Property="IsEnabled" Value="False"><Setter Property="Opacity" Value="0.4"/></Trigger>
          </ControlTemplate.Triggers>
        </ControlTemplate></Setter.Value></Setter>
    </Style>
    <Style x:Key="Row" TargetType="DockPanel"><Setter Property="Margin" Value="0,4"/></Style>
    <Style x:Key="Hint" TargetType="TextBlock">
      <Setter Property="Foreground" Value="#A4A4B8"/><Setter Property="FontSize" Value="12"/><Setter Property="TextWrapping" Value="Wrap"/>
      <Setter Property="Margin" Value="0,0,0,9"/>
    </Style>
    <Style x:Key="Heading" TargetType="TextBlock">
      <Setter Property="Foreground" Value="{StaticResource Cyan}"/><Setter Property="FontSize" Value="12"/><Setter Property="FontWeight" Value="SemiBold"/>
      <Setter Property="Margin" Value="0,10,0,2"/>
    </Style>
    <Style TargetType="ScrollBar">
      <Style.Triggers>
        <Trigger Property="Orientation" Value="Vertical">
          <Setter Property="Width" Value="6"/><Setter Property="MinWidth" Value="6"/>
          <Setter Property="Template"><Setter.Value>
            <ControlTemplate TargetType="ScrollBar">
              <Border CornerRadius="3" Background="#14FFFFFF">
                <Track x:Name="PART_Track" IsDirectionReversed="True">
                  <Track.Thumb><Thumb><Thumb.Template><ControlTemplate TargetType="Thumb">
                    <Border CornerRadius="3" Background="#999D4EDD"/></ControlTemplate></Thumb.Template></Thumb></Track.Thumb>
                </Track></Border>
            </ControlTemplate></Setter.Value></Setter>
        </Trigger>
      </Style.Triggers>
    </Style>
    <Style x:Key="Tabs" TargetType="TabControl">
      <Setter Property="Background" Value="Transparent"/><Setter Property="BorderThickness" Value="0"/><Setter Property="Padding" Value="0"/>
      <Setter Property="Template"><Setter.Value>
        <ControlTemplate TargetType="TabControl">
          <DockPanel>
            <Border DockPanel.Dock="Top" BorderBrush="#5900E5FF" BorderThickness="0,0,0,1" Padding="0,0,0,3" Margin="0,0,0,6">
              <WrapPanel IsItemsHost="True"/></Border>
            <ContentPresenter ContentSource="SelectedContent" MinHeight="196"/>
          </DockPanel>
        </ControlTemplate></Setter.Value></Setter>
    </Style>
    <Style TargetType="TabItem">
      <Setter Property="Cursor" Value="Hand"/>
      <Setter Property="Template"><Setter.Value>
        <ControlTemplate TargetType="TabItem">
          <Border x:Name="b" CornerRadius="9" Background="#12FFFFFF" BorderBrush="#339D4EDD" BorderThickness="1" Padding="9,5" Margin="0,0,5,6">
            <ContentPresenter x:Name="h" ContentSource="Header" HorizontalAlignment="Center" VerticalAlignment="Center"
                              TextElement.Foreground="#B8B8CC" TextElement.FontSize="12.5" TextElement.FontWeight="SemiBold"/></Border>
          <ControlTemplate.Triggers>
            <Trigger Property="IsMouseOver" Value="True"><Setter TargetName="b" Property="Background" Value="#339D4EDD"/></Trigger>
            <Trigger Property="IsSelected" Value="True"><Setter TargetName="b" Property="Background" Value="{StaticResource Neon}"/>
              <Setter TargetName="b" Property="BorderBrush" Value="Transparent"/><Setter TargetName="h" Property="TextElement.Foreground" Value="White"/></Trigger>
          </ControlTemplate.Triggers>
        </ControlTemplate></Setter.Value></Setter>
    </Style>
    <!-- A tab with a switch at its right (its Tag) -->
    <ControlTemplate x:Key="TabAndSwitch" TargetType="TabItem">
      <StackPanel Orientation="Horizontal">
        <Border x:Name="b" CornerRadius="9" Background="#12FFFFFF" BorderBrush="#339D4EDD" BorderThickness="1" Padding="9,5" Margin="0,0,5,6">
          <ContentPresenter x:Name="h" ContentSource="Header" HorizontalAlignment="Center" VerticalAlignment="Center"
                            TextElement.Foreground="#B8B8CC" TextElement.FontSize="12.5" TextElement.FontWeight="SemiBold"/></Border>
        <ContentPresenter Content="{TemplateBinding Tag}" VerticalAlignment="Center" Margin="9,0,0,6"/>
      </StackPanel>
      <ControlTemplate.Triggers>
        <Trigger SourceName="b" Property="IsMouseOver" Value="True"><Setter TargetName="b" Property="Background" Value="#339D4EDD"/></Trigger>
        <Trigger Property="IsSelected" Value="True"><Setter TargetName="b" Property="Background" Value="{StaticResource Neon}"/>
          <Setter TargetName="b" Property="BorderBrush" Value="Transparent"/><Setter TargetName="h" Property="TextElement.Foreground" Value="White"/></Trigger>
      </ControlTemplate.Triggers>
    </ControlTemplate>
    <Style x:Key="Q" TargetType="Border">
      <Setter Property="Width" Value="16"/><Setter Property="Height" Value="16"/><Setter Property="CornerRadius" Value="8"/>
      <Setter Property="Margin" Value="7,0,0,0"/><Setter Property="VerticalAlignment" Value="Center"/><Setter Property="Cursor" Value="Help"/>
      <Setter Property="Background" Value="#1A00E5FF"/><Setter Property="BorderBrush" Value="#8000E5FF"/><Setter Property="BorderThickness" Value="1"/>
      <Setter Property="ToolTipService.InitialShowDelay" Value="150"/><Setter Property="ToolTipService.ShowDuration" Value="30000"/>
    </Style>
    <Style x:Key="QMark" TargetType="TextBlock">
      <Setter Property="FontSize" Value="10.5"/><Setter Property="FontWeight" Value="Bold"/><Setter Property="Foreground" Value="#00E5FF"/>
      <Setter Property="HorizontalAlignment" Value="Center"/><Setter Property="VerticalAlignment" Value="Center"/>
    </Style>
    <Style TargetType="ToolTip">
      <Setter Property="Foreground" Value="#E8E8F0"/><Setter Property="FontSize" Value="12"/>
      <Setter Property="Template"><Setter.Value>
        <ControlTemplate TargetType="ToolTip">
          <Border CornerRadius="8" Background="#F2160B2A" BorderBrush="#AA9D4EDD" BorderThickness="1" Padding="10,7"><ContentPresenter/></Border>
        </ControlTemplate></Setter.Value></Setter>
    </Style>
    <Style x:Key="Label" TargetType="TextBlock">
      <Setter Property="Foreground" Value="#F0F0F5"/><Setter Property="FontSize" Value="14"/><Setter Property="VerticalAlignment" Value="Center"/>
    </Style>
    <Style TargetType="ComboBoxItem">
      <Setter Property="Foreground" Value="#E6E6EE"/><Setter Property="Padding" Value="10,5"/><Setter Property="Cursor" Value="Hand"/>
      <Setter Property="Template"><Setter.Value>
        <ControlTemplate TargetType="ComboBoxItem">
          <Border x:Name="b" CornerRadius="6" Background="Transparent" Padding="{TemplateBinding Padding}"><ContentPresenter/></Border>
          <ControlTemplate.Triggers>
            <Trigger Property="IsSelected" Value="True"><Setter TargetName="b" Property="Background" Value="#559D4EDD"/>
              <Setter Property="Foreground" Value="White"/></Trigger>
            <Trigger Property="IsHighlighted" Value="True"><Setter TargetName="b" Property="Background" Value="#80FF2E97"/>
              <Setter Property="Foreground" Value="White"/></Trigger>
          </ControlTemplate.Triggers>
        </ControlTemplate></Setter.Value></Setter>
    </Style>
    <Style x:Key="Pick" TargetType="ComboBox">
      <Setter Property="DockPanel.Dock" Value="Right"/><Setter Property="Width" Value="178"/><Setter Property="Height" Value="28"/>
      <Setter Property="FontSize" Value="13"/><Setter Property="Foreground" Value="#F0F0F5"/><Setter Property="Cursor" Value="Hand"/>
      <Setter Property="Template"><Setter.Value>
        <ControlTemplate TargetType="ComboBox">
          <Grid>
            <ToggleButton Focusable="False" ClickMode="Press"
                          IsChecked="{Binding IsDropDownOpen, Mode=TwoWay, RelativeSource={RelativeSource TemplatedParent}}">
              <ToggleButton.Template>
                <ControlTemplate TargetType="ToggleButton">
                  <Border x:Name="bd" CornerRadius="8" Background="#1FFFFFFF" BorderBrush="#559D4EDD" BorderThickness="1">
                    <Path HorizontalAlignment="Right" VerticalAlignment="Center" Margin="0,1,11,0" Data="M0,0 L4.5,4.5 L9,0"
                          Stroke="#00E5FF" StrokeThickness="1.6" StrokeStartLineCap="Round" StrokeEndLineCap="Round"/>
                  </Border>
                  <ControlTemplate.Triggers>
                    <Trigger Property="IsMouseOver" Value="True"><Setter TargetName="bd" Property="Background" Value="#339D4EDD"/>
                      <Setter TargetName="bd" Property="BorderBrush" Value="#AA9D4EDD"/></Trigger>
                    <Trigger Property="IsChecked" Value="True"><Setter TargetName="bd" Property="BorderBrush" Value="#FF2E97"/></Trigger>
                  </ControlTemplate.Triggers>
                </ControlTemplate>
              </ToggleButton.Template>
            </ToggleButton>
            <ContentPresenter IsHitTestVisible="False" Margin="12,0,30,0" VerticalAlignment="Center" HorizontalAlignment="Left"
                              Content="{TemplateBinding SelectionBoxItem}" ContentTemplate="{TemplateBinding SelectionBoxItemTemplate}"/>
            <Popup x:Name="PART_Popup" Placement="Bottom" IsOpen="{TemplateBinding IsDropDownOpen}" AllowsTransparency="True"
                   Focusable="False" PopupAnimation="Fade">
              <Border Margin="0,4,0,0" MinWidth="{Binding ActualWidth, RelativeSource={RelativeSource TemplatedParent}}"
                      MaxHeight="{TemplateBinding MaxDropDownHeight}" CornerRadius="10" Background="#F5170B2E"
                      BorderBrush="#889D4EDD" BorderThickness="1" Padding="4">
                <ScrollViewer VerticalScrollBarVisibility="Auto"><ItemsPresenter/></ScrollViewer>
              </Border>
            </Popup>
          </Grid>
          <ControlTemplate.Triggers>
            <Trigger Property="IsEnabled" Value="False"><Setter Property="Opacity" Value="0.4"/></Trigger>
          </ControlTemplate.Triggers>
        </ControlTemplate></Setter.Value></Setter>
    </Style>
    <!-- a police car: black and white, its light bar flashing red and blue, facing right -->
    <ControlTemplate x:Key="Police" TargetType="ContentControl">
      <Canvas Width="58" Height="26">
        <Path Fill="#15151C" Stroke="#C8C8D6" StrokeThickness="0.8"
              Data="M1,19 L1,13 C1,11.5 2.5,10.5 5,10.2 L14,9.6 L19.5,4 C20.6,2.9 22,2.4 23.5,2.4 L37,2.4 C38.6,2.4 40,3 41,4 L46.5,9.6 L53,10.4 C55.6,10.8 57,12 57,14 L57,19 Z"/>
        <Rectangle Canvas.Left="15" Canvas.Top="10.6" Width="30" Height="6.6" Fill="#EDEDF5"/>
        <Path Fill="#2A2F45" Data="M20.8,9.6 L24.4,4.4 L30,4.4 L30,9.6 Z M31.8,4.4 L37,4.4 C38,4.4 38.6,4.7 39.2,5.3 L43.6,9.6 L31.8,9.6 Z"/>
        <Rectangle Canvas.Left="25.5" Canvas.Top="0.2" Width="4.6" Height="2.2" Fill="#FF2E4D">
          <Rectangle.Effect><DropShadowEffect Color="#FF2E4D" BlurRadius="14" ShadowDepth="0" Opacity="1"/></Rectangle.Effect>
          <Rectangle.Triggers><EventTrigger RoutedEvent="FrameworkElement.Loaded"><BeginStoryboard><Storyboard RepeatBehavior="Forever"><DoubleAnimationUsingKeyFrames Storyboard.TargetProperty="Opacity" Duration="0:0:0.6"><DiscreteDoubleKeyFrame KeyTime="0:0:0" Value="1"/><DiscreteDoubleKeyFrame KeyTime="0:0:0.3" Value="0.15"/></DoubleAnimationUsingKeyFrames></Storyboard></BeginStoryboard></EventTrigger></Rectangle.Triggers></Rectangle>
        <Rectangle Canvas.Left="30.6" Canvas.Top="0.2" Width="4.6" Height="2.2" Fill="#2E7BFF">
          <Rectangle.Effect><DropShadowEffect Color="#2E7BFF" BlurRadius="14" ShadowDepth="0" Opacity="1"/></Rectangle.Effect>
          <Rectangle.Triggers><EventTrigger RoutedEvent="FrameworkElement.Loaded"><BeginStoryboard><Storyboard RepeatBehavior="Forever"><DoubleAnimationUsingKeyFrames Storyboard.TargetProperty="Opacity" Duration="0:0:0.6"><DiscreteDoubleKeyFrame KeyTime="0:0:0" Value="0.15"/><DiscreteDoubleKeyFrame KeyTime="0:0:0.3" Value="1"/></DoubleAnimationUsingKeyFrames></Storyboard></BeginStoryboard></EventTrigger></Rectangle.Triggers></Rectangle>
        <Rectangle Canvas.Left="54.4" Canvas.Top="11.4" Width="2.8" Height="2" Fill="#FFF6D0"/>
        <Rectangle Canvas.Left="0.8" Canvas.Top="11.8" Width="2.4" Height="2" Fill="#FF2E4D"/>
        <Ellipse Canvas.Left="7" Canvas.Top="15" Width="10" Height="10" Fill="#0B0618" Stroke="#9A9AAE" StrokeThickness="2"/>
        <Ellipse Canvas.Left="41" Canvas.Top="15" Width="10" Height="10" Fill="#0B0618" Stroke="#9A9AAE" StrokeThickness="2"/>
      </Canvas>
    </ControlTemplate>
  </Window.Resources>

  <Border CornerRadius="22" ClipToBounds="True" BorderBrush="#889D4EDD" BorderThickness="1">
    <!-- laid out at 1152 x 828 and drawn 1.1 times larger -->
    <Border.LayoutTransform><ScaleTransform ScaleX="1.1" ScaleY="1.1"/></Border.LayoutTransform>
    <Border.Background>
      <LinearGradientBrush StartPoint="0,0" EndPoint="1,1">
        <GradientStop Color="#0B0618" Offset="0"/><GradientStop Color="#170B2E" Offset="0.55"/><GradientStop Color="#2A0A33" Offset="1"/>
      </LinearGradientBrush>
    </Border.Background>
    <Grid x:Name="Root">
      <!-- decals -->
      <Ellipse Width="560" Height="560" Fill="#9D4EDD" Opacity="0.30" Margin="-180,-220,0,0" HorizontalAlignment="Left" VerticalAlignment="Top">
        <Ellipse.Effect><BlurEffect Radius="140"/></Ellipse.Effect></Ellipse>
      <Ellipse Width="480" Height="480" Fill="#00E5FF" Opacity="0.12" Margin="0,0,-160,-200" HorizontalAlignment="Right" VerticalAlignment="Bottom">
        <Ellipse.Effect><BlurEffect Radius="140"/></Ellipse.Effect></Ellipse>
      <Canvas Opacity="0.07" IsHitTestVisible="False">
        <Rectangle Canvas.Left="520" Canvas.Top="-120" Width="18" Height="900" Fill="{StaticResource Neon}"><Rectangle.RenderTransform><RotateTransform Angle="28"/></Rectangle.RenderTransform></Rectangle>
        <Rectangle Canvas.Left="590" Canvas.Top="-120" Width="6" Height="900" Fill="{StaticResource Neon}"><Rectangle.RenderTransform><RotateTransform Angle="28"/></Rectangle.RenderTransform></Rectangle>
        <Rectangle Canvas.Left="640" Canvas.Top="-120" Width="2" Height="900" Fill="{StaticResource Cyan}"><Rectangle.RenderTransform><RotateTransform Angle="28"/></Rectangle.RenderTransform></Rectangle>
      </Canvas>

      <!-- the backdrop: the logo, sitting behind the landscape (the sea in front of its lower part, its boulder
           the setting sun on the horizon), the far shore, the sea's ripples drifting -->
      <!-- the scenes are drawn at 958 x 688 and scaled to the window -->
      <Viewbox Stretch="Fill" Width="1149.6" Height="825.6" HorizontalAlignment="Left" VerticalAlignment="Top" IsHitTestVisible="False" Panel.ZIndex="10">
      <Canvas x:Name="Backdrop" Width="958" Height="688" IsHitTestVisible="False">
        <Grid x:Name="IntroWrap" Canvas.Left="319" Canvas.Top="184" Width="320" Height="320" Opacity="0">
          <Grid.RenderTransform><TranslateTransform/></Grid.RenderTransform>
          <Grid.Effect><DropShadowEffect Color="#B026FF" BlurRadius="70" ShadowDepth="0" Opacity="0.7"/></Grid.Effect>
          <Image x:Name="LogoSoft" Width="320" Height="320" Opacity="0"/>
          <Grid x:Name="SnakeSpin" Width="320" Height="320" RenderTransformOrigin="0.5,0.5">
            <Image x:Name="LogoSnake" Width="320" Height="320" Opacity="0"><Image.RenderTransform><TranslateTransform/></Image.RenderTransform></Image>
            <Rectangle x:Name="SnakeTint" Width="320" Height="320" Opacity="0" IsHitTestVisible="False"/>
          </Grid>
          <Image x:Name="LogoSun" Width="320" Height="320" Opacity="0"/>
          <Image x:Name="Intro" Width="320" Height="320"><Image.Clip><EllipseGeometry Center="160,160" RadiusX="159.5" RadiusY="159.5"/></Image.Clip></Image>
        </Grid>
        <Canvas x:Name="Land" Width="958" Height="688" Opacity="0">
          <Image x:Name="SceneSea" Width="958" Height="688" Stretch="Fill"/>
          <Canvas Canvas.Top="429.6" Width="958" Height="259" ClipToBounds="True">
            <Image x:Name="SceneWaves" Width="1440" Height="259" Stretch="Fill">
              <Image.RenderTransform><TransformGroup><TranslateTransform/><TranslateTransform/></TransformGroup></Image.RenderTransform>
              <Image.Triggers><EventTrigger RoutedEvent="FrameworkElement.Loaded"><BeginStoryboard><Storyboard RepeatBehavior="Forever" AutoReverse="True">
                <DoubleAnimation Storyboard.TargetProperty="(UIElement.RenderTransform).(TransformGroup.Children)[1].(TranslateTransform.X)" From="0" To="-60" Duration="0:0:9">
                  <DoubleAnimation.EasingFunction><SineEase EasingMode="EaseInOut"/></DoubleAnimation.EasingFunction></DoubleAnimation>
              </Storyboard></BeginStoryboard></EventTrigger></Image.Triggers></Image>
          </Canvas>
          <!-- the sun's glints on the water, inside its cone (placed and played by the sun's glitter below) -->
          <Canvas x:Name="Glitter" Canvas.Top="429.6" Width="958" Height="259" ClipToBounds="True">
            <Canvas.Effect><DropShadowEffect Color="#FFD27A" BlurRadius="5" ShadowDepth="0" Opacity="0.85"/></Canvas.Effect>
          </Canvas>
          <Canvas Width="958" Height="431" ClipToBounds="True">
            <Image x:Name="SceneFar" Width="958" Height="431" Stretch="Fill"><Image.RenderTransform><TranslateTransform/></Image.RenderTransform></Image>
          </Canvas>
        </Canvas>
      </Canvas></Viewbox>

      <!-- the rings splashes leave on the water (below the horizon, behind the road) -->
      <Viewbox Stretch="Fill" Width="1149.6" Height="825.6" HorizontalAlignment="Left" VerticalAlignment="Top" IsHitTestVisible="False">
      <Canvas x:Name="FxRipples" Width="958" Height="688" IsHitTestVisible="False">
        <Canvas.Clip><RectangleGeometry Rect="0,430.6,958,258"/></Canvas.Clip></Canvas></Viewbox>
      <!-- the logo's scene: figures coming up out of the water (above the rings, behind the launcher) -->
      <Viewbox Stretch="Fill" Width="1149.6" Height="825.6" HorizontalAlignment="Left" VerticalAlignment="Top" IsHitTestVisible="False">
      <Canvas x:Name="FxBadgers" Width="958" Height="688" IsHitTestVisible="False" Visibility="Collapsed">
        <Canvas.Effect><DropShadowEffect Color="#B026FF" BlurRadius="8" ShadowDepth="0" Opacity="0.55"/></Canvas.Effect></Canvas></Viewbox>
      <!-- the ride while the game gets ready: the road going by, the riders, the police, the drawbridge, the snake -->
      <Viewbox Stretch="Fill" Width="1149.6" Height="825.6" HorizontalAlignment="Left" VerticalAlignment="Top" IsHitTestVisible="False">
      <Canvas x:Name="Loading" Width="958" Height="688" IsHitTestVisible="False" Visibility="Collapsed">
        <Canvas x:Name="RoadClip" Canvas.Top="540" Width="958" Height="148" ClipToBounds="True">
          <Canvas.RenderTransform><TranslateTransform Y="160"/></Canvas.RenderTransform>
          <Canvas x:Name="RoadLayer">
            <Canvas.RenderTransform><TranslateTransform/></Canvas.RenderTransform>
            <Image x:Name="SceneRoad" Width="2910" Height="148" Stretch="Fill"/>
            <Rectangle x:Name="Leaf" Canvas.Left="2420" Canvas.Top="88" Width="64" Height="7" Fill="#3A2C5C" Stroke="#9FF5FF" StrokeThickness="0.8">
              <Rectangle.RenderTransform><RotateTransform Angle="-40"/></Rectangle.RenderTransform></Rectangle>
            <Ellipse x:Name="SigA" Canvas.Left="2373.5" Canvas.Top="35.5" Width="5" Height="5" Fill="#FF2E4D" Opacity="0.25">
              <Ellipse.Effect><DropShadowEffect Color="#FF2E4D" BlurRadius="10" ShadowDepth="0" Opacity="1"/></Ellipse.Effect></Ellipse>
            <Ellipse x:Name="SigB" Canvas.Left="2382" Canvas.Top="35.5" Width="5" Height="5" Fill="#FF2E4D" Opacity="0.25">
              <Ellipse.Effect><DropShadowEffect Color="#FF2E4D" BlurRadius="10" ShadowDepth="0" Opacity="1"/></Ellipse.Effect></Ellipse>
          </Canvas>
        </Canvas>
        <ContentControl x:Name="Cop2" Template="{StaticResource Police}" Canvas.Left="-260" Canvas.Top="603">
          <ContentControl.RenderTransform><RotateTransform CenterX="29" CenterY="25"/></ContentControl.RenderTransform></ContentControl>
        <ContentControl x:Name="Cop1" Template="{StaticResource Police}" Canvas.Left="-170" Canvas.Top="603">
          <ContentControl.RenderTransform><RotateTransform CenterX="29" CenterY="25"/></ContentControl.RenderTransform></ContentControl>
        <!-- the riders on a sport bike, facing right: in front, short dark hair, a dark bandana over his face, a grey
             graphic tee, olive trousers; behind, holding on, a dark ponytail, a red bandana, a light crop top, denim shorts -->
        <Canvas x:Name="Bike" Width="58" Height="38" Canvas.Left="-90" Canvas.Top="590">
          <Canvas.RenderTransform><TransformGroup><ScaleTransform CenterX="29" CenterY="19"/><RotateTransform CenterX="29" CenterY="38"/></TransformGroup></Canvas.RenderTransform>
          <Canvas.Effect><DropShadowEffect Color="#B026FF" BlurRadius="12" ShadowDepth="0" Opacity="0.7"/></Canvas.Effect>
          <Canvas>
            <Canvas.RenderTransform><ScaleTransform ScaleX="1.2" ScaleY="1.2"/></Canvas.RenderTransform>
            <Polygon Points="42,15 78,7 78,25 42,18.5">
              <Polygon.Fill><LinearGradientBrush StartPoint="0,0" EndPoint="1,0"><GradientStop Color="#889FF5FF" Offset="0"/><GradientStop Color="#009FF5FF" Offset="1"/></LinearGradientBrush></Polygon.Fill></Polygon>
            <Rectangle Canvas.Left="-18" Canvas.Top="12" Width="16" Height="1.2"><Rectangle.Fill><LinearGradientBrush StartPoint="0,0" EndPoint="1,0"><GradientStop Color="#00FFFFFF" Offset="0"/><GradientStop Color="#AAFFFFFF" Offset="1"/></LinearGradientBrush></Rectangle.Fill></Rectangle>
            <Rectangle Canvas.Left="-24" Canvas.Top="18" Width="20" Height="1.2"><Rectangle.Fill><LinearGradientBrush StartPoint="0,0" EndPoint="1,0"><GradientStop Color="#00FFFFFF" Offset="0"/><GradientStop Color="#88FFFFFF" Offset="1"/></LinearGradientBrush></Rectangle.Fill></Rectangle>
            <Rectangle Canvas.Left="-14" Canvas.Top="24" Width="12" Height="1.2"><Rectangle.Fill><LinearGradientBrush StartPoint="0,0" EndPoint="1,0"><GradientStop Color="#00FFFFFF" Offset="0"/><GradientStop Color="#88FFFFFF" Offset="1"/></LinearGradientBrush></Rectangle.Fill></Rectangle>
            <Rectangle Canvas.Left="3" Canvas.Top="23" Width="9" Height="2.2" Fill="#B8B8CC"/>
            <Line X1="39.5" Y1="25.5" X2="35" Y2="13" Stroke="#C8C8D6" StrokeThickness="2"/>
            <Line X1="7.5" Y1="25.5" X2="16" Y2="20" Stroke="#C8C8D6" StrokeThickness="2"/>
            <Path Fill="#9D4EDD" Stroke="#E0AAFF" StrokeThickness="0.8" Data="M8,23 C9,19.5 12,18 17,18 L29,17 C31,15 33,14 36,14 L37,17 L31,22 L21,24 Z"/>
            <Path Fill="#FF2E97" Data="M33,14 L38.5,12 L41.5,16 L38.5,20 L34,19 Z"/>
            <Rectangle Canvas.Left="40.6" Canvas.Top="15" Width="2.6" Height="2" Fill="#FFF6D0"/>
            <Rectangle Canvas.Left="6" Canvas.Top="19.4" Width="2.6" Height="2" Fill="#FF2E4D"/>
            <!-- behind -->
            <Path Stroke="#2B1A12" StrokeThickness="1.7" StrokeStartLineCap="Round" StrokeEndLineCap="Round" Data="M19.8,3.4 C17.6,2.4 15.6,4 12.4,3">
              <Path.RenderTransform><RotateTransform CenterX="19.8" CenterY="3.4"/></Path.RenderTransform>
              <Path.Triggers><EventTrigger RoutedEvent="FrameworkElement.Loaded"><BeginStoryboard><Storyboard RepeatBehavior="Forever" AutoReverse="True">
                <DoubleAnimation Storyboard.TargetProperty="(UIElement.RenderTransform).(RotateTransform.Angle)" From="-7" To="7" Duration="0:0:0.22"/>
              </Storyboard></BeginStoryboard></EventTrigger></Path.Triggers></Path>
            <Polyline Points="16.6,17.2 21.6,19.6 19.2,24.4" Stroke="#B97857" StrokeThickness="2.1" StrokeLineJoin="Round" StrokeStartLineCap="Round" StrokeEndLineCap="Round"/>
            <Path Fill="#7EA2D0" Data="M17.8,15.2 C15.4,14.8 13.6,16.2 13.6,18.1 C13.6,19.8 15.3,20.6 17.3,20.3 L20.4,19.8 L19.6,16.4 Z"/>
            <Path Stroke="#5F86B8" StrokeThickness="0.5" StrokeStartLineCap="Round" StrokeEndLineCap="Round" Data="M14.3,17.0 C14.0,18.4 14.8,19.6 16.4,19.8"/>
            <Line X1="16.4" Y1="17" X2="19.4" Y2="18.5" Stroke="#7EA2D0" StrokeThickness="3.6" StrokeStartLineCap="Round" StrokeEndLineCap="Round"/>
            <Rectangle Canvas.Left="17.6" Canvas.Top="23.8" Width="3.2" Height="1.6" RadiusX="0.6" RadiusY="0.6" Fill="#EDEDF4"/>
            <Line X1="16.8" Y1="16.4" X2="17.8" Y2="13.6" Stroke="#B97857" StrokeThickness="3.4" StrokeStartLineCap="Round"/>
            <Line X1="17.6" Y1="14" X2="20.2" Y2="9.4" Stroke="#C9CCD6" StrokeThickness="4.4" StrokeStartLineCap="Round" StrokeEndLineCap="Round"/>
            <Polyline Points="20.2,10 23.2,12.4 25.6,13.6" Stroke="#B97857" StrokeThickness="1.7" StrokeLineJoin="Round" StrokeEndLineCap="Round"/>
            <Ellipse Canvas.Left="18.8" Canvas.Top="2.4" Width="5.4" Height="5.6" Fill="#B97857"/>
            <Path Fill="#2B1A12" Data="M18.7,5.6 C18.3,3.2 19.8,2 21.6,2 C23.3,2 24.4,2.8 24.4,3.9 L22.2,3.7 C21.2,4.1 20.4,4.6 20,6.2 Z"/>
            <Path Fill="#D42A44" Data="M21.4,5.7 L24.4,5.3 L24.2,7.2 C23.4,8 21.9,8 21,7.4 Z"/>
            <Rectangle Canvas.Left="22.7" Canvas.Top="4.3" Width="0.9" Height="0.8" Fill="#1A1020"/>
            <!-- in front -->
            <Polyline Points="24,16.6 29.6,19.2 27.6,24.6" Stroke="#8B7A55" StrokeThickness="2.8" StrokeLineJoin="Round" StrokeStartLineCap="Round" StrokeEndLineCap="Round"/>
            <Rectangle Canvas.Left="26.4" Canvas.Top="24" Width="3.4" Height="1.7" RadiusX="0.6" RadiusY="0.6" Fill="#2A2630"/>
            <Line X1="23.8" Y1="16" X2="28.6" Y2="8.6" Stroke="#8E929C" StrokeThickness="5.2" StrokeStartLineCap="Round" StrokeEndLineCap="Round"/>
            <Rectangle Canvas.Left="26.2" Canvas.Top="10.6" Width="1.8" Height="1.8" Fill="#7FD1E6" Opacity="0.85"/>
            <Line X1="28.4" Y1="9.2" X2="30.4" Y2="10.9" Stroke="#8E929C" StrokeThickness="2.6" StrokeStartLineCap="Round"/>
            <Line X1="30.2" Y1="10.8" X2="35.6" Y2="13.4" Stroke="#C68863" StrokeThickness="1.9" StrokeEndLineCap="Round"/>
            <Ellipse Canvas.Left="28.4" Canvas.Top="0.4" Width="6.2" Height="6.4" Fill="#C68863"/>
            <Path Fill="#241812" Data="M28.3,3.8 C28,1.2 29.9,-0.2 32,0 C33.8,0.2 34.8,1.2 34.7,2.4 L32.6,2.2 C31.5,2.6 30.6,3 30,4.8 Z"/>
            <Path Fill="#1E2B4E" Data="M31.2,4.4 L34.7,4 L34.5,6.4 C33.6,7.3 31.8,7.3 30.5,6.6 Z"/>
            <Rectangle Canvas.Left="32.9" Canvas.Top="2.7" Width="0.9" Height="0.8" Fill="#1A1020"/>
            <Ellipse Canvas.Left="1" Canvas.Top="19" Width="13" Height="13" Fill="#0B0618" Stroke="#00E5FF" StrokeThickness="2"/>
            <Ellipse Canvas.Left="33" Canvas.Top="19" Width="13" Height="13" Fill="#0B0618" Stroke="#00E5FF" StrokeThickness="2"/>
          </Canvas>
        </Canvas>
        <!-- the snake's head, waiting past the road's end with its mouth open; below the water line it is hidden -->
        <Canvas x:Name="HeadWell" Width="958" Height="660.5" ClipToBounds="True" Visibility="Collapsed">
          <Image x:Name="Head" Stretch="Fill">
            <Image.RenderTransform><TranslateTransform/></Image.RenderTransform>
            <Image.Effect><DropShadowEffect Color="#B026FF" BlurRadius="30" ShadowDepth="0" Opacity="0.55"/></Image.Effect></Image>
        </Canvas>
        <StackPanel Width="958" Canvas.Top="58">
          <TextBlock x:Name="TxtLoad" HorizontalAlignment="Center" Foreground="#E8E8F0" FontSize="15">
            <TextBlock.Effect><DropShadowEffect Color="#000000" BlurRadius="8" ShadowDepth="0" Opacity="0.9"/></TextBlock.Effect></TextBlock>
          <Border Width="260" Height="3" Margin="0,10,0,0" CornerRadius="1.5" Background="#33FFFFFF" HorizontalAlignment="Center">
            <Border x:Name="LoadFill" HorizontalAlignment="Left" Width="0" CornerRadius="1.5" Background="{StaticResource Neon}">
              <Border.Effect><DropShadowEffect Color="#FF2E97" BlurRadius="10" ShadowDepth="0" Opacity="0.9"/></Border.Effect></Border>
          </Border>
        </StackPanel>
      </Canvas></Viewbox>

      <!-- the splashes' drops, in front of everything but the launcher -->
      <Viewbox Stretch="Fill" Width="1149.6" Height="825.6" HorizontalAlignment="Left" VerticalAlignment="Top" IsHitTestVisible="False">
      <Canvas x:Name="FxDrops" Width="958" Height="688" IsHitTestVisible="False"/></Viewbox>

      <!-- title bar -->
      <Grid x:Name="TitleBar" Height="40" VerticalAlignment="Top" Background="#01000000">
        <StackPanel Orientation="Horizontal" HorizontalAlignment="Right" Margin="0,6,12,0">
          <Button x:Name="BtnMin" Content="&#x2013;" Style="{StaticResource Small}" Padding="12,2" Margin="0,0,6,0"/>
          <Button x:Name="BtnClose" Content="&#x2715;" Style="{StaticResource Small}" Padding="12,2" Margin="0"/>
        </StackPanel>
      </Grid>

      <!-- main -->
      <Grid x:Name="Main" Margin="40,44,40,26" Opacity="0">
        <Grid.ColumnDefinitions><ColumnDefinition Width="0.8*"/><ColumnDefinition Width="32"/><ColumnDefinition Width="*"/></Grid.ColumnDefinitions>
        <Grid.RowDefinitions><RowDefinition Height="Auto"/><RowDefinition Height="*"/><RowDefinition Height="Auto"/></Grid.RowDefinitions>
        <StackPanel Orientation="Horizontal">
          <StackPanel VerticalAlignment="Center">
            <TextBlock Text="VICIOUS" FontSize="66" FontWeight="Black" Foreground="{StaticResource Neon}" Margin="-3,0,0,-12">
              <TextBlock.Effect><DropShadowEffect Color="#B026FF" BlurRadius="32" ShadowDepth="0" Opacity="0.95"/></TextBlock.Effect></TextBlock>
            <StackPanel Orientation="Horizontal">
              <TextBlock Text="C  Y  C  L  E" FontSize="22" FontWeight="SemiBold" Foreground="#E8E8F0"/>
              <Border CornerRadius="8" Background="#409D4EDD" Margin="16,2,0,0" Padding="8,1" VerticalAlignment="Center">
                <TextBlock x:Name="TxtVersion" Foreground="#E0AAFF" FontSize="12"/></Border>
            </StackPanel>
            <TextBlock x:Name="TxtBy" Text="by BvtterFvcker" Foreground="#9A9AAE" FontSize="13" Margin="2,4,0,0"/>
            <Rectangle Height="2" Margin="0,12,0,0" Fill="{StaticResource Cyan}" Opacity="0.75" HorizontalAlignment="Left" Width="300"/>
            <CheckBox x:Name="ChkConsole" Style="{StaticResource ConsoleSwitch}"/>
          </StackPanel>
        </StackPanel>

        <StackPanel Grid.Row="1" VerticalAlignment="Center">
          <Button x:Name="BtnPlay" Style="{StaticResource Play}"><StackPanel Orientation="Horizontal">
            <TextBlock Text="&#x25B6;  PLAY  " /><TextBlock x:Name="TxtPlayConsole" Text="Series S" FontWeight="Normal" Opacity="0.9"/></StackPanel></Button>
          <TextBlock Foreground="#B8B8CC" FontSize="12" Margin="0,8,0,0" TextWrapping="Wrap">
            <Run Text="In game:" Foreground="{StaticResource Cyan}"/><Run Text="  F1 Stats &#183; F2 Cursor &#183; F3 Achievements &#183; F4 Free camera &#183; F5 First person"/><LineBreak/><Run Text="Alt+Enter Fullscreen"/></TextBlock>
        </StackPanel>

        <Border x:Name="SettingsCard" Grid.RowSpan="2" Grid.Column="2" CornerRadius="16" Background="#14FFFFFF" BorderBrush="#26FFFFFF" BorderThickness="1" Padding="18,14" VerticalAlignment="Center">
          <StackPanel>
            <DockPanel x:Name="RowBuild" Style="{StaticResource Row}" Margin="0,0,0,10"><ComboBox x:Name="CmbBuild" Style="{StaticResource Pick}"/><TextBlock Text="Build" Style="{StaticResource Label}"/></DockPanel>
            <Grid Margin="0,0,0,8"><TextBox x:Name="TxtFind" Height="30" FontSize="13" Padding="8,5" Background="#1AFFFFFF" Foreground="#F0F0F5" CaretBrush="#F0F0F5" BorderBrush="#4D9D4EDD" BorderThickness="1"/>
              <TextBlock x:Name="TxtFindHint" Text="Find a setting" Foreground="#8A8A9E" FontSize="13" Margin="11,0,0,0" VerticalAlignment="Center" IsHitTestVisible="False"/></Grid>
            <ScrollViewer x:Name="FoundPage" Height="526" VerticalScrollBarVisibility="Auto" Padding="0,0,10,0" Visibility="Collapsed"><StackPanel x:Name="PanFound"/></ScrollViewer>
            <TabControl x:Name="Tabs" Style="{StaticResource Tabs}">
              <TabItem Header="Display">
                <ScrollViewer Height="440" VerticalScrollBarVisibility="Auto" Padding="0,0,10,0"><StackPanel x:Name="PanDisplay">
                  <DockPanel x:Name="RowRes" Style="{StaticResource Row}"><ComboBox x:Name="CmbRes" Style="{StaticResource Pick}"/><StackPanel Orientation="Horizontal"><TextBlock Text="Resolution" Style="{StaticResource Label}"/><Border x:Name="QRes" Style="{StaticResource Q}"><TextBlock Text="?" Style="{StaticResource QMark}"/></Border></StackPanel></DockPanel>
                  <DockPanel x:Name="RowCap" Style="{StaticResource Row}"><ComboBox x:Name="CmbCap" Style="{StaticResource Pick}"/><StackPanel Orientation="Horizontal"><TextBlock Text="Frame rate limit" Style="{StaticResource Label}"/><Border x:Name="QCap" Style="{StaticResource Q}"><TextBlock Text="?" Style="{StaticResource QMark}"/></Border></StackPanel></DockPanel>
                  <DockPanel x:Name="RowVsync" Style="{StaticResource Row}"><ComboBox x:Name="CmbVsync" Style="{StaticResource Pick}"/><StackPanel Orientation="Horizontal"><TextBlock Text="V-sync" Style="{StaticResource Label}"/><Border x:Name="QVsync" Style="{StaticResource Q}"><TextBlock Text="?" Style="{StaticResource QMark}"/></Border></StackPanel></DockPanel>
                  <CheckBox x:Name="ChkLogo" Style="{StaticResource Switch}" Content="Skip intro logo" Margin="0,4,0,0"/>
                </StackPanel></ScrollViewer>
              </TabItem>
              <TabItem Header="DLSS &amp; Frames">
                <ScrollViewer Height="440" VerticalScrollBarVisibility="Auto" Padding="0,0,10,0"><StackPanel x:Name="PanDlss">
                  <DockPanel x:Name="RowUp" Style="{StaticResource Row}"><ComboBox x:Name="CmbUp" Style="{StaticResource Pick}"/><StackPanel Orientation="Horizontal"><TextBlock Text="DLSS" Style="{StaticResource Label}"/><Border x:Name="QUp" Style="{StaticResource Q}"><TextBlock Text="?" Style="{StaticResource QMark}"/></Border></StackPanel></DockPanel>
                  <DockPanel x:Name="RowMode" Style="{StaticResource Row}"><ComboBox x:Name="CmbMode" Style="{StaticResource Pick}"/><StackPanel Orientation="Horizontal"><TextBlock Text="DLSS mode" Style="{StaticResource Label}"/><Border x:Name="QMode" Style="{StaticResource Q}"><TextBlock Text="?" Style="{StaticResource QMark}"/></Border></StackPanel></DockPanel>
                  <DockPanel Style="{StaticResource Row}"><ComboBox x:Name="CmbModel" Style="{StaticResource Pick}"/><StackPanel Orientation="Horizontal"><TextBlock Text="DLSS model" Style="{StaticResource Label}"/><Border x:Name="QModel" Style="{StaticResource Q}"><TextBlock Text="?" Style="{StaticResource QMark}"/></Border></StackPanel></DockPanel>
                  <TextBlock x:Name="TxtRender" Style="{StaticResource Hint}" Text="" Foreground="#9FF5FF"/>
                  <DockPanel x:Name="RowDlss5" Style="{StaticResource Row}"><ComboBox x:Name="CmbDlss5" Style="{StaticResource Pick}"/><StackPanel Orientation="Horizontal"><TextBlock Text="DLSS 5 (opt-in)" Style="{StaticResource Label}"/><Border x:Name="QDlss5" Style="{StaticResource Q}"><TextBlock Text="?" Style="{StaticResource QMark}"/></Border></StackPanel></DockPanel>
                  <DockPanel x:Name="RowReflex" Style="{StaticResource Row}"><ComboBox x:Name="CmbReflex" Style="{StaticResource Pick}"/><StackPanel Orientation="Horizontal"><TextBlock Text="NVIDIA Reflex" Style="{StaticResource Label}"/><Border x:Name="QReflex" Style="{StaticResource Q}"><TextBlock Text="?" Style="{StaticResource QMark}"/></Border></StackPanel></DockPanel>
                  <StackPanel x:Name="NewLag"/>
                  <DockPanel x:Name="RowFgCam" Style="{StaticResource Row}"><ComboBox x:Name="CmbFgCam" Style="{StaticResource Pick}"/><StackPanel Orientation="Horizontal"><TextBlock Text="Frame generation camera data" Style="{StaticResource Label}"/><Border x:Name="QFgCam" Style="{StaticResource Q}"><TextBlock Text="?" Style="{StaticResource QMark}"/></Border></StackPanel></DockPanel>
                </StackPanel></ScrollViewer>
              </TabItem>
              <TabItem x:Name="TabGfx" Header="Graphics">
                <ScrollViewer Height="440" VerticalScrollBarVisibility="Auto" Padding="0,0,10,0"><StackPanel x:Name="PanGraphics">
                  <DockPanel x:Name="RowPreset" Style="{StaticResource Row}"><ComboBox x:Name="CmbPreset" Style="{StaticResource Pick}"/><StackPanel Orientation="Horizontal"><TextBlock Text="Quality" Style="{StaticResource Label}"/><Border x:Name="QPreset" Style="{StaticResource Q}"><TextBlock Text="?" Style="{StaticResource QMark}"/></Border></StackPanel></DockPanel>
                  <DockPanel x:Name="RowShaders" Style="{StaticResource Row}"><ComboBox x:Name="CmbShaders" Style="{StaticResource Pick}"/><StackPanel Orientation="Horizontal"><TextBlock Text="Native replacement shaders (WIP)" Style="{StaticResource Label}"/><Border x:Name="QShaders" Style="{StaticResource Q}"><TextBlock Text="?" Style="{StaticResource QMark}"/></Border></StackPanel></DockPanel>
                  <DockPanel x:Name="RowDof" Style="{StaticResource Row}"><ComboBox x:Name="CmbDof" Style="{StaticResource Pick}"/><StackPanel Orientation="Horizontal"><TextBlock Text="Depth of field" Style="{StaticResource Label}"/><Border x:Name="QDof" Style="{StaticResource Q}"><TextBlock Text="?" Style="{StaticResource QMark}"/></Border></StackPanel></DockPanel>
                  <DockPanel x:Name="RowAo" Style="{StaticResource Row}"><ComboBox x:Name="CmbAo" Style="{StaticResource Pick}"/><StackPanel Orientation="Horizontal"><TextBlock Text="Ambient occlusion" Style="{StaticResource Label}"/><Border x:Name="QAo" Style="{StaticResource Q}"><TextBlock Text="?" Style="{StaticResource QMark}"/></Border></StackPanel></DockPanel>
                </StackPanel></ScrollViewer>
              </TabItem>
              <TabItem x:Name="TabRt" Header="Ray tracing">
                <ScrollViewer Height="440" VerticalScrollBarVisibility="Auto" Padding="0,0,10,0"><StackPanel x:Name="PanRaytracing">
                  <DockPanel x:Name="RowRt" Style="{StaticResource Row}"><ComboBox x:Name="CmbRt" Style="{StaticResource Pick}"/><StackPanel Orientation="Horizontal"><TextBlock Text="Ray tracing" Style="{StaticResource Label}"/><Border x:Name="QRt" Style="{StaticResource Q}"><TextBlock Text="?" Style="{StaticResource QMark}"/></Border></StackPanel></DockPanel>
                </StackPanel></ScrollViewer>
              </TabItem>
              <TabItem x:Name="TabFx" Header="Effects" Visibility="Collapsed">
                <ScrollViewer Height="440" VerticalScrollBarVisibility="Auto" Padding="0,0,10,0"><StackPanel x:Name="PanEffects"/></ScrollViewer>
              </TabItem>
              <TabItem x:Name="TabAdv" Header="Advanced" Visibility="Collapsed">
                <ScrollViewer Height="440" VerticalScrollBarVisibility="Auto" Padding="0,0,10,0"><StackPanel x:Name="PanAdvanced"/></ScrollViewer>
              </TabItem>
              <TabItem Header="Controls">
                <ScrollViewer Height="440" VerticalScrollBarVisibility="Auto" Padding="0,0,10,0"><StackPanel x:Name="PanControls">
                  <StackPanel x:Name="NewFirst"/>
                  <TextBlock Style="{StaticResource Heading}" Text="Keyboard, mouse and controller"/>
                  <CheckBox x:Name="ChkKeyboard" Style="{StaticResource Switch}" Content="Keyboard &amp; mouse" Margin="0,4,0,0"/>
                  <DockPanel x:Name="RowLayout" Style="{StaticResource Row}"><ComboBox x:Name="CmbLayout" Style="{StaticResource Pick}"/><StackPanel Orientation="Horizontal"><TextBlock Text="Button layout" Style="{StaticResource Label}"/><Border x:Name="QLayout" Style="{StaticResource Q}"><TextBlock Text="?" Style="{StaticResource QMark}"/></Border></StackPanel></DockPanel>
                  <DockPanel x:Name="RowLook" Style="{StaticResource Row}"><ComboBox x:Name="CmbLook" Style="{StaticResource Pick}"/><StackPanel Orientation="Horizontal"><TextBlock Text="Mouse sensitivity" Style="{StaticResource Label}"/><Border x:Name="QLook" Style="{StaticResource Q}"><TextBlock Text="?" Style="{StaticResource QMark}"/></Border></StackPanel></DockPanel>
                  <CheckBox x:Name="ChkInvert" Style="{StaticResource Switch}" Content="Invert Y-axis" Margin="0,6,0,6"/>
                  <StackPanel x:Name="PanMouse"/>
                  <StackPanel x:Name="NewPad"/>
                  <DockPanel LastChildFill="False"><TextBlock Style="{StaticResource Heading}" Text="Keys"/>
                    <Button x:Name="BtnKeysBack" DockPanel.Dock="Right" Content="Keys of the last run" Style="{StaticResource Small}" Visibility="Collapsed"
                            ToolTip="Puts the keys back as they were in the last run that ended well."/></DockPanel>
                  <TextBlock Style="{StaticResource Hint}" Text="Click to bind (key, mouse button, or wheel). Right-click to clear. What has no row under Driving or Menus keeps its key from On foot. In menus the move keys, left click (OK), right click (back) and the wheel always work too."/>
                  <StackPanel x:Name="PanKeys"/>
                </StackPanel></ScrollViewer>
              </TabItem>
              <TabItem x:Name="TabPerf" Header="Performance">
                <ScrollViewer Height="440" VerticalScrollBarVisibility="Auto" Padding="0,0,10,0"><StackPanel x:Name="PanPerformance">
                  <TextBlock Style="{StaticResource Hint}" Text="Each applies at the next start."/>
                  <DockPanel x:Name="RowPanel" Style="{StaticResource Row}"><ComboBox x:Name="CmbPanel" Style="{StaticResource Pick}"/><StackPanel Orientation="Horizontal"><TextBlock Text="Performance overlay" Style="{StaticResource Label}"/><Border x:Name="QPanel" Style="{StaticResource Q}"><TextBlock Text="?" Style="{StaticResource QMark}"/></Border></StackPanel></DockPanel>
                  <DockPanel Style="{StaticResource Row}"><ComboBox x:Name="CmbVram" Style="{StaticResource Pick}"/><StackPanel Orientation="Horizontal"><TextBlock Text="VRAM limit" Style="{StaticResource Label}"/><Border x:Name="QVram" Style="{StaticResource Q}"><TextBlock Text="?" Style="{StaticResource QMark}"/></Border></StackPanel></DockPanel>
                  <TextBlock x:Name="TxtVram" Style="{StaticResource Hint}" Text="" Visibility="Collapsed"/>
                  <DockPanel Style="{StaticResource Row}"><ComboBox x:Name="CmbRead" Style="{StaticResource Pick}"/><StackPanel Orientation="Horizontal"><TextBlock Text="RAM preload limit" Style="{StaticResource Label}"/><Border x:Name="QRead" Style="{StaticResource Q}"><TextBlock Text="?" Style="{StaticResource QMark}"/></Border></StackPanel></DockPanel>
                  <CheckBox x:Name="ChkPanelWin" Style="{StaticResource Switch}" Content="Overlay in its own window" Margin="0,4,0,0"/>
                  <CheckBox x:Name="ChkCrash" Style="{StaticResource Switch}" Content="GPU crash reporting" Margin="0,4,0,0"/>
                  <StackPanel x:Name="NewPerf"/>
                </StackPanel></ScrollViewer>
              </TabItem>
              <TabItem x:Name="TabExp" Header="Experimental">
                <ScrollViewer Height="440" VerticalScrollBarVisibility="Auto" Padding="0,0,10,0"><StackPanel x:Name="PanExperimental">
                  <TextBlock Style="{StaticResource Hint}" Text="Each applies at the next start."/>
                </StackPanel></ScrollViewer>
              </TabItem>
              <TabItem x:Name="TabAch" Header="Achievements">
                <DockPanel Height="440">
                  <StackPanel x:Name="AchFoot" DockPanel.Dock="Bottom" Margin="0,8,10,0">
                    <CheckBox x:Name="ChkNoAch" Style="{StaticResource Switch}" Content="Disable achievements" Margin="0,4,0,0"/>
                    <DockPanel x:Name="RowOver" Margin="0,8,0,0"><Button x:Name="BtnOver" DockPanel.Dock="Right" Content="Start over" Style="{StaticResource Danger}"/><TextBlock Style="{StaticResource Hint}" Margin="0" VerticalAlignment="Center" Text="Sets your achievements back to zero. Your saves stay."/></DockPanel>
                  </StackPanel>
                  <ScrollViewer VerticalScrollBarVisibility="Auto" Padding="0,0,10,0"><StackPanel x:Name="PanAchievements"/></ScrollViewer>
                </DockPanel>
              </TabItem>
              <TabItem x:Name="PageTools" Header="Tools" Template="{StaticResource TabAndSwitch}">
                <TabItem.Tag><StackPanel Orientation="Horizontal"><TextBlock Text="Advanced" FontSize="12.5" FontWeight="SemiBold" Foreground="#B8B8CC" VerticalAlignment="Center"/><Border x:Name="QCustom" Style="{StaticResource Q}"><TextBlock Text="?" Style="{StaticResource QMark}"/></Border><CheckBox x:Name="ChkCustom" Style="{StaticResource Switch}" Margin="8,0,0,0" AutomationProperties.Name="Advanced"/></StackPanel></TabItem.Tag>
                <ScrollViewer Height="440" VerticalScrollBarVisibility="Auto" Padding="0,0,10,0"><StackPanel>
                  <DockPanel Margin="0,5"><Button x:Name="BtnPrepare" Content="Prewarm only" Style="{StaticResource Small}" Width="152" Margin="0,0,12,0" DockPanel.Dock="Left" VerticalAlignment="Center"/>
                    <TextBlock Style="{StaticResource Hint}" Margin="0" VerticalAlignment="Center" Text="Prepares all shaders and pipelines for your current picks without starting the game, so the next Play starts right away."/></DockPanel>
                  <DockPanel Margin="0,5"><Button x:Name="BtnPath" Content="Game folder" Style="{StaticResource Small}" Width="152" Margin="0,0,12,0" DockPanel.Dock="Left" VerticalAlignment="Center"/>
                    <TextBlock Style="{StaticResource Hint}" Margin="0" VerticalAlignment="Center" Text="Where the game is on this PC."/></DockPanel>
                  <DockPanel Margin="0,5"><Button x:Name="BtnSaves" Content="Saves" Style="{StaticResource Small}" Width="152" Margin="0,0,12,0" DockPanel.Dock="Left" VerticalAlignment="Center"/>
                    <TextBlock Style="{StaticResource Hint}" Margin="0" VerticalAlignment="Center" Text="The copies of your saves, made before each start (the 10 newest are kept), and a way to put one back."/></DockPanel>
                  <DockPanel Margin="0,5"><Button x:Name="BtnMods" Content="Mods" Style="{StaticResource Small}" Width="152" Margin="0,0,12,0" DockPanel.Dock="Left" VerticalAlignment="Center"/>
                    <TextBlock Style="{StaticResource Hint}" Margin="0" VerticalAlignment="Center" Text="Mods made by others (.asi and .dll files in the mods folder), each switched on by itself. None is on until you say so."/></DockPanel>
                  <DockPanel Margin="0,5"><Button x:Name="BtnLogs" Content="Logs" Style="{StaticResource Small}" Width="152" Margin="0,0,12,0" DockPanel.Dock="Left" VerticalAlignment="Center"/>
                    <TextBlock Style="{StaticResource Hint}" Margin="0" VerticalAlignment="Center" Text="Your past runs: how long, how fast, what held the frame rate back, and how each ended."/></DockPanel>
                  <DockPanel Margin="0,5"><Button x:Name="BtnReport" Content="Copy report" Style="{StaticResource Small}" Width="152" Margin="0,0,12,0" DockPanel.Dock="Left" VerticalAlignment="Center"/>
                    <TextBlock Style="{StaticResource Hint}" Margin="0" VerticalAlignment="Center" Text="Copies your PC's specs, your picks and the last run's errors, ready to paste. Names and folders are left out."/></DockPanel>
                  <DockPanel Margin="0,5"><Button x:Name="BtnNvidia" Content="NVIDIA profile" Style="{StaticResource Small}" Width="152" Margin="0,0,12,0" DockPanel.Dock="Left" VerticalAlignment="Center"/>
                    <TextBlock Style="{StaticResource Hint}" Margin="0" VerticalAlignment="Center" Text="Gives this game more room for shaders in the NVIDIA driver and an unlimited shader cache. Needs admin rights."/></DockPanel>
                  <DockPanel Margin="0,5"><Button x:Name="BtnDefender" Content="Defender exclusion" Style="{StaticResource Small}" Width="152" Margin="0,0,12,0" DockPanel.Dock="Left" VerticalAlignment="Center"/>
                    <TextBlock Style="{StaticResource Hint}" Margin="0" VerticalAlignment="Center" Text="Stops Windows Defender from scanning the shader cache folders, so preparing shaders goes faster. Needs admin rights."/></DockPanel>
                  <DockPanel Margin="0,5"><Button x:Name="BtnLarge" Content="2 MB pages" Style="{StaticResource Small}" Width="152" Margin="0,0,12,0" DockPanel.Dock="Left" VerticalAlignment="Center"/>
                    <TextBlock Style="{StaticResource Hint}" Margin="0" VerticalAlignment="Center" Text="Gives the game its memory in pages of 2 MB, so the processor finds things faster. Needs admin rights once, then a new sign-in to Windows."/></DockPanel>
                  <DockPanel Margin="0,5"><Button x:Name="BtnSetup" Content="Run setup" Style="{StaticResource Small}" Width="152" Margin="0,0,12,0" DockPanel.Dock="Left" VerticalAlignment="Center"/>
                    <TextBlock Style="{StaticResource Hint}" Margin="0" VerticalAlignment="Center" Text="Runs every step of the first start in one go: NVIDIA profile, Defender exclusion, 2 MB pages, then the shaders."/></DockPanel>
                  <DockPanel Margin="0,5"><Button x:Name="BtnWipe" Content="Wipe cache" Style="{StaticResource Danger}" Width="152" Margin="0,0,12,0" DockPanel.Dock="Left" VerticalAlignment="Center"/>
                    <TextBlock Style="{StaticResource Hint}" Margin="0" VerticalAlignment="Center" Text="Deletes all prepared shaders and pipelines. The next Play or Prewarm makes them again."/></DockPanel>
                </StackPanel></ScrollViewer>
              </TabItem>
            </TabControl>
            <CheckBox x:Name="ChkMinimize" Style="{StaticResource Switch}" Content="Minimize launcher while playing" Margin="0,10,0,0"/>
          </StackPanel>
        </Border>

        <StackPanel Grid.Row="2" Grid.ColumnSpan="3" Margin="0,12,0,0">
          <TextBlock x:Name="TxtWarn" Foreground="#F2C14E" FontSize="12" Margin="0,0,0,4" TextTrimming="CharacterEllipsis" Visibility="Collapsed"/>
          <TextBlock x:Name="TxtStatus" Foreground="#C8C8D6" FontSize="13" Margin="0,0,0,10" TextWrapping="Wrap"/>
        </StackPanel>
      </Grid>

      <!-- the logo's scene: its close button, shown while it runs -->
      <Button x:Name="BtnEggX" Content="&#x2715;" Style="{StaticResource Small}" Padding="10,3" HorizontalAlignment="Left"
              VerticalAlignment="Top" Margin="716,232,0,0" Visibility="Collapsed"/>

      <!-- first-time setup -->
      <Border x:Name="Setup" Visibility="Collapsed" Background="#F20B0618" CornerRadius="22">
        <Grid Margin="60,56,60,40">
          <Grid.RowDefinitions><RowDefinition Height="Auto"/><RowDefinition Height="*"/><RowDefinition Height="Auto"/></Grid.RowDefinitions>
          <StackPanel>
            <TextBlock Text="FIRST-TIME SETUP" Foreground="{StaticResource Neon}" FontSize="30" FontWeight="Black"/>
            <TextBlock x:Name="TxtStep" Foreground="#9A9AAE" FontSize="13" Margin="0,4,0,0"/>
            <Rectangle Height="2" Margin="0,12,0,0" Fill="{StaticResource Cyan}" Opacity="0.6"/>
          </StackPanel>
          <StackPanel Grid.Row="1" VerticalAlignment="Center">
            <TextBlock x:Name="TxtSetupHead" Foreground="White" FontSize="22" FontWeight="SemiBold" TextWrapping="Wrap"/>
            <TextBlock x:Name="TxtSetupBody" Foreground="#C8C8D6" FontSize="14" TextWrapping="Wrap" Margin="0,10,0,0"/>
          </StackPanel>
          <StackPanel Grid.Row="2" Orientation="Horizontal" HorizontalAlignment="Right">
            <Button x:Name="SetupAlt" Style="{StaticResource Small}" Visibility="Collapsed"/>
            <Button x:Name="SetupNext" Style="{StaticResource Small}" Padding="22,9" FontWeight="Bold"/>
          </StackPanel>
        </Grid>
      </Border>

      <!-- a list over the window: the copies of the saves, the past runs -->
      <Border x:Name="ListPage" Visibility="Collapsed" Background="#F20B0618" CornerRadius="22">
        <Grid Margin="60,56,60,40">
          <Grid.RowDefinitions><RowDefinition Height="Auto"/><RowDefinition Height="*"/><RowDefinition Height="Auto"/></Grid.RowDefinitions>
          <StackPanel>
            <TextBlock x:Name="TxtListHead" Foreground="{StaticResource Neon}" FontSize="30" FontWeight="Black"/>
            <TextBlock x:Name="TxtListText" Foreground="#9A9AAE" FontSize="13" Margin="0,4,0,0" TextWrapping="Wrap"/>
            <Rectangle Height="2" Margin="0,12,0,12" Fill="{StaticResource Cyan}" Opacity="0.6"/>
          </StackPanel>
          <ScrollViewer Grid.Row="1" VerticalScrollBarVisibility="Auto"><StackPanel x:Name="PanList"/></ScrollViewer>
          <StackPanel Grid.Row="2" Orientation="Horizontal" HorizontalAlignment="Right" Margin="0,14,0,0">
            <StackPanel x:Name="ListMore" Orientation="Horizontal"/>
            <Button x:Name="ListFolder" Content="Open the folder" Style="{StaticResource Small}"/>
            <Button x:Name="ListClose" Content="Close" Style="{StaticResource Small}" Padding="22,9" FontWeight="Bold"/>
          </StackPanel>
        </Grid>
      </Border>

      <!-- splash -->
      <Grid x:Name="Splash" IsHitTestVisible="False">
        <Grid.Background>
          <RadialGradientBrush GradientOrigin="0.5,0.45" Center="0.5,0.45" RadiusX="0.75" RadiusY="0.8">
            <GradientStop Color="#1E0B36" Offset="0"/><GradientStop Color="#0B0618" Offset="1"/>
          </RadialGradientBrush>
        </Grid.Background>
        <Grid x:Name="SplashWrap" HorizontalAlignment="Center" VerticalAlignment="Center" Margin="0,-30,0,0" Opacity="0" RenderTransformOrigin="0.5,0.5">
          <Grid.RenderTransform><ScaleTransform ScaleX="1.15" ScaleY="1.15"/></Grid.RenderTransform>
          <Grid.Effect><BlurEffect Radius="40"/></Grid.Effect>
          <TextBlock x:Name="SplashName" Text="BvtterFvcker" FontSize="104" FontWeight="Black">
            <TextBlock.Foreground><LinearGradientBrush StartPoint="0,0" EndPoint="1,1">
              <GradientStop Color="#C77DFF" Offset="0"/><GradientStop Color="#9D4EDD" Offset="0.5"/><GradientStop Color="#FF2E97" Offset="1"/>
            </LinearGradientBrush></TextBlock.Foreground>
            <TextBlock.Effect><DropShadowEffect Color="#B026FF" BlurRadius="0" ShadowDepth="0" Opacity="1"/></TextBlock.Effect>
          </TextBlock>
        </Grid>
        <TextBlock x:Name="SplashSub" Text="P R E S E N T S" Foreground="#9FF5FF" FontSize="16" HorizontalAlignment="Center"
                   VerticalAlignment="Center" Margin="0,190,0,0" Opacity="0"/>
      </Grid>
    </Grid>
  </Border>
</Window>
'@
$win = [Windows.Markup.XamlReader]::Load((New-Object System.Xml.XmlNodeReader $xaml))
$ui = @{}
foreach ($n in 'Root', 'TitleBar', 'BtnMin', 'BtnClose', 'Main', 'TxtVersion', 'BtnPlay', 'TxtPlayConsole', 'ChkConsole', 'RowBuild', 'CmbBuild', 'CmbRes',
    'CmbUp', 'CmbMode', 'TxtRender', 'CmbRt', 'CmbShaders', 'CmbDof', 'CmbAo', 'CmbCap', 'CmbVsync', 'CmbReflex', 'CmbFgCam', 'CmbVram', 'TxtVram', 'CmbRead', 'CmbPanel', 'ChkPanelWin', 'ChkCrash', 'ChkLogo', 'ChkNoAch', 'ChkMinimize', 'TxtStatus', 'TxtWarn', 'BtnPrepare',
    'RowPreset', 'RowRt', 'RowShaders', 'CmbPreset', 'ChkCustom', 'QCustom', 'TabGfx', 'TabRt', 'TabFx', 'TabAdv', 'CmbModel', 'QModel', 'CmbDlss5', 'QDlss5', 'Tabs', 'QPreset', 'QRes', 'QUp', 'QMode', 'QRt', 'QShaders', 'QDof', 'QAo', 'QCap', 'QVsync', 'QReflex', 'QFgCam',
    'QVram', 'QRead', 'QPanel', 'PanDisplay', 'PanDlss', 'PanGraphics', 'PanRaytracing', 'PanEffects', 'PanPerformance', 'PanAdvanced',
    'PanControls', 'PanKeys', 'PanMouse', 'PanExperimental', 'TabPerf', 'TabExp', 'NewFirst', 'NewPad', 'NewLag', 'NewPerf', 'TxtFind', 'TxtFindHint', 'FoundPage', 'PanFound', 'PageTools', 'TabAch', 'PanAchievements', 'AchFoot', 'RowOver', 'BtnOver', 'ChkKeyboard', 'CmbLayout', 'QLayout', 'CmbLook', 'QLook', 'ChkInvert',
    'BtnPath', 'BtnSaves', 'BtnMods', 'BtnKeysBack', 'ListPage', 'TxtListHead', 'TxtListText', 'PanList', 'ListMore', 'ListFolder', 'ListClose', 'BtnLogs', 'BtnReport', 'BtnDefender', 'BtnLarge', 'BtnNvidia', 'BtnWipe', 'BtnSetup', 'Setup', 'TxtStep', 'TxtSetupHead', 'TxtSetupBody', 'SetupAlt', 'SetupNext', 'Splash', 'SplashWrap',
    'SplashName', 'SplashSub', 'Backdrop', 'IntroWrap', 'Intro', 'LogoSoft', 'Land', 'SceneSea', 'SceneWaves', 'Glitter', 'SceneFar', 'Loading', 'RoadClip',
    'RoadLayer', 'SceneRoad', 'Leaf', 'SigA', 'SigB', 'Cop1', 'Cop2', 'Bike', 'HeadWell', 'Head', 'TxtLoad', 'LoadFill', 'FxRipples', 'FxDrops',
    'LogoSnake', 'LogoSun', 'SnakeSpin', 'SnakeTint', 'TxtBy', 'SettingsCard', 'FxBadgers', 'BtnEggX') {
    $ui[$n] = $win.FindName($n)
}
if (Test-Path -LiteralPath $iconFile) { $win.Icon = [Windows.Media.Imaging.BitmapFrame]::Create((New-Object Uri $iconFile)) }
# While the game runs ("Minimize launcher while playing"), the window leaves the screen and the taskbar and our logo
# waits in the taskbar's corner (the notification area); a click on it brings the launcher back. The game is not
# touched either way, and the launcher comes back by itself when the game ends.
$tray = New-Object Windows.Forms.NotifyIcon
$tray.Icon = if (Test-Path -LiteralPath $iconFile) { New-Object Drawing.Icon $iconFile, ([Windows.Forms.SystemInformation]::SmallIconSize) } else { [Drawing.SystemIcons]::Application }
$tray.Text = 'VIcious Cycle: the game is running (click for the launcher)'
function Hide-ToTray {
    $win.WindowState = 'Minimized'
    $win.Hide()
    $tray.Visible = $true
    Give-MemoryBack
}
function Show-FromTray {
    $tray.Visible = $false
    $win.Show()
    $win.WindowState = 'Normal'
    [void]$win.Activate()
}
$tray.Add_MouseClick({ Show-FromTray })

# ------------------------------------------------------------------ launcher.ini, the game's folder
function Get-LauncherSetting([string]$k) {
    if (Test-Path -LiteralPath $iniFile) { foreach ($l in Get-Content -LiteralPath $iniFile) { if ($l -match "^\s*$k\s*=\s*(\S+)") { return $Matches[1] } } }
    $null
}
function Set-LauncherSetting([string]$k, [string]$v) {
    $lines = @(); if (Test-Path -LiteralPath $iniFile) { $lines = @(Get-Content -LiteralPath $iniFile | Where-Object { $_ -notmatch "^\s*$k\s*=" }) }
    Save-Lines $iniFile ($lines + "$k = $v")
}
# A path as the window shows it: the user's own folder as %USERPROFILE%, so a screenshot or a stream of
# the launcher shows no account name.
function Hide-Home([string]$p) {
    if (-not $p -or -not $env:USERPROFILE) { return $p }
    [Regex]::Replace($p, [Regex]::Escape($env:USERPROFILE), '%USERPROFILE%', 'IgnoreCase')
}
function Get-GameDir {
    if (-not (Test-Path -LiteralPath $gameFile)) { return $null }
    $g = [Environment]::ExpandEnvironmentVariables("$(Get-Content -LiteralPath $gameFile -TotalCount 1)".Trim())
    if ($g -and (Test-Path -LiteralPath (Join-Path $g 'game_scarlett_master.exe'))) { return $g }
    $null
}
function Save-GameDir([string]$g) {
    if ($g -match '\.exe$') { $g = Split-Path -Parent $g }
    # Kept with the user's own folder as %USERPROFILE%: no account name in the file.
    Save-Lines $gameFile (Hide-Home $g) (New-Object Text.UTF8Encoding $true)
}
function Browse-Game {
    $d = New-Object Microsoft.Win32.OpenFileDialog
    $d.Title = 'Find game_scarlett_master.exe in your game folder'
    $d.Filter = 'Game (game_scarlett_master.exe)|game_scarlett_master.exe|All programs|*.exe'
    if ($d.ShowDialog($win)) {
        # Only the game's own program is taken: the folder saved stays the one that holds it.
        if ((Split-Path -Leaf $d.FileName) -ne 'game_scarlett_master.exe') {
            [void][Windows.MessageBox]::Show($win, "That is not game_scarlett_master.exe.`n`nPick game_scarlett_master.exe in the folder of your own game dump.", 'VIcious Cycle', 'OK', 'Warning')
            return $null
        }
        Save-GameDir $d.FileName; return (Split-Path -Parent $d.FileName)
    }
    $null
}

# ------------------------------------------------------------------ the picks <-> the drop-downs
$state = @{ loading = $true; console = 'Series S' }
function Fill-Pick($cmb, [object[]]$values, [scriptblock]$textOf) {
    $cmb.Items.Clear()
    foreach ($v in $values) {
        $it = New-Object Windows.Controls.ComboBoxItem
        $it.Content = & $textOf $v
        $it.Tag = [string]$v
        [void]$cmb.Items.Add($it)
    }
}
function Select-Pick($cmb, [string]$v) {
    for ($i = 0; $i -lt $cmb.Items.Count; $i++) { if ($cmb.Items[$i].Tag -eq $v) { $cmb.SelectedIndex = $i; return } }
    if ($cmb.Items.Count) { $cmb.SelectedIndex = 0 }
}
function Get-Pick($cmb) { if ($cmb.SelectedItem) { [string]$cmb.SelectedItem.Tag } else { '' } }
function Get-GbText([string]$mb) { ([double]$mb / 1024).ToString('0.0', [Globalization.CultureInfo]::InvariantCulture) + ' GB' }

Fill-Pick $ui.CmbBuild $builds { param($v) $v }
Fill-Pick $ui.CmbPreset $presetList { param($v) @{ 'lowest' = 'Lowest'; 'low' = 'Low'; 'medium' = 'Medium'; 'high' = 'High (recommended)'; 'higher' = 'Higher (experimental)'; 'ultra' = 'Ultra (experimental)' }[$v] }
# (A screen that is not 16:9 gets sizes in its own shape too, once the PC check names it: Add-OwnSizes. A picked one is there at once.)
$resText = { param($v) if ($v -in $sizes) { $v } else { "$v (screen's own shape)" } }
Fill-Pick $ui.CmbRes (@($last['resolution'] | Where-Object { Test-OwnShape $_ }) + $sizes) $resText
function Add-OwnSizes([string]$screen) {
    $w, $h = $screen -split 'x'
    $at = 0
    foreach ($size in @(Get-OwnSizes $w $h)) {
        if (@($ui.CmbRes.Items | Where-Object { $_.Tag -eq $size }).Count) { continue }
        $it = New-Object Windows.Controls.ComboBoxItem
        $it.Content = & $resText $size; $it.Tag = $size
        $ui.CmbRes.Items.Insert($at++, $it)
    }
}
Fill-Pick $ui.CmbUp $upscalers { param($v) $upscalerNames[$v] }
Fill-Pick $ui.CmbMode $modeList { param($v) $modeNames[$v] }
Fill-Pick $ui.CmbModel $modelList { param($v) @{ 'k' = 'K (default)'; 'l' = 'L'; 'm' = 'M'; 'e' = 'E (older, lightest)' }[$v] }
Fill-Pick $ui.CmbDlss5 @('off', 'on') { param($v) @{ 'off' = 'Off'; 'on' = 'On' }[$v] }
Fill-Pick $ui.CmbRt $rtList { param($v) $rtNames[$v] }
# (A copy without them has no row for them.)
if (-not (Test-Path -LiteralPath (Join-Path $root 'build\shader-replace'))) { $ui.RowShaders.Parent.Children.Remove($ui.RowShaders) }
Fill-Pick $ui.CmbShaders @('off', 'on') { param($v) @{ 'off' = 'Off (default)'; 'on' = 'On' }[$v] }
Fill-Pick $ui.CmbDof @('on', 'off') { param($v) @{ 'on' = 'On (console)'; 'off' = 'Off (+2 fps)' }[$v] }
Fill-Pick $ui.CmbAo @('game', 'rt') { param($v) @{ 'game' = 'Screen-space (console)'; 'rt' = 'Ray-traced' }[$v] }
Fill-Pick $ui.CmbCap $capList { param($v) if ($v -eq 'off') { 'Unlimited' } elseif ($v -like '*shown') { "$($v -replace 'shown', '') fps" } else { "$v fps" } }
Fill-Pick $ui.CmbVsync @('off', 'on') { param($v) @{ 'off' = 'Off'; 'on' = 'On' }[$v] }
Fill-Pick $ui.CmbFgCam @('on', 'off') { param($v) @{ 'on' = 'On'; 'off' = 'Off' }[$v] }
Fill-Pick $ui.CmbReflex $reflexList { param($v) @{ 'on' = 'On'; 'boost' = 'On + Boost'; 'off' = 'Off' }[$v] }
Fill-Pick $ui.CmbVram $vramList { param($v) if ($v -eq 'windows') { 'No cap' } elseif ($v -eq 'auto') { "Windows' figure" } else { Get-GbText $v } }
Fill-Pick $ui.CmbRead $readList { param($v) if ($v -eq 'off') { 'Off' } elseif ($v -eq 'nocap') { 'No cap' } else { Get-GbText $v } }
Fill-Pick $ui.CmbPanel $panelList { param($v) @{ 'off' = 'Off'; 'fps' = 'FPS'; 'gpu' = 'GPU'; 'cpu' = 'CPU'; 'full' = 'Full'; 'position' = 'Position' }[$v] }
# The Controls tab's mouse look speeds (AimSensitivity as a part of the default) and sprint modes.
$lookList = @('50', '75', '100', '125', '150', '200', '300')
Fill-Pick $ui.CmbLayout @('standard', 'classic', 'auto') { param($v) @{ standard = 'Standard'; classic = 'Classic'; auto = 'Follow the game' }[$v] }
Fill-Pick $ui.CmbLook $lookList { param($v) "$v%" }
$ui.RowBuild.ToolTip = 'release: the game for playing. diag: the same with measurements, slower. sandbox: release on a copy of your story; nothing you do in it is kept, achievements neither, and your story stays as it is.'
# The build pick shows only when more than one is built (players have the release build alone).
if ($builds.Count -le 1) { $ui.RowBuild.Visibility = 'Collapsed' }

# Plug-ins, not part of VIcious Cycle: a row has its values once its file is in the picked build's folder.
# Without it the row offers to get the file from its maker's page (`$pluginGet`: the piece of fetch.ps1), or,
# where the maker has no public page for it, is greyed out until the player puts it there.
$pluginFiles = @{ mfg_unlocker = 'mfg\MFGUnlocker.dll'; dlss5 = 'dlss5\nvngx_dlssnr.dll' }
$pluginGet = @{ mfg_unlocker = 'mfg' }
function Get-ExeDir { Join-Path $root "build\$(Get-BuildName (Get-Pick $ui.CmbBuild))" }
function Test-Plugin([string]$key) { Test-Path -LiteralPath (Join-Path (Get-ExeDir) $pluginFiles[$key]) }
# A plug-in's row as its file has it: with the file its value, else what is missing (the value is kept).
function Set-PluginRow($cmb, [string]$key, [string]$value) {
    $was = $state.loading
    $state.loading = $true
    $there = Test-Plugin $key
    $gets = $pluginGet.ContainsKey($key)
    $extra = @($cmb.Items | Where-Object { $_.Tag -in '', 'get' })
    if ($there) {
        foreach ($it in $extra) { [void]$cmb.Items.Remove($it) }
        Select-Pick $cmb $value
    } else {
        if (-not $extra.Count) {
            $says = if ($gets) { [ordered]@{ '' = 'Not there'; get = 'Get the file' } } else { @{ '' = 'Needs your file' } }
            foreach ($k in $says.Keys) {
                $it = New-Object Windows.Controls.ComboBoxItem
                $it.Tag = $k
                $it.Content = $says[$k]
                [void]$cmb.Items.Add($it)
            }
        }
        # Only what is missing can be picked: the values come with the file.
        foreach ($it in $cmb.Items) { $it.IsEnabled = $it.Tag -in '', 'get' }
        Select-Pick $cmb ''
    }
    if ($there) { foreach ($it in $cmb.Items) { $it.IsEnabled = $true } }
    $cmb.IsEnabled = $there -or ($gets -and -not $script:fetch)
    $state.loading = $was
}
# Gets the missing files of `pieces` from their makers' pages, after the player's yes to what comes and from
# where. The window stays usable meanwhile; `$done` runs at the end with '' or what went wrong.
$script:fetch = $null
function Start-Fetch([string[]]$pieces, [string]$for, [scriptblock]$done) {
    if ($script:fetch) { return }
    $dir = Get-ExeDir
    $files = Get-MissingFiles $dir $pieces
    if (-not $files.Count) { & $done ''; return }
    $from = foreach ($g in ($files | Group-Object { $_[0] })) { "$(($g.Group | ForEach-Object { Split-Path -Leaf $_[1] }) -join ', ')`n    from $($fetchPages[$g.Name].name)" }
    $ask = "$for`n`n$($from -join "`n")`n`nGet $(if ($files.Count -eq 1) { 'it' } else { 'them' }) now ($(Get-FetchSize $files) MB)?"
    if ([Windows.MessageBox]::Show($win, $ask, 'VIcious Cycle', 'YesNo', 'Question', 'Yes') -ne 'Yes') { return }
    $ps = [PowerShell]::Create()
    $said = [hashtable]::Synchronized(@{ now = '' })
    [void]$ps.AddScript({
        param($fetchPs, $dir, $names, $said)
        $ProgressPreference = 'SilentlyContinue'
        . $fetchPs
        try {
            foreach ($f in $fetchFiles) { if ($names -contains $f[1]) { $said.now = Split-Path -Leaf $f[1]; Get-MakerFile $dir $f } }
            ''
        } catch { $_.Exception.Message }
    }).AddArgument((Join-Path $here 'fetch.ps1')).AddArgument($dir).AddArgument(@($files | ForEach-Object { $_[1] })).AddArgument($said)
    $script:fetch = @{ ps = $ps; job = $ps.BeginInvoke(); said = $said; done = $done }
    $t = New-Object Windows.Threading.DispatcherTimer
    $t.Interval = [TimeSpan]::FromMilliseconds(200)
    $t.Add_Tick({
        $f = $script:fetch
        if (-not $f.job.IsCompleted) { $ui.TxtStatus.Text = "Getting $($f.said.now)..."; return }
        $this.Stop()
        $msg = try { "$(@($f.ps.EndInvoke($f.job))[-1])" } catch { $_.Exception.Message }
        $f.ps.Dispose()
        $script:fetch = $null
        $ui.TxtStatus.Text = if ($msg) { "Not there: $(Hide-Home $msg)" } else { 'The files are there.' }
        & $f.done $msg
    })
    $t.Start()
}
# The missing file of a plug-in's row, on the player's pick of 'Get the file'.
function Get-PluginFile([string]$key) {
    Start-Fetch @($pluginGet[$key]) 'This plug-in is made by someone else and is not part of VIcious Cycle.' { Show-Plugins }
    Show-Plugins
}
function Show-Plugins {
    Set-PluginRow $ui.CmbDlss5 'dlss5' $state.dlss5
    # (It toils on DLSS's painting.)
    if ((Get-Pick $ui.CmbUp) -ne 'dlss') { $ui.CmbDlss5.IsEnabled = $false }
    foreach ($c in $gameSettings.combos) {
        if ($pluginFiles.ContainsKey([string]$c.Tag.key)) { Set-PluginRow $c $c.Tag.key $c.Tag.now }
    }
}
# How much of the card's memory the last run with this Xbox and preset took at most, measured, under the limit's row.
function Show-LastMemory {
    $what = "$($state.console) $(Get-Quality)$(if (Get-Advanced) { ' advanced' })"
    $run = Read-Runs (Join-Path $root 'logs') | Where-Object { $_.card -and $_.what -eq $what } | Select-Object -First 1
    $ui.TxtVram.Visibility = if ($run) { 'Visible' } else { 'Collapsed' }
    if (-not $run) { return }
    $card = Get-CardMemoryMB
    $ui.TxtVram.Text = "Your last run with this preset took $($run.card) GB of VRAM at most$(if ($card) { ", on a GPU with $([Math]::Round($card / 1024)) GB" })."
}
function Show-Render {
    $size = Get-Pick $ui.CmbRes
    $up = Get-Pick $ui.CmbUp
    $ui.CmbMode.IsEnabled = ($up -eq 'dlss')
    $ui.CmbModel.IsEnabled = ($up -eq 'dlss')
    Show-Plugins
    $ui.TxtRender.Text = "Render resolution $(Get-RenderSize $size $modes[$(switch ($up) { 'dlss' { Get-Pick $ui.CmbMode } 'full' { 'dlaa' } default { 'quality' } })]), shown at $size"
    $exe = Join-Path $root "build\$(Get-BuildName (Get-Pick $ui.CmbBuild))\vicious.exe"
    # Fat letting go's tally, from exe; other moults empty paw, and label trots.
    $ver = if (Test-Path -LiteralPath $exe) { (Get-Item -LiteralPath $exe).VersionInfo.ProductVersion } else { 'not built' }
    $ui.TxtVersion.Text = if ($ver -and $ver -ne 'not built') { "v$ver" } else { "$ver" }
    $ui.TxtVersion.Parent.Visibility = if ($ver) { 'Visible' } else { 'Collapsed' }
}
function Load-Picks {
    $state.loading = $true
    $p = Get-Picks
    $state.console = $p.console
    Show-Console
    Select-Pick $ui.CmbBuild $p.build
    Select-Pick $ui.CmbRes $p.resolution
    Select-Pick $ui.CmbUp $p.upscaler
    Select-Pick $ui.CmbMode $p.upscaler_mode
    Select-Pick $ui.CmbModel $p.dlss_model
    $state.dlss5 = $p.dlss5
    Select-Pick $ui.CmbRt $p.ray_tracing
    Select-Pick $ui.CmbShaders $p.native_shaders
    Select-Pick $ui.CmbDof $p.depth_of_field
    Select-Pick $ui.CmbAo $p.ambient_occlusion
    Select-Pick $ui.CmbCap $p.frame_cap
    Select-Pick $ui.CmbVsync $p.vsync
    Select-Pick $ui.CmbReflex $p.reflex
    Select-Pick $ui.CmbFgCam $p.fg_camera
    Select-Pick $ui.CmbVram $p.video_memory
    Select-Pick $ui.CmbRead $p.read_ahead
    Select-Pick $ui.CmbPanel $p.perf_panel
    $ui.ChkPanelWin.IsChecked = ($p.panel_window -eq 'on')
    $ui.ChkCrash.IsChecked = ($p.crash_report -eq 'on')
    $ui.ChkLogo.IsChecked = ($p.skip_logo -ne 'off')
    $ui.ChkNoAch.IsChecked = ($p.achievements -eq 'off')
    $ui.ChkMinimize.IsChecked = ((Get-LauncherSetting 'minimize') -ne 'off')
    Set-QualityRows
    $t = Get-LauncherSetting 'tab'
    if ($t -match '^\d+$' -and [int]$t -lt $ui.Tabs.Items.Count -and $ui.Tabs.Items[[int]$t].Visibility -eq 'Visible') { $ui.Tabs.SelectedIndex = [int]$t } else { $ui.Tabs.SelectedIndex = 0 }
    Show-Render
    Show-Preset
    $state.loading = $false
}
function Save-Picks {
    if ($state.loading) { return }
    $p = [ordered]@{
        build = Get-Pick $ui.CmbBuild; console = $state.console; resolution = Get-Pick $ui.CmbRes; upscaler = Get-Pick $ui.CmbUp
        upscaler_mode = Get-Pick $ui.CmbMode; native_shaders = Get-Pick $ui.CmbShaders; depth_of_field = Get-Pick $ui.CmbDof; ambient_occlusion = Get-Pick $ui.CmbAo; video_memory = Get-Pick $ui.CmbVram
        read_ahead = Get-Pick $ui.CmbRead; ray_tracing = Get-Pick $ui.CmbRt; frame_cap = Get-Pick $ui.CmbCap; reflex = Get-Pick $ui.CmbReflex; fg_camera = Get-Pick $ui.CmbFgCam
        perf_panel = Get-Pick $ui.CmbPanel; panel_window = $(if ($ui.ChkPanelWin.IsChecked) { 'on' } else { 'off' }); crash_report = $(if ($ui.ChkCrash.IsChecked) { 'on' } else { 'off' })
        skip_logo = $(if ($ui.ChkLogo.IsChecked) { 'on' } else { 'off' }); achievements = $(if ($ui.ChkNoAch.IsChecked) { 'off' } else { 'on' }); vsync = Get-Pick $ui.CmbVsync; dlss_model = Get-Pick $ui.CmbModel; dlss5 = $state.dlss5
    }
    Write-Picks $p
}
foreach ($c in 'CmbBuild', 'CmbRes', 'CmbUp', 'CmbMode', 'CmbModel', 'CmbShaders', 'CmbDof', 'CmbAo', 'CmbCap', 'CmbVsync', 'CmbReflex', 'CmbFgCam', 'CmbVram', 'CmbRead', 'CmbPanel') {
    $ui[$c].Add_SelectionChanged({
        param($s, $e)
        if ($state.loading) { return }
        # Under Advanced, the ambient occlusion is kept as a change on top of the preset.
        if (Get-Advanced) {
            $k = @{ 'CmbAo' = 'ao' }[$s.Name]
            if ($k) { Note-AdvValue $k (Get-Pick $s) (Get-AdvBase (Get-Quality) $k) }
        }
        Show-Render; Save-Picks; Show-Preset
    })
}
$ui.CmbDlss5.Add_SelectionChanged({ if (-not $state.loading) { $state.dlss5 = Get-Pick $ui.CmbDlss5; Save-Picks } })
# A file put in while the launcher is open wakes its row as the window comes back to the front.
$win.Add_Activated({ Show-Plugins })
# The Quality drop-down (launcher.ini's quality, High when none is kept): a preset sets ray tracing,
# options.ini's graphics and the game's quality settings, and locks them. Resolution, DLSS and frame
# generation are never a preset's.
function Get-Quality {
    $q = Get-LauncherSetting 'quality'
    # (Custom, kept by an older launcher or game menu, was High with every row open: High, with Advanced.)
    if ($q -and $presets.ContainsKey($q)) { $q } else { 'high' }
}
# Advanced (launcher.ini's advanced): every graphics row open, starting from the preset's values, with the
# player's changes on top (launcher.ini's advanced_values: setting=value, the ray tracing level as
# ray_tracing, depth of field as dof, ambient occlusion as ao). Turning it on, or picking a preset under
# it, starts again from that preset exactly as it is, so its rows show what the preset is made of. Off
# plays the plain preset.
function Get-Advanced {
    $a = Get-LauncherSetting 'advanced'
    if ($a) { return $a -eq 'on' }
    (Get-LauncherSetting 'quality') -eq 'custom'
}
function Get-AdvValues {
    $h = [ordered]@{}
    $raw = Get-LauncherSetting 'advanced_values'
    if ($raw -and $raw -ne 'none') {
        foreach ($pair in ($raw -split ',')) {
            $kv = $pair -split '=', 2
            if ($kv[0] -eq 'ray_tracing' -and $kv[1] -eq 'reduced') { $kv[1] = 'off' }
            if ($kv.Count -eq 2 -and $kv[0]) { $h[[Uri]::UnescapeDataString($kv[0])] = [Uri]::UnescapeDataString($kv[1]) }
        }
    }
    $h
}
function Save-AdvValues($h) {
    $parts = @(foreach ($k in $h.Keys) { "$([Uri]::EscapeDataString([string]$k))=$([Uri]::EscapeDataString([string]$h[$k]))" })
    Set-LauncherSetting 'advanced_values' $(if ($parts.Count) { $parts -join ',' } else { 'none' })
}
# A change under Advanced kept: dropped where it is the preset's own value again.
function Note-AdvValue([string]$k, [string]$v, [string]$presetValue) {
    $h = Get-AdvValues
    if ($v -eq $presetValue) { if ($h.Contains($k)) { $h.Remove($k) } } else { $h[$k] = $v }
    Save-AdvValues $h
}
# The preset's own ray tracing level, launcher picks and Ultra rows, as Advanced starts from them.
function Get-AdvBase([string]$n, [string]$k) {
    if (Test-UltraKey $k) { if ($n -eq 'ultra' -or $k -eq 'VICIOUS_SPLIT_GI_ULTRA') { return '1' } else { return '0' } }
    switch ($k) { 'ray_tracing' { $presets[$n].ray_tracing } 'ao' { 'game' } }
}
# What the rows, ray tracing and the ambient occlusion now hold beyond preset `$n`: Advanced's changes.
function Read-AdvValues([string]$n) {
    $h = [ordered]@{}
    foreach ($c in $gameSettings.combos) {
        $r = $c.Tag
        if ((Test-CustomRow $r) -and $r.now -ne (Get-PresetValue $n $r)) { $h[$r.key] = $r.now }
    }
    foreach ($pair in @('ray_tracing', $ui.CmbRt), @('ao', $ui.CmbAo)) {
        $v = Get-Pick $pair[1]
        if ($v -and $v -ne (Get-AdvBase $n $pair[0])) { $h[$pair[0]] = $v }
    }
    foreach ($k in $ultraCombos.Keys) {
        $v = Get-Pick $ultraCombos[$k]
        if ($v -and $v -ne (Get-AdvBase $n $k)) { $h[$k] = $v }
    }
    $h
}
# Preset `$n` with Advanced's changes on top: rows, ray tracing, the ambient occlusion and settings.ini (one write),
# every row open.
function Use-Advanced([string]$n) {
    $h = Get-AdvValues
    $q = $presets[$n]
    $was = $state.loading
    $state.loading = $true
    $base = @{ 'ray_tracing' = $ui.CmbRt; 'ao' = $ui.CmbAo }
    foreach ($k in $ultraCombos.Keys) { $base[$k] = $ultraCombos[$k] }
    foreach ($k in $base.Keys) {
        $v = if ($h.Contains($k)) { $h[$k] } else { Get-AdvBase $n $k }
        Select-Pick $base[$k] $v
        # (a kept value the pick no longer has: the preset's)
        if ((Get-Pick $base[$k]) -ne $v) { Select-Pick $base[$k] (Get-AdvBase $n $k) }
    }
    if ((Get-GameOption 'graphics' 'default') -ne $q.graphics) { Set-GameOption 'graphics' $q.graphics }
    $write = [ordered]@{}
    foreach ($c in $gameSettings.combos) {
        $r = $c.Tag
        if (-not (Test-CustomRow $r)) { continue }
        $v = Get-PresetValue $n $r
        if ($h.Contains($r.key) -and @($r.values | Where-Object { $_[0] -eq $h[$r.key] }).Count) { $v = $h[$r.key] }
        if ((Get-Pick $c) -ne $v) { Select-Pick $c $v }
        $write[$r.key] = @($v, $r.section)
        $r.now = $v
        $c.IsEnabled = $true
    }
    if ($gameSettings.file) { $write['graphics'] = @($q.graphics, 'picture') }
    foreach ($b in 'PanRaytracing', 'PanAdvanced') { if ($gameSettings.buttons[$b]) { $gameSettings.buttons[$b].IsEnabled = $true } }
    $state.loading = $was
    if ($write.Count -and -not (Set-GameSettings $write)) { $ui.TxtStatus.Text = 'Quality not saved: settings.ini could not be written.' }
    Show-Render
    Save-Picks
    Show-Preset
    Set-QualityRows
}
function Show-Preset {
    $was = $state.loading
    $state.loading = $true
    $q = Get-Quality
    $adv = Get-Advanced
    Select-Pick $ui.CmbPreset $q
    $ui.ChkCustom.IsChecked = $adv
    $state.loading = $was
    Show-LastMemory
}
# A preset: the Graphics tab shows the Quality pick alone and the Ray tracing tab its level (they set every
# quality row: kept, not shown). Advanced: every row of both and the Effects and Advanced tabs show.
function Set-QualityRows {
    $vis = if (Get-Advanced) { 'Visible' } else { 'Collapsed' }
    # (Hole with lever pulled in it stays open: nothing pulls in dark.)
    $pulled = @(foreach ($k in $newCombos.Keys) { if ((Get-Pick $newCombos[$k]) -ne 'default') { $ui[$rowPlace[$k]] } })
    foreach ($c in @($ui.PanGraphics.Children)) { if ($c -ne $ui.RowPreset) { $c.Visibility = $(if ($c -in $pulled) { 'Visible' } else { $vis }) } }
    foreach ($c in @($ui.PanRaytracing.Children)) { if ($c -ne $ui.RowRt) { $c.Visibility = $(if ($c -in $pulled) { 'Visible' } else { $vis }) } }
    foreach ($n in 'TabFx', 'TabAdv') { $ui[$n].Visibility = $vis }
    if ($ui.Tabs.SelectedItem -and $ui.Tabs.SelectedItem.Visibility -ne 'Visible') { $ui.Tabs.SelectedItem = $ui.TabGfx }
}
function Use-Preset([string]$n, [string]$rt = '') {
    if (-not $presets.ContainsKey($n)) { $n = 'high' }
    Set-LauncherSetting 'quality' $n
    # Under Advanced: the new preset as it is, every row open to change from there.
    if (Get-Advanced) { Save-AdvValues @{}; Use-Advanced $n; return }
    $q = $presets[$n]
    $wasLoading = $state.loading
    $state.loading = $true
    Select-Pick $ui.CmbRt $(if ($rt) { $rt } else { $q.ray_tracing })
    $state.loading = $wasLoading
    if ((Get-GameOption 'graphics' 'default') -ne $q.graphics) { Set-GameOption 'graphics' $q.graphics }
    [void](Reset-CustomPicks)
    Set-PresetRows $n
    Show-Render
    Save-Picks
    Show-Preset
    Set-QualityRows
}
# Advanced turned on: the preset as it is, every row open to change from there.
# The ray tracing level picked stays as it is, on and off.
$ui.ChkCustom.Add_Checked({
    if ($state.loading) { return }
    Set-LauncherSetting 'advanced' 'on'
    Save-AdvValues @{}
    Note-AdvValue 'ray_tracing' (Get-Pick $ui.CmbRt) (Get-AdvBase (Get-Quality) 'ray_tracing')
    Use-Advanced (Get-Quality)
})
$ui.ChkCustom.Add_Unchecked({ if (-not $state.loading) { Set-LauncherSetting 'advanced' 'off'; Use-Preset (Get-Quality) (Get-Pick $ui.CmbRt) } })
# A ray tracing level: its tab's rows take that level's values, open to change from there under Advanced.
$ui.CmbRt.Add_SelectionChanged({
    if ($state.loading) { return }
    if (Get-Advanced) {
        $h = Get-AdvValues
        foreach ($c in $gameSettings.combos) { if ($c.Tag.tab -eq 'raytracing' -and $h.Contains($c.Tag.key)) { $h.Remove($c.Tag.key) } }
        Save-AdvValues $h
        Note-AdvValue 'ray_tracing' (Get-Pick $ui.CmbRt) (Get-AdvBase (Get-Quality) 'ray_tracing')
        Use-Advanced (Get-Quality)
        return
    }
    Set-PresetRows (Get-Quality)
    Show-Render
    Save-Picks
    Show-Preset
})
$ui.CmbPreset.Add_SelectionChanged({
    if ($state.loading) { return }
    Use-Preset (Get-Pick $ui.CmbPreset)
})
# The tab shown, kept in launcher.ini for the next start. The drop-downs' own selection changes reach
# the tabs too (a routed event): only the tabs' own count.
$ui.Tabs.Add_SelectionChanged({
    param($src, $e)
    if ($e.OriginalSource -ne $ui.Tabs -or $state.loading) { return }
    Set-LauncherSetting 'tab' ([string]$ui.Tabs.SelectedIndex)
    # The DualSense triggers row comes and goes with the pad: looked at again when its tab is opened.
    if ($ui.Tabs.SelectedItem.Content.Content -eq $ui.PanDisplay -and $gameSettings.combos.Count -and $ui.BtnPlay.IsEnabled) {
        $shown = @($gameSettings.combos | Where-Object { $_.Tag.key -eq 'dualsense_triggers' }).Count -gt 0
        $out = Get-SettingsList
        if ($out -and ($out -match "`tdualsense_triggers`t") -ne $shown) { Load-GameSettings }
    }
})
# A tooltip: what an option does, then its default in a dimmer line.
function New-Tip([string]$about, [string]$meta) {
    $tip = New-Object Windows.Controls.TextBlock
    $tip.TextWrapping = 'Wrap'
    $tip.MaxWidth = 300
    [void]$tip.Inlines.Add((New-Object Windows.Documents.Run -ArgumentList $about))
    if ($meta) {
        [void]$tip.Inlines.Add((New-Object Windows.Documents.LineBreak))
        $d = New-Object Windows.Documents.Run -ArgumentList $meta
        $d.Foreground = New-Object Windows.Media.SolidColorBrush ([Windows.Media.ColorConverter]::ConvertFromString('#9A9AB2'))
        $d.FontSize = 11
        [void]$tip.Inlines.Add($d)
    }
    $tip
}
# --- one lever, one stone: those that wake as cave wakes --------------------------------------------
# choices.ini by these scrolls holds only levers pulled away from how they were born; launch.ps1 hangs them on
# game's wall before extra-env.txt (who shouts last). Lever of picture maker (shader = $true): next dawn
# grinds its stones again first.
# Hole Experimental is dug only in den of fire keeper (devkit.txt by these scrolls), its levers sleep in
# experimental.ini. Other dens: no such hole, that bark is not sniffed.
$choiceFile = Join-Path $here 'choices.ini'
$expFile = Join-Path $here 'experimental.ini'
$expRows = @(
    @{ on = 'NewFirst'; head = 'First person & camera'
        hint = 'First person: press F5 in the game, and F5 again to go back. On a controller, pick a way in the first row here. Free camera: press F4, and F4 or B to come back. Each row applies at the next start.' }
    @{ key = 'VICIOUS_FIRST_PERSON_PAD'; label = 'First person on the controller'; dflt = 'off'; about = 'Goes into first person and out again from the controller, as F5 does. The buttons still do what the game has them do.'
        values = @(@('default', 'Off (default)'), @('view', 'Hold the view button'), @('down', 'Hold the d-pad down'), @('sticks', 'Click both sticks')) }
    @{ key = 'VICIOUS_FIRST_PERSON_SEATED'; label = 'First person in vehicles only'; dflt = 'off'; about = 'Getting into a vehicle goes into first person, getting out goes back. F5 still works in between.' }
    @{ key = 'VICIOUS_FIRST_PERSON_VIEW'; label = 'First person field of view'; dflt = 'off'; about = 'Degrees from side to side in first person. The game''s own is 84 on foot, narrower in a vehicle; both get wider together. Scopes keep theirs.'
        values = @(@('default', 'Game''s own (default)'), @('75', '75'), @('90', '90'), @('95', '95'), @('100', '100'), @('105', '105')) }
    @{ key = 'VICIOUS_FIRST_PERSON_HEAD'; label = 'Camera follows the head'; dflt = 'off'; about = 'In first person on foot the view moves with your head, and looking down no longer shows into the neck. It holds still while you aim.'
        values = @(@('default', 'Off (default)'), @('25', 'A little'), @('50', 'Half'), @('75', 'Most'), @('100', 'Full')) }
    @{ key = 'VICIOUS_FIRST_PERSON_STRAFE'; label = 'Body faces the view'; dflt = 'off'; about = 'In first person you step sideways and back instead of turning round.' }
    @{ key = 'VICIOUS_FIRST_PERSON_SEAT'; label = 'Seat view by vehicle'; dflt = 'off'; about = 'In first person you sit a little higher on motorbikes, quads and boats. Four keys under Extra in Keys (Seat up, down, forward, back) move the view a centimetre a press, up to 25, and it is kept for each vehicle model.' }
    @{ key = 'VICIOUS_FIRST_PERSON_LOOK'; label = 'Look further in vehicles'; dflt = 'off'; about = 'In first person in a vehicle the view goes 60 degrees up and 70 down. The game''s own stops at about 29 up and 46 down. On foot nothing changes.' }
    @{ key = 'VICIOUS_FIRST_PERSON_FEEL'; label = 'Feel of driving'; dflt = 'off'; about = 'In first person in cars, on bikes and in boats the view turns into bends, nods when you brake, leans, gives on bumps and jerks on a hit, and gets a little wider with speed. It stops while you look around or aim.'
        values = @(@('default', 'Off (default)'), @('25', 'A little'), @('50', 'Half'), @('75', 'Most'), @('100', 'Full')) }
    @{ key = 'VICIOUS_FIRST_PERSON_PHONE'; label = 'Phone in third person'; dflt = 'off'; about = 'Taking out the phone no longer goes into first person.'
        values = @(@('default', 'Off (default)'), @('0', 'On')) }
    @{ key = 'VICIOUS_FIRST_PERSON_SHARP'; label = 'Phone and weapon stay sharp'; dflt = 'off'; about = 'In first person the phone and the weapon in your hands are not blurred by depth of field. Cutscenes keep the game''s own look.' }
    @{ key = 'VICIOUS_FIRST_PERSON_FADE'; label = 'Black blink at the switch'; dflt = 'off'; about = 'The game blinks to black when the view goes into first person or out. Off cuts straight over.' }
    @{ key = 'VICIOUS_FIRST_PERSON_IDLE'; label = 'Idle camera in first person'; dflt = 'off'; about = 'After about a minute without input the game goes to a camera around you. Off keeps the view.'
        values = @(@('default', 'Off (default)'), @('0', 'On')) }
    @{ key = 'VICIOUS_FIRST_PERSON_CRASH'; label = 'Crash camera in first person'; dflt = 'off'; about = 'The game shows a hard crash from outside. Off keeps the view at the wheel.'
        values = @(@('default', 'Off (default)'), @('0', 'On')) }
    @{ key = 'VICIOUS_FREE_CAMERA'; label = 'Free camera'; dflt = 'on'; about = 'F4 lets the camera fly on its own, F4 or B comes back. W A S D or the left stick fly, the mouse or right stick looks, Space and Q or the triggers go up and down, + and - zoom. The mouse wheel or D-pad left and right set how fast it flies, Shift or RB is full speed, C or LB slow. Hold the right mouse button and turn the wheel to slow the world down, or click the right stick for 50, 25 and 10%. Click the wheel or the left stick to freeze the world, and again to let it go on. Coming back always sets the world to regular speed. More than 50 m away the full detail loads around the camera, and your character waits unseen where you left. In an aircraft it stays loaded around the aircraft. K or A keeps a spot, N or Y goes to the next, T or X flies a tour through them and logs its frame rate, Delete drops one.'
        values = @(@('default', 'On (default)'), @('0', 'Off')) }
    @{ on = 'NewPad'; head = '' }
    @{ key = 'VICIOUS_VIBRATION'; label = 'Vibration strength'; about = 'How strong the controller''s motors run, of what the game asks for.'
        values = @(@('default', '100% (default)'), @('0.75', '75%'), @('0.5', '50%'), @('0.25', '25%'), @('0', 'Off')) }
    @{ key = 'VICIOUS_STICKS'; label = 'Stick and trigger feel'; about = 'Soft start: a small push of a stick moves less, a full push the same. Light triggers: a trigger counts as fully pressed at 90% of its way. Menus keep the plain sticks.'
        values = @(@('default', 'As they come (default)'), @('right=soft', 'Soft start for looking'), @('left=soft right=soft', 'Soft start, both sticks'), @('right=1.25', 'Looking 25% stronger'), @('full=0.9', 'Light triggers'), @('right=soft full=0.9', 'Soft looking, light triggers')) }
    @{ key = 'VICIOUS_SPEED_LIMIT'; label = 'Cruise Control'; dflt = 'off'; about = 'With the gas held part of the way the car keeps the road''s speed limit by itself. A full press or the brake lets go at once. On the keyboard: hold the gas and turn the mouse wheel down.' }
    @{ key = 'VICIOUS_KEYS_BY_SEAT'; label = 'Keys by vehicle'; dflt = 'off'; about = 'Lines you add to bindings.ini give a control other keys in one kind of vehicle: Car, Boat, Plane, Helicopter, Airship or Passenger, a dot, then the line, as in Boat.Gas = Shift. Wanted does it on foot while you are wanted. The key pictures on screen stay those of your usual keys.' }
    @{ on = 'NewHud'; head = 'HUD and cutscenes' }
    @{ key = 'VICIOUS_HUD_SIZE'; label = 'HUD and menu size'; dflt = '100%'; about = 'How large the radar, the prompts and the menus are drawn. Smaller takes more VRAM.'
        values = @(@('default', '100% (default)'), @('75', '75%'), @('90', '90%'), @('110', '110%'), @('125', '125%')) }
    @{ key = 'VICIOUS_HUD_PLACE'; label = 'HUD on a wide screen'; dflt = 'at the edges'; about = 'Where the HUD stands on a screen wider than 16:9, with the picture in the screen''s own shape: at its edges or in a 16:9 window in the middle.'
        values = @(@('default', 'At the edges (default)'), @('middle', 'In the middle')) }
    @{ key = 'VICIOUS_LOADING_ART'; label = 'Loading pictures on a wide screen'; dflt = 'whole'; about = 'On a screen wider than 16:9: the whole picture with black at its sides, or the screen filled with its top and bottom cut off.'
        values = @(@('default', 'Whole (default)'), @('fill', 'Fill the screen')) }
    @{ key = 'VICIOUS_FILM_BARS'; label = 'Black bars in cutscenes'; dflt = 'on'; about = 'Off: cutscenes fill the whole screen. What the bars hid can show things that were not meant to be seen.'
        values = @(@('default', 'On (default)'), @('0', 'Off')) }
    @{ on = 'NewLag'; head = '' }
    @{ key = 'VICIOUS_ANTILAG'; label = 'AMD Anti-Lag 2'; dflt = 'off'; about = 'AMD GPUs only: the driver holds each frame back until the GPU can take it, so your input is read later and less lag builds up. Off while DLSS frame generation runs.' }
    @{ on = 'NewRr'; head = 'Ray Reconstruction' }
    @{ key = 'VICIOUS_RAY_RECONSTRUCTION'; label = 'Ray Reconstruction'; dflt = 'off'; about = 'NVIDIA''s model that takes the noise out of ray-traced light while it upscales, in place of DLSS''s ordinary one. Reflections and light get clearer and steadier; it costs GPU time and VRAM. Works only with DLSS as the upscaler, on RTX cards. Clearer also hands it the game''s reflections before the game smooths them.'
        values = @(@('default', 'Off (default)'), @('1', 'On'), @('raw', 'On, clearer reflections')) }
    @{ key = 'VICIOUS_RAY_MODEL'; label = 'Ray Reconstruction model'; dflt = 'the file''s own'; about = 'Which of NVIDIA''s models Ray Reconstruction uses. They differ in how they look and in GPU time. One your file does not have is left out, and the file''s own is used. Works only with Ray Reconstruction on.'
        values = @(@('default', 'File''s own (default)'), @('d', 'D'), @('e', 'E'), @('f', 'F')) }
    @{ on = 'NewGfx'; head = 'Shadows, water and distance' }
    @{ key = 'VICIOUS_SUN_REACH'; label = 'Sun shadow distance'; about = 'How far from the camera the sun casts shadows, at sun shadow quality High. Farther costs GPU time, and far shadows get softer.'
        values = @(@('default', '390 m (default)'), @('0', '320 m'), @('1.6', '480 m'), @('2', '580 m')) }
    @{ key = 'VICIOUS_CLEAR_WATER'; label = 'Clearer water'; dflt = 'off'; about = 'Water never drops to its low quality form. Clearest also draws what is under the surface in a second pass. Costs GPU time near water.'
        values = @(@('default', 'Off (default)'), @('1', 'Clearer'), @('2', 'Clearest')) }
    @{ key = 'VICIOUS_CALM_WATER'; label = 'Calmer water reflections'; dflt = 'off'; about = 'The game sends one ray for every four points of its water, and the grain of single rays swims with the waves. This gathers the rays around each point that fit its wave, for a small cost in GPU time.' }
    @{ key = 'VICIOUS_ROUGH_MIRRORS'; label = 'Reflections on rough surfaces'; dflt = 'off'; about = 'Ray-traced reflections also on rougher surfaces, like worn metal and damp asphalt. Costs GPU time. Needs ray tracing.'
        values = @(@('default', 'Off (default)'), @('1', 'More surfaces'), @('2', 'Nearly all')) }
    @{ key = 'VICIOUS_EVEN_FOG'; label = 'Smoother fog and smoke'; dflt = 'off'; about = 'The game draws a quarter of the points of its fog each frame, which leaves a fine pattern where light moves in it. This evens the pattern out, for a very small cost.' }
    @{ key = 'VICIOUS_SOFT_FAR'; label = 'Soft change of far models'; dflt = 'off'; about = 'Far trees and blocks fade from one shape into the next over a longer distance, not in one step.'
        values = @(@('default', 'Off (default)'), @('1', 'Soft'), @('2', 'Softest')) }
    @{ key = 'VICIOUS_LONG_TREES'; label = 'Longer change of trees'; dflt = 'off'; about = 'Trees change from their flat far form to the full one over 10 m instead of 5 m.' }
    @{ on = 'NewRt'; head = 'Reflections and light' }
    @{ key = 'VICIOUS_REFLECTION_SIZE'; label = 'Ray-traced reflection size'; dflt = 'the game''s own'; about = 'The game traces reflections at half size, and at full size with Global illumination at Ultra. This sets the size apart from it: full is sharper and costs GPU time, half is cheaper at Ultra.'
        values = @(@('default', 'Game''s own (default)'), @('half', 'Half'), @('full', 'Full')) }
    @{ key = 'VICIOUS_REFLECTION_REACH'; label = 'Ray-traced reflection distance'; dflt = 'the game''s own'; about = 'How far a reflection ray looks before the game fills in its simple picture of the surroundings. Farther shows more in mirrors and glass and costs GPU time.'
        values = @(@('default', 'Game''s own (default)'), @('50', 'Half'), @('150', 'One and a half times'), @('200', 'Twice'), @('300', 'Three times')) }
    @{ key = 'VICIOUS_REFLECTION_SMOOTHING'; label = 'Ray-traced reflection smoothing'; dflt = 'the game''s own'; about = 'The game smooths its traced reflections in four passes. Fewer keep more detail and cost less GPU time, with more grain; off shows the bare rays.'
        values = @(@('default', '4 passes (default)'), @('3', '3 passes'), @('2', '2 passes'), @('1', '1 pass'), @('off', 'Off')) }
    @{ key = 'VICIOUS_LIGHT_TRAILS'; label = 'Ray-traced light trails'; dflt = 'the game''s own'; about = 'How long earlier frames count in ray-traced reflections and bounced light. Shorter leaves less of a trail behind lights and moving things and shows more grain.'
        values = @(@('default', 'Game''s own (default)'), @('short', 'Shorter')) }
    @{ key = 'VICIOUS_GI_ATLAS_16'; label = 'Ultra light probes at 16'; dflt = 'off'; shader = $true; about = 'At Ultra global illumination the light probes keep the size of the other levels. For mirrors indoors that turn pink or blue.' }
    @{ key = 'VICIOUS_RAY_MATERIALS'; label = 'More ray tracing materials'; dflt = 'off'; about = 'Rays may hit 16,384 materials a frame, not 8,192, as on Series X. For objects missing in reflections and shadows on Series S.' }
    @{ key = 'VICIOUS_RAY_ROOM'; label = 'More ray tracing memory (9 GB+)'; dflt = 'off'; about = 'On GPUs with 9 GB of VRAM or more, ray tracing at every level gets the memory of the highest one: 700 MB. For shadows and reflections that come late in busy streets.' }
    @{ on = 'NewPerf'; head = '' }
    @{ key = 'VICIOUS_EVEN_SHOWN'; label = 'Even frame times'; dflt = 'off'; about = 'With a frame rate limit on, a frame that is ready early waits until it is due. Smoother motion, about 3 ms more input delay.' }
    @{ key = 'VICIOUS_BACKGROUND_CAP'; label = 'Frame limit in the background'; dflt = 'off'; about = 'The most frames per second while the game is behind other windows or minimized. Keeps the PC cooler and leaves other programs more room.'
        values = @(@('default', 'Off (default)'), @('10', '10 fps'), @('15', '15 fps'), @('30', '30 fps')) }
    @{ key = 'VICIOUS_LIGHT'; label = 'Potato Mode'; dflt = 'off'; about = 'Every start runs with the Lowest preset, whatever your settings say; they stay as they are. For a GPU with 4 GB of VRAM.' }
    @{ on = 'NewWeather'; head = 'Weather and seasons (experimental)'
        hint = 'Experimental because the game does not do these by itself. Its seasons belong to the story, which decides when each one begins, and its snow was left unfinished: no weather in the story uses it. With these on, the weather can differ from what the story expects. All are off by default.' }
    @{ key = 'VICIOUS_WEATHER_PICK'; label = 'Weather'; dflt = 'off'; about = 'Outside missions the weather you pick stays. Missions and cutscenes keep theirs, and the pick is not saved. Does nothing while Snow is falling. Turns on Weather that moves on too. Default: Off.'
        values = @(@('default', 'Game''s own (default)'), @('clouds', 'Clouds'), @('overcast', 'Overcast'), @('overcastdark', 'Dark clouds'), @('misty', 'Mist'), @('fog', 'Fog'), @('drizzle', 'Drizzle'), @('shower', 'Showers'), @('rain', 'Rain'), @('thunder', 'Thunder'), @('thunderstorm', 'Thunderstorm')) }
    @{ key = 'VICIOUS_RAIN'; label = 'Rain in free roam'; dflt = 'off'; about = 'Rainy weather outside missions brings rain where the game shows only the dark sky.' }
    @{ key = 'VICIOUS_WEATHER_FIX'; label = 'Weather that moves on'; dflt = 'off'; about = 'Mends the game''s own weather schedule: weather no longer stays the same for days, or changes at once, after a mission. Off is the console''s behaviour.' }
    @{ key = 'VICIOUS_WEATHER_VARIED'; label = 'More changing weather'; dflt = 'off'; about = 'Spells of clouds, fog, rain and storms between the game''s own weather, which is mostly clear early in the story. Missions keep theirs. Rain can cost frames. Turns on Weather that moves on too.' }
    @{ key = 'VICIOUS_SEASON_FOLLOWS'; label = 'Seasons follow the story'; dflt = 'off'; about = 'If the game missed a change of season, the weather of the season your story has reached comes in free roam. It never goes back a season. Turns on Weather that moves on too.' }
    @{ key = 'VICIOUS_SNOW'; label = 'Snow'; dflt = 'off'; about = 'The game''s own unfinished snow: on the ground, falling, or a blizzard. Tree tops stay green, and missions keep the snow too. Turns on Weather that moves on too. Default: Off.'
        values = @(@('default', 'Off (default)'), @('1', 'On the ground'), @('2', 'Falling'), @('3', 'Blizzard')) }
    @{ on = 'PanExperimental'; head = 'Speed and memory' }
    @{ key = 'VICIOUS_GEOMETRY_WHOLE'; label = 'Whole geometry buffers (14 GB+)'; dflt = 'off'; about = 'On cards with 14 GB+ of VRAM, geometry buffers get one whole allocation instead of chunks. Costs VRAM; does nothing on smaller cards.' }
    @{ key = 'VICIOUS_SLOW_TIME'; label = 'Real time under 15 fps'; dflt = 'off'; about = 'Under 15 fps the game runs in slow motion. With this it keeps its pace down to 10 fps. Bigger steps can upset physics and scripts.' }
    @{ on = 'PanExperimental'; head = 'Sound and menus' }
    @{ key = 'VICIOUS_REVERB_LEVEL'; label = 'Reverb level'; about = 'Volume of the convolution reverb (rooms, TVs, phone calls). 1x is the exact result of the convolution; 2x is 6 dB louder, as in earlier builds.'
        values = @(@('default', '1x (default)'), @('2', '2x (+6 dB)')) }
    @{ key = 'VICIOUS_SOUND_BLOCKS'; label = 'Sound buffer'; dflt = 'off'; about = 'How much finished sound waits for the output. 43 ms helps against crackling in heavy places; the sound comes 21 ms later.'
        values = @(@('default', '21 ms (default)'), @('8', '43 ms')) }
    @{ key = 'VICIOUS_LEAVE_ROW'; label = 'Exit Game in the pause menu'; dflt = 'off'; about = 'Shows the game''s own Exit Game row in its pause menu. It ends the game as closing its window does, with your last save on disk. It makes no new save.' }
    @{ key = 'VICIOUS_SKIP_START'; label = 'Skip the start screen'; dflt = 'off'; about = 'Presses the button on the start screen for you, once the screen stands. Anything you press yourself, or a message on screen, stops it.' }
    @{ on = 'PanExperimental'; head = 'Controller and camera' }
    @{ key = 'VICIOUS_CLICK_TRIGGERS'; label = 'Light press on click triggers'; dflt = 'off'; about = 'For controllers whose triggers only click: press both sticks and pull the right trigger, then the d-pad up and down set how far the triggers count as pressed until you let the sticks go.' }
    @{ key = 'VICIOUS_SCENE_RUN'; label = 'Measured tour'; dflt = 'off'; about = 'Flies the free camera''s tour by itself 15 seconds after you stand in the world: once to load everything, then the rounds that count. The result is added to logs\scenes\scenes.txt, each frame''s time to a file beside it. Needs two kept spots. Pick a time of day and a weather too, so every run shows the same. F4 stops it.'
        values = @(@('default', 'Off (default)'), @('1', '1 round'), @('3', '3 rounds'), @('5', '5 rounds')) }
    @{ on = 'PanExperimental'; head = 'Picture' }
    @{ key = 'VICIOUS_ADDRESS0_GREY'; label = 'Gray for missing textures'; dflt = 'off'; about = 'A texture the game has not placed yet shows gray instead of black.' }
    @{ key = 'VICIOUS_STANDIN_CLEAR'; label = 'Clear stand-ins'; dflt = 'off'; about = 'Smoke, exhaust, fire and cut-outs that wait for their texture draw nothing instead of gray squares.' }
    @{ key = 'VICIOUS_NEW_STILL'; label = 'Shadows of new objects'; dflt = 'off'; about = 'Objects that just appeared or changed their level of detail count as standing still. For dotted ray traced sun shadows on them.' }
    @{ key = 'VICIOUS_FAR_CORNERS'; label = 'Steady full-detail area'; dflt = 'off'; about = 'Works out the edge of the full-detail area in 64 bits. For small things beside the player that vanish for single frames.' }
    @{ key = 'VICIOUS_PHONE_SCREEN'; label = 'Brighter phone in sunlight'; dflt = 'off'; about = 'In very bright places the phone''s screen is up to four times as bright, so it can be read at noon. In the evening and indoors it stays as it is, and so do TVs and shop screens.' }
    @{ key = 'VICIOUS_STREAM_SHARP'; label = 'Sharper textures with an upscaler'; dflt = 'off'; about = 'Textures load as sharp as the shown resolution asks for, not the smaller rendered one, at most one level more. Takes more VRAM.' }
    @{ key = 'VICIOUS_SCENE_DETAIL'; label = 'Full object distance in cutscenes'; dflt = 'off'; about = 'Under Low and Medium, objects keep their detailed models as far as on the console while a cutscene runs. Can cost frames in cutscenes.' }
    @{ on = 'PanExperimental'; head = 'Shaders (a change rebuilds them at the next start)' }
    @{ key = 'VICIOUS_LONG_NOISE'; label = 'Long reflection noise'; dflt = 'off'; shader = $true; about = 'For grain that stands still on half-rough, shiny floors: the noise that fades reflections out repeats after 256 frames, not 8. The next start makes one shader again.' }
    @{ key = 'VICIOUS_WAVE_LANES'; label = 'Shader lanes'; dflt = 'by the card'; shader = $true; about = 'How many pixels or values a compute shader works on side by side. The Xbox uses 64. AMD cards run 64, NVIDIA cards 32 (as two halves), with the same picture. 32 makes an AMD card work as an NVIDIA one does. All shaders are made again.'
        values = @(@('default', 'By the card (default)'), @('32', '32')) }
    @{ key = 'VICIOUS_HALF_SUM_PARTIAL'; label = 'Wave64 partial half sums'; dflt = 'on'; shader = $true; about = 'On wave64 GPUs (AMD), fp16 sums inside a branch use only the active lanes, as the console does.' }
)
# Where man sits each stone: hole by its name, and wall that hole is cut in.
$newPlaces = @{ NewFirst = 'PanControls'; NewPad = 'PanControls'; NewHud = 'PanDisplay'; NewLag = 'PanDlss'; NewRr = 'PanDlss'
    NewGfx = 'PanGraphics'; NewRt = 'PanRaytracing'; NewPerf = 'PanPerformance'; NewWeather = 'PanPerformance'; PanExperimental = 'PanExperimental' }
# (Holes at foot of wall: game's own stones come first, each time they are carried in anew.)
$newLast = 'NewHud', 'NewRr', 'NewGfx', 'NewRt', 'NewWeather'
$rowPlace = @{}
foreach ($r in $expRows) { if ($r.on) { $spot = $r.on } else { $rowPlace[$r.key] = $spot } }
$expKeys = @($rowPlace.Keys | Where-Object { $devKit -or $rowPlace[$_] -ne 'PanExperimental' })
# (Game's own stones that sit in one of these holes and not on their own wall.)
$settingSpots = @{ key_icons = 'NewPad'; camera_shake = 'NewFirst'; terrain_virtual_texture_quality = 'NewLooks' }
function Read-Experimental {
    $h = @{}
    foreach ($f in $choiceFile, $expFile) {
        if (($f -eq $expFile -and -not $devKit) -or -not (Test-Path -LiteralPath $f)) { continue }
        foreach ($l in Get-Content -LiteralPath $f) { if ($l -match '^\s*(VICIOUS_\w+)\s*=\s*(.*?)\s*$') { $h[$Matches[1]] = $Matches[2] } }
    }
    # Lever with no stone here is grown in or gone: its wish counts for nothing.
    foreach ($k in @($h.Keys)) { if ($expKeys -notcontains $k) { $h.Remove($k) } }
    $h
}
function Save-Experimental($h) {
    foreach ($f in $choiceFile, $expFile) {
        if ($f -eq $expFile -and -not $devKit) { continue }
        $mine = @($h.Keys | Where-Object { ($rowPlace[$_] -eq 'PanExperimental') -eq ($f -eq $expFile) } | Sort-Object)
        if (-not $mine.Count) { Remove-Item -LiteralPath $f -ErrorAction SilentlyContinue; continue }
        Save-Lines $f (@('# The launcher''s switches set away from their default.') + @($mine | ForEach-Object { "$_=$($h[$_])" }))
    }
}
$newCombos = @{}
function Add-ExperimentalRows {
    $set = Read-Experimental
    Save-Experimental $set
    if (-not $devKit) { $ui.TabExp.Visibility = 'Collapsed' }
    $expCombos = New-Object Collections.ArrayList
    foreach ($n in $newLast) {
        $ui[$n] = New-Object Windows.Controls.StackPanel
        [void]$ui[$newPlaces[$n]].Children.Add($ui[$n])
    }
    foreach ($r in $expRows) {
        if ($r.on) {
            $panel = if ($r.on -ne 'PanExperimental' -or $devKit) { $ui[$r.on] }
            if (-not $panel) { continue }
            foreach ($w in @('Heading', $r.head), @('Hint', $r.hint)) {
                if (-not $w[1]) { continue }
                $h = New-Object Windows.Controls.TextBlock
                $h.Text = $w[1]
                $h.Style = $win.FindResource($w[0])
                [void]$panel.Children.Add($h)
            }
            if ($r.head -eq 'Picture') {
                $ui.NewLooks = New-Object Windows.Controls.StackPanel
                [void]$panel.Children.Add($ui.NewLooks)
            }
            continue
        }
        if (-not $panel) { continue }
        # (ContainsKey: a hashtable's .values without that key is its own Values, every string of the row.)
        $vals = if ($r.ContainsKey('values')) { $r['values'] } elseif ($r.dflt -eq 'on') { @(@('default', 'On (default)'), @('0', 'Off')) } else { @(@('default', 'Off (default)'), @('1', 'On')) }
        $row = New-Object Windows.Controls.DockPanel
        $row.Style = $win.FindResource('Row')
        $cmb = New-Object Windows.Controls.ComboBox
        $cmb.Style = $win.FindResource('Pick')
        foreach ($v in $vals) {
            $it = New-Object Windows.Controls.ComboBoxItem
            $it.Content = $v[1]
            $it.Tag = $v[0]
            [void]$cmb.Items.Add($it)
        }
        Select-Pick $cmb $(if ($set.ContainsKey($r.key)) { $set[$r.key] } else { 'default' })
        $cmb.Tag = $r
        $cmb.Add_SelectionChanged({
            param($s, $e)
            $x = $s.Tag
            $h = Read-Experimental
            $v = Get-Pick $s
            if ($v -eq 'default') { $h.Remove($x.key) } else { $h[$x.key] = $v }
            Save-Experimental $h
            $ui.TxtStatus.Text = "$($x.label): applies at the next start" + $(if ($x.shader) { ', which rebuilds the shaders first.' } else { '.' })
        })
        [void]$row.Children.Add($cmb)
        if ($rowPlace[$r.key] -eq 'PanExperimental') { [void]$expCombos.Add($cmb) }
        $newCombos[$r.key] = $cmb
        $left = New-Object Windows.Controls.StackPanel
        $left.Orientation = 'Horizontal'
        $lbl = New-Object Windows.Controls.TextBlock
        $lbl.Style = $win.FindResource('Label')
        $lbl.TextTrimming = 'CharacterEllipsis'
        $lbl.MaxWidth = 290
        [void]$lbl.Inlines.Add((New-Object Windows.Documents.Run -ArgumentList $r.label))
        [void]$left.Children.Add($lbl)
        $q = New-Object Windows.Controls.Border
        $q.Style = $win.FindResource('Q')
        $qm = New-Object Windows.Controls.TextBlock
        $qm.Text = '?'
        $qm.Style = $win.FindResource('QMark')
        $q.Child = $qm
        $q.ToolTip = New-Tip $r.about "Default: $($vals[0][1] -replace ' \(default\)', '')$(if ($nonParity.Contains($r.key)) { ' (on: non-parity)' })$(if ($r.shader) { '. Changing it rebuilds the shaders at the next start.' })"
        [void]$left.Children.Add($q)
        [void]$row.Children.Add($left)
        [void]$panel.Children.Add($row)
    }
    # Hole back to how it was dug.
    if (-not $devKit) { return }
    $b = New-Object Windows.Controls.Button
    $b.Content = 'Default settings'
    $b.Style = $win.FindResource('Small')
    $b.HorizontalAlignment = 'Right'
    $b.Margin = '0,14,0,4'
    $b.Tag = $expCombos
    $b.Add_Click({
        param($s)
        foreach ($c in $s.Tag) { Select-Pick $c 'default' }
        foreach ($c in $gameSettings.combos.ToArray()) { if ($settingSpots[$c.Tag.key] -eq 'NewLooks') { Select-Pick $c (Get-PresetValue (Get-Quality) $c.Tag) } }
        $ui.TxtStatus.Text = "Defaults: this tab's switches are back to their defaults."
    })
    [void]$ui.PanExperimental.Children.Add($b)
}
Add-ExperimentalRows

# --- Ultra's own fixes: the last rows of the Advanced tab ---------------------------------------------
# On with the Ultra preset, off with the others (the lighting passes in parts: on with every one). Under Advanced each can be changed, kept beside the preset
# like every other row there (launcher.ini's advanced_values, by the switch's name, 1 or 0); launch.ps1
# puts them in the game's environment.
$ultraHint = 'Fixes for what only Ultra uses. To run Ultra on a smaller card, keep DLSS on and take these down first: Global illumination quality (High traces a quarter of Ultra''s reflection rays), Sun shadow quality, Volumetrics quality, Water quality and Mirror quality for the GPU; Texture detail for VRAM; Object detail distance for the CPU.'
$ultraRows = @(
    @{ key = 'VICIOUS_REFL_DIRECT'; label = 'Full-size reflections direct'; about = 'At Ultra global illumination, reflections are traced at the full render size. This leaves out the upscale pass made for half-size ones, so it costs nothing. Off: flat, smeared reflections that trail in motion. With Global illumination quality below Ultra it does nothing.' }
    @{ key = 'VICIOUS_SPLIT_GI_ULTRA'; label = 'Split lighting passes'; about = 'At Ultra global illumination, seven large lighting passes go to the GPU in parts, as they are too big for one from a render size of 1440p up. Off: part of the light and shadows is left out at those sizes. With DLSS the render size is smaller, and below 1440p it does nothing.' }
    @{ key = 'VICIOUS_ALIAS_POOL_FULL'; label = 'Full alias pool (4 GB)'; about = 'Ultra at native 4K needs more than the usual 2 GB pool for a frame''s temporary images; without this the game closes as it starts. It reserves addresses only, no VRAM. With DLSS or at a lower resolution it changes nothing.' }
)
$ultraCombos = @{}
function Test-UltraKey([string]$k) { @($ultraRows | Where-Object { $_.key -eq $k }).Count -gt 0 }
# The rows made (again) in the Advanced tab, each at its kept value or the preset's.
function Add-UltraRows {
    $n = Get-Quality
    $kept = if (Get-Advanced) { Get-AdvValues } else { @{} }
    $ultraCombos.Clear()
    $panel = $ui.PanAdvanced
    foreach ($t in @('Heading', 'Ultra'), @('Hint', $ultraHint)) {
        $b = New-Object Windows.Controls.TextBlock
        $b.Style = $win.FindResource($t[0])
        $b.Text = $t[1]
        [void]$panel.Children.Add($b)
        $gameSettings.rows.Add(@($panel, $b))
    }
    foreach ($r in $ultraRows) {
        $row = New-Object Windows.Controls.DockPanel
        $row.Style = $win.FindResource('Row')
        $cmb = New-Object Windows.Controls.ComboBox
        $cmb.Style = $win.FindResource('Pick')
        foreach ($v in @('1', 'On'), @('0', 'Off')) {
            $it = New-Object Windows.Controls.ComboBoxItem
            $it.Content = $v[1]
            $it.Tag = $v[0]
            [void]$cmb.Items.Add($it)
        }
        $now = $kept[$r.key]
        Select-Pick $cmb $(if ($now -in '0', '1') { $now } else { Get-AdvBase $n $r.key })
        $cmb.Tag = $r
        $cmb.Add_SelectionChanged({
            param($s, $e)
            if ($state.loading) { return }
            $x = $s.Tag
            if (Get-Advanced) { Note-AdvValue $x.key (Get-Pick $s) (Get-AdvBase (Get-Quality) $x.key) }
            $ui.TxtStatus.Text = "$($x.label): applies at the next start."
        })
        [void]$row.Children.Add($cmb)
        $ultraCombos[$r.key] = $cmb
        $left = New-Object Windows.Controls.StackPanel
        $left.Orientation = 'Horizontal'
        $lbl = New-Object Windows.Controls.TextBlock
        $lbl.Style = $win.FindResource('Label')
        $lbl.TextTrimming = 'CharacterEllipsis'
        $lbl.MaxWidth = 290
        [void]$lbl.Inlines.Add((New-Object Windows.Documents.Run -ArgumentList $r.label))
        [void]$left.Children.Add($lbl)
        $q = New-Object Windows.Controls.Border
        $q.Style = $win.FindResource('Q')
        $qm = New-Object Windows.Controls.TextBlock
        $qm.Text = '?'
        $qm.Style = $win.FindResource('QMark')
        $q.Child = $qm
        $q.ToolTip = New-Tip $r.about $(if ($r.key -eq 'VICIOUS_SPLIT_GI_ULTRA') { 'Default: On. Off is non-parity' } else { 'Default: On with the Ultra preset, Off with the others' })
        [void]$left.Children.Add($q)
        [void]$row.Children.Add($left)
        [void]$panel.Children.Add($row)
        $gameSettings.rows.Add(@($panel, $row))
    }
}

# --- Achievements: the ones earned on this PC (achievements.txt beside settings.ini, written by the game), with
# names, lines and icons from loading\achievements. One without a way to earn it there stays hidden until it is.
function Get-AchievementFolder {
    if ($gameSettings.file) { return (Split-Path -Parent $gameSettings.file) }
    $data = Get-GameUserDir 'VICIOUS_DATA_DIR' 'saves' 'data'
    if (-not (Test-Path -LiteralPath $data)) { return $null }
    $found = Get-ChildItem -LiteralPath $data -Directory -ErrorAction SilentlyContinue |
        Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'settings.ini') } | Select-Object -First 1
    if ($found) { $found.FullName } else { $null }
}
function Read-AchievementLines([string]$file, [string]$pattern) {
    $out = @{}
    if (-not $file -or -not (Test-Path -LiteralPath $file)) { return $out }
    foreach ($l in Get-Content -LiteralPath $file -Encoding UTF8) {
        if ($l -match '^\s*#') { continue }
        if ($l -match $pattern) { $out[[int64]$Matches[1]] = $Matches }
    }
    $out
}
$achievementArt = Join-Path $PSScriptRoot '..\loading\achievements'
function New-AchievementText([string]$text, [string]$style) {
    $l = New-Object Windows.Controls.TextBlock
    $l.Text = $text
    $l.Style = $win.FindResource($style)
    $l.TextTrimming = 'CharacterEllipsis'
    $l
}
function Add-Achievement($a) {
    $row = New-Object Windows.Controls.DockPanel
    $row.Style = $win.FindResource('Row')
    $png = Join-Path $achievementArt "$($a.id).png"
    if (-not $a.hidden -and (Test-Path -LiteralPath $png)) {
        $bmp = New-Object Windows.Media.Imaging.BitmapImage
        $bmp.BeginInit(); $bmp.CacheOption = 'OnLoad'; $bmp.UriSource = New-Object Uri ((Resolve-Path -LiteralPath $png).Path); $bmp.EndInit(); $bmp.Freeze()
        $mark = New-Object Windows.Controls.Image
        $mark.Source = $bmp
        [Windows.Media.RenderOptions]::SetBitmapScalingMode($mark, 'HighQuality')
    } else {
        $mark = New-Object Windows.Controls.Border
        $mark.CornerRadius = 8
        $mark.BorderThickness = 1
        $mark.BorderBrush = (New-Object Windows.Media.BrushConverter).ConvertFromString('#4A4066')
        $q = New-AchievementText '?' 'Hint'
        $q.HorizontalAlignment = 'Center'; $q.VerticalAlignment = 'Center'
        $mark.Child = $q
    }
    $mark.Width = 48; $mark.Height = 48
    $mark.Margin = New-Object Windows.Thickness 0, 0, 12, 0
    if (-not $a.earned) { $mark.Opacity = 0.45 }
    [void]$row.Children.Add($mark)
    if ($a.right) {
        $r = New-AchievementText $a.right 'Label'
        $r.Foreground = (New-Object Windows.Media.BrushConverter).ConvertFromString('#9A9AB0')
        $r.VerticalAlignment = 'Center'
        [Windows.Controls.DockPanel]::SetDock($r, 'Right')
        [void]$row.Children.Add($r)
    }
    $texts = New-Object Windows.Controls.StackPanel
    $texts.VerticalAlignment = 'Center'
    $name = New-AchievementText $a.name 'Label'
    if (-not $a.earned) { $name.Foreground = (New-Object Windows.Media.BrushConverter).ConvertFromString('#B4B4C6') }
    [void]$texts.Children.Add($name)
    if ($a.line) { [void]$texts.Children.Add((New-AchievementText $a.line 'Hint')) }
    # How far it is: a bar in the accent's colours over a track.
    if ($null -ne $a.part) {
        $track = New-Object Windows.Controls.Grid
        $track.Height = 6
        $track.Margin = New-Object Windows.Thickness 0, 5, 0, 0
        foreach ($share in [Math]::Max($a.part, 0.0001), [Math]::Max(1 - $a.part, 0.0001)) {
            $c = New-Object Windows.Controls.ColumnDefinition
            $c.Width = New-Object Windows.GridLength $share, 'Star'
            $track.ColumnDefinitions.Add($c)
        }
        $brushes = New-Object Windows.Media.BrushConverter
        $under = New-Object Windows.Controls.Border
        $under.CornerRadius = 3
        $under.Background = $brushes.ConvertFromString('#332B4A')
        [Windows.Controls.Grid]::SetColumnSpan($under, 2)
        $bar = New-Object Windows.Controls.Border
        $bar.CornerRadius = 3
        $bar.Background = New-Object Windows.Media.LinearGradientBrush ([Windows.Media.Color]::FromRgb(0xFF, 0x2E, 0x97)), ([Windows.Media.Color]::FromRgb(0x00, 0xE5, 0xFF)), 0
        [void]$track.Children.Add($under); [void]$track.Children.Add($bar)
        [void]$texts.Children.Add($track)
    }
    [void]$row.Children.Add($texts)
    [void]$ui.PanAchievements.Children.Add($row)
}
# The list back to nothing after two confirmations: the file is put aside as achievements-before.txt, so the game and
# this tab begin a new one. The saves are not touched.
function Reset-Achievements {
    $dir = Get-AchievementFolder
    $file = if ($dir) { Join-Path $dir 'achievements.txt' }
    if (-not $file -or -not (Test-Path -LiteralPath $file)) { return }
    # (The game holds the list while it runs, and would write it back.)
    if (Get-Process vicious -ErrorAction SilentlyContinue) { [void][Windows.MessageBox]::Show($win, 'Close the game first.', 'Start over'); return }
    $ask = "Start your achievements over?`n`nEverything you earned, all progress and your death count go back to zero.`n`nYour saves stay as they are. Loading one gives back what the game already counted in it; for a clean start, begin a new story."
    if ([Windows.MessageBox]::Show($win, $ask, 'Start over', 'YesNo', 'Warning', 'No') -ne 'Yes') { return }
    if ([Windows.MessageBox]::Show($win, 'Are you really sure? This empties the whole list.', 'Start over', 'YesNo', 'Warning', 'No') -ne 'Yes') { return }
    try { Move-Item -LiteralPath $file -Destination (Join-Path $dir 'achievements-before.txt') -Force -ErrorAction Stop }
    catch { [void][Windows.MessageBox]::Show($win, "Could not start over: $(Hide-Home $_.Exception.Message)", 'Start over', 'OK', 'Error') }
    Show-Achievements
}
# The easter egg's own: its line goes into the list (while the game runs, the list is the game's).
function Set-EggFound {
    $dir = Get-AchievementFolder
    if (-not $dir -or (Get-Process vicious -ErrorAction SilentlyContinue)) { return }
    $file = Join-Path $dir 'achievements.txt'
    try {
        if ((Test-Path -LiteralPath $file) -and (Select-String -LiteralPath $file -Pattern '^\s*142\s*=\s*100' -Quiet)) { return }
        [void][IO.Directory]::CreateDirectory($dir)
        [IO.File]::AppendAllText($file, "142 = 100 $([DateTime]::UtcNow.ToString('yyyy-MM-ddTHH:mm:ssZ'))`r`n")
        Show-Achievements
    } catch {}
}
function Show-Achievements {
    $ui.PanAchievements.Children.Clear()
    $dir = Get-AchievementFolder
    $kept = Read-AchievementLines $(if ($dir) { Join-Path $dir 'achievements.txt' }) '^\s*(\d+)\s*=\s*(\d+)\s*(\S*)'
    $names = Read-AchievementLines (Join-Path $achievementArt 'names.txt') '^\s*(\d+)\s*=\s*([^|]+?)\s*(?:\|\s*([^|]*?)\s*(?:\|\s*(.*?)\s*)?)?$'
    # How far each is ("count <id> = n of goal" in the same file); one of the game's without steps says a percentage.
    $counts = @{}
    if ($dir -and (Test-Path -LiteralPath (Join-Path $dir 'achievements.txt'))) {
        foreach ($l in Get-Content -LiteralPath (Join-Path $dir 'achievements.txt')) { if ($l -match '^\s*count\s+(\d+)\s*=\s*(\d+) of (\d+)') { $counts[[int64]$Matches[1]] = @([int64]$Matches[2], [int64]$Matches[3]) } }
    }
    $ids = New-Object Collections.Generic.SortedSet[int64]
    foreach ($k in $kept.Keys) { [void]$ids.Add($k) }
    foreach ($k in $names.Keys) { [void]$ids.Add($k) }
    $all = foreach ($id in $ids) {
        $p = if ($kept.ContainsKey($id)) { [int]$kept[$id][2] } else { 0 }
        $n = $names[$id]; $how = if ($n) { $n[4] } else { '' }
        $a = @{ id = $id; earned = $p -ge 100; hidden = $n -and -not $how -and $p -lt 100; right = ''; ours = $id -gt 100 }
        $a.name = if ($a.hidden) { 'Hidden' } elseif ($n) { $n[2] } else { "Number $id" }
        $a.line = if ($a.hidden) { 'It shows once you earn it.' } elseif (-not $a.earned) { $how } elseif ($n) { $n[3] } else { '' }
        if ($a.earned) { if ($kept[$id][3] -match '^(\d{4}-\d{2}-\d{2})') { $a.right = $Matches[1] } }
        elseif (($c = $counts[[int64]$id]) -and $c[1] -gt 0) { $a.part = [Math]::Min($c[0] / $c[1], 1); $a.right = '{0:N0} of {1:N0}' -f $c[0], $c[1] }
        elseif ($p -and -not $a.ours) { $a.part = $p / 100; $a.right = "$p%" }
        $a
    }
    $all = @($all)
    # The one for all of the game's others counts them.
    $whole = $all | Where-Object { $_.id -eq 0 -and -not $_.earned } | Select-Object -First 1
    if ($whole) {
        $had = @($all | Where-Object { $_.earned -and -not $_.ours }).Count
        $whole.part = $had / 54; $whole.right = "$had of 54"
    }
    $ui.RowOver.Visibility = if ($kept.Count) { 'Visible' } else { 'Collapsed' }
    $said = (New-AchievementText "$(@($all | Where-Object { $_.earned }).Count) of $($all.Count) earned on this PC. Each one shows in a box in the corner of the picture as you earn it." 'Hint')
    $said.TextWrapping = 'Wrap'
    [void]$ui.PanAchievements.Children.Add($said)
    $groups = @(
        @{ head = 'Earned'; of = @($all | Where-Object { $_.earned }) },
        @{ head = 'VIcious Cycle'; of = @($all | Where-Object { $_.ours -and -not $_.earned }) },
        @{ head = 'The game'; of = @($all | Where-Object { -not $_.ours -and -not $_.earned -and -not $_.hidden }) },
        @{ head = 'Hidden'; of = @($all | Where-Object { $_.hidden }) })
    foreach ($g in $groups) {
        if (-not $g.of.Count) { continue }
        [void]$ui.PanAchievements.Children.Add((New-AchievementText $g.head 'Heading'))
        foreach ($a in $g.of) { Add-Achievement $a }
    }
}
$ui.BtnOver.Add_Click({ Reset-Achievements })
# The list is read again each time its tab is opened (a tab has no event of its own: the tab control's).
$ui.Tabs.Add_SelectionChanged({ param($src, $e) if ($e.OriginalSource -eq $ui.Tabs -and $ui.Tabs.SelectedItem -eq $ui.TabAch) { Show-Achievements } })
# What each of the launcher's own options does, in its "?" tooltip (a switch: its own tooltip).
$help = @{
    QPreset   = @'
Sets every graphics quality setting at once.
Lowest: every setting at its minimum.
Low: half the draw distance, and lighter textures, lighting, shadows and effects.
Medium: console textures and surfaces, with a shorter draw distance and lighter shadows, bounced light, fog, water and mirrors.
Lowest, Low and Medium are below the console's picture (non-parity).
High: matches the console, with slightly clearer reflections.
Higher (experimental): about halfway between High and Ultra.
Ultra (experimental): every setting at its maximum. For a strong card; Advanced says what to take down first on a smaller one.
Each one also picks its level on the Ray tracing tab: Off up to Medium, Low for High, Medium for Higher, High for Ultra.
Resolution and DLSS stay as you set them. Turn on Advanced, next to Tools, to change any setting on top of the preset.
'@
    QRes      = 'The size of the final picture on your screen. With DLSS on, the game renders smaller and DLSS builds the picture up to this size.'
    QCap      = 'The most frames shown each second, evenly spaced. Frames made by frame generation count too.'
    QVsync    = 'Shows each new frame only when your screen refreshes, which stops tearing. With the frame rate limit on Unlimited it no longer holds the frame rate back; with frame generation on as well, frames are shown at once and can tear.'
    ChkLogo   = 'Skips the opening logo movie and goes straight into the game.'
    ChkNoAch  = 'No achievement is counted or shown while you play. The ones you have stay. A benchmark run never counts any.'
    QUp       = 'Native upscaler: the game renders at two thirds of your resolution on each side and its own upscaler builds the picture up, as on the console (default). No upscaler: the game renders at your full resolution and nothing is upscaled; that is 2.25 times the pixels, so it costs a lot of fps. DLSS: NVIDIA''s AI upscaler; the game renders smaller and DLSS rebuilds a sharp, smooth picture at your resolution.'
    QMode     = 'How big the game renders before DLSS builds the picture up to your resolution. DLAA 100%, Ultra Quality 77%, Quality 67%, Balanced 58%, Performance 50%, Ultra Performance 33%.'
    QFgCam    = 'Tells frame generation how the camera moved. Off: it goes only by how each pixel moved. Only used with frame generation on.'
    QReflex   = 'Cuts the delay between your input and the screen. On + Boost also keeps the graphics card''s speed up for a little less delay. Frame generation needs it.'
    QRt       = @'
How far ray tracing goes.
Off: no ray-traced shadows on moving things. The light in rooms and streets still uses rays.
Low: exactly what the console uses.
Medium: finer ray-traced sun and lamp shadows, distant lights cast them too, and rays see more of the world.
High: the finest of each. The slowest, and it takes the most graphics memory.
Picking a Quality sets this again.
'@
    QShaders  = 'Runs this project''s own shaders in place of the game''s, written for PC graphics cards. Work in progress: not finished, and not ready to be compared with the game''s own shaders yet. Off: the game''s own shaders, all of them. Applies at the next start.'
    QDof      = 'Blurs the background in cutscenes, while aiming and in the distance.'
    QAo       = 'Darkens corners and places where surfaces meet, like under cars. Screen-space works from the picture on screen. Ray-traced traces real rays and needs ray tracing on. Applies at the next start.'
    QPanel    = 'Shows the stats panel in the top left corner at the start; F1 shows and hides it in game. Full shows: 1% low and 0.1% low, the fps of the slowest frames of the last minute (the closer to your fps, the smoother). Longest, the worst single frame of that minute. Median, the usual frame. Limit, what holds the fps back right now: your fps cap, the graphics card or the CPU. RAM, what the game takes of all your PC has. VRAM, what is in use of what Windows allows, and what fills it. Position shows where the camera is, which way it looks and the time scale: put it in a picture of a bug.'
    QVram     = 'The most graphics card memory the game can use. Past it, the game drops textures it isn''t using. Windows'' figure: what Windows gives the game. No cap: the whole card less 256 MB. What other programs hold of the card comes off the figure when it is short.'
    QRead     = 'Loads what you played last time into RAM at the start, so going back there reads from RAM and not your drive. The number is the most RAM it fills. Windows takes it back whenever it is needed. No cap: up to all your RAM.'
    ChkPanelWin = 'Shows the performance overlay in a small window next to the game, not over its picture. Drag it anywhere, also onto a second monitor; it stays where you leave it. F2 frees the mouse in game.'
    ChkCrash  = 'Records what the graphics card was doing, so the log can say what caused a crash.'
    ChkKeyboard = 'Lets you play with keyboard and mouse alongside a controller. Applies at the next start.'
    QModel    = 'Which DLSS model rebuilds the picture. K: the lighter one. M: newer, made for Performance mode. L: newer, made for Ultra Performance mode. E: the older kind, the least work for the card, softer in motion. Only used with DLSS on.'
    QDlss5    = 'NVIDIA''s neural rendering. It reworks light, surfaces and skin on the picture DLSS made. Needs DLSS on, an RTX 50 card and your own nvngx_dlssnr.dll in build\release\dlss5. Applies at the next start.'
    QCustom   = @'
Adds more options to these tabs: Graphics, Ray tracing.
Opens two more tabs: Effects, Advanced.
The options start from the Quality and Ray tracing you picked. Off: those two play as they are.
'@
    QLayout   = 'The button layout the game itself is set to, in its Settings > Controls. If keys do the wrong thing, pick the other one; your keys move with it. Follow the game: read from the game''s own setting while it runs; the key pictures follow at the next start.'
    QLook     = 'How fast the mouse turns the camera, as a share of the game''s own speed.'
}
$helpMeta = @{
    QPreset = 'High'; QRes = '1920x1080'; QCap = 'Unlimited'; QVsync = 'Off'; ChkLogo = 'On'; ChkNoAch = 'Off'; QUp = 'Off'; QMode = 'Quality'
    QModel = 'K'; QFgCam = 'On'; QReflex = 'On'; QDlss5 = 'Off'; QRt = 'Low (console)'; QShaders = 'Off'; QDof = 'On'; QAo = 'Screen-space'; QPanel = 'Off'
    QVram = [string](@($ui.CmbVram.Items | Where-Object { $_.Tag -eq $vramDefault })[0].Content); ChkPanelWin = 'Off'; ChkCrash = 'Off'; ChkKeyboard = 'On'; QCustom = 'Off'; QLook = '100%'; QLayout = 'Standard'
    QRead = [string](@($ui.CmbRead.Items | Where-Object { $_.Tag -eq $readDefault })[0].Content)
}
$helpApart = @{ QUp = 'DLSS'; QDlss5 = 'on'; QRt = 'Off'; QShaders = 'on'; QDof = 'Off' }
foreach ($k in $help.Keys) { $ui[$k].ToolTip = New-Tip $help[$k] $(if ($helpMeta[$k]) { "Default: $($helpMeta[$k])$(if ($helpApart[$k]) { " ($($helpApart[$k]): non-parity)" })" }) }
# ------------------------------------------------------------------ keyboard and mouse (bindings.ini)
# The Controls tab: options.ini's keyboard switch, and the keys and mouse settings of bindings.ini, which
# the game reads when it starts (launch.ps1 points it at the file). Each change rewrites the file.
$bindFile = Join-Path $here 'bindings.ini'
# The controls a key can press, in the tab's order: the file's name and what it does in the game, on foot by
# the button layout the game is set to (the layouts' keys: picks.ps1). A row without a name is a heading.
$footRows = @{
    standard = @(@('A', 'Jump (A)'), @('B', 'Crouch (B)'), @('X', 'Reload (X)'), @('Melee', 'Melee', 'Hits and never reloads. The Reload key then only reloads and never hits. On a pad both stay on the one button.', 'Default: Q'))
    classic  = @(@('X', 'Jump (X)'), @('LS', 'Crouch (LS)'), @('B', 'Reload (B)'), @('Melee', 'Melee', 'Hits and never reloads. The Reload key then only reloads and never hits. On a pad both stay on the one button.', 'Default: Q'))
}
$controlRowsOf = @{}
foreach ($l in 'standard', 'classic') {
    $controlRowsOf[$l] = @(@('', 'On foot'), @('MoveUp', 'Move forward'), @('MoveDown', 'Move back'), @('MoveLeft', 'Move left'),
        @('MoveRight', 'Move right'), @('Sprint', 'Sprint')) + $footRows[$l] + @(
        @('LT', 'Aim (LT)'), @('RT', 'Shoot, punch (RT)'), @('RB', 'Cover (RB)'),
        @('LB', 'Weapon wheel (LB)'), @('SlowMo', 'Slow motion (both sticks)'), @('DpadRight', 'Interact, talk (d-pad right)'),
        @('Y', 'Get in or out, swap weapon (Y)'), @('RS', 'Look behind (RS)'), @('DpadLeft', 'Switch shoulder (d-pad left)'),
        @('DpadUp', 'Phone (d-pad up)'), @('DpadDown', 'Map size, drop weapon, camera (d-pad down)'), @('View', 'Map (View)'),
        @('Menu', 'Pause (Menu)'), @('LookLeft', 'Look left'), @('LookRight', 'Look right'), @('LookUp', 'Look up'), @('LookDown', 'Look down'),
        @('', 'Facing someone (aim held)'), @('Friendly', 'Friendly: greet, defuse (A)'), @('Hostile', 'Hostile: taunt (X)'),
        @('', 'Phone'), @('PhoneOk', 'OK (A)'), @('PhoneBack', 'Back, put it away (B)'), @('PhoneUp', 'Up'), @('PhoneDown', 'Down'),
        @('', 'Driving'), @('Gas', 'Gas (RT)', 'Full gas. Turn the mouse wheel down while you hold it for less and up for more. Let go and the next press is full gas again. How much a notch changes is set above, under Gas and brake by the mouse wheel.', 'Default: W'),
        @('Brake', 'Brake, reverse (LT)', 'Full brake, and reverse once you stand. Turn the mouse wheel down while you hold it for less and up for more. Let go and the next press is full again.', 'Default: S'), @('SteerLeft', 'Steer left'), @('SteerRight', 'Steer right'),
        @('Handbrake', 'Handbrake (A)'), @('Horn', 'Horn (LS)'), @('Headlights', 'Headlights, duck (B)'), @('CarOption', 'Headlights, roof (d-pad right)'),
        @('Radio', 'Radio (d-pad left)'), @('CarAim', 'Aim (LB)'), @('CarShoot', 'Shoot (RB)'),
        @('', 'Menus'), @('MenuOk', 'OK (A)'), @('MenuBack', 'Back (B)'), @('PageLeft', 'Page left (LB)'), @('PageRight', 'Page right (RB)'),
        @('MenuUp', 'Up'), @('MenuDown', 'Down'), @('MenuLeft', 'Left'), @('MenuRight', 'Right'),
        @('', 'Flying (empty: as on foot)'), @('RollLeft', 'Roll left'), @('RollRight', 'Roll right'), @('YawLeft', 'Turn left (LB)'), @('YawRight', 'Turn right (RB)'),
        @('', 'Extra (empty: not used)'), @('Walk', 'Walk while held'), @('HalfLT', 'Half press of LT'), @('HalfRT', 'Half press of RT'),
        @('LookSlower', 'Mouse slower'), @('LookFaster', 'Mouse faster'),
        @('Screenshot', 'Screenshot (into the screenshots folder)'), @('FirstPerson', 'First person (F5 does it too)'),
        @('SeatUp', 'Seat up (with Seat view by vehicle on)'), @('SeatDown', 'Seat down'), @('SeatForward', 'Seat forward'), @('SeatBack', 'Seat back'),
        @('', 'Actions of their own (empty: not used)'), @('NextWeapon', 'Next weapon'), @('LastWeapon', 'Last weapon'),
        @('LightsOnly', 'Headlights, never duck'), @('CarAimOnly', 'Aim in a car or boat'), @('QuickThrow', 'Throw, set off explosives'),
        @('Shoulder', 'Other shoulder'), @('Dive', 'Dive'))
}
$controlRowsOf.auto = $controlRowsOf.standard
$controlRows = $controlRowsOf.standard
# The game's mouse look: 0.0015 radians a count at 100%.
$lookBase = 0.0015
$binds = @{ layout = ''; keys = @{}; set = [ordered]@{}; other = @(); slots = New-Object Collections.Generic.List[object] }
$capture = @{ slot = $null; timer = $null; swallowUp = $false }

# A virtual key as the file names it.
$keyFileNames = @{ 1 = 'Mouse1'; 2 = 'Mouse2'; 4 = 'Mouse3'; 5 = 'Mouse4'; 6 = 'Mouse5'; 14 = 'WheelUp'; 15 = 'WheelDown'; 8 = 'Backspace'
    9 = 'Tab'; 13 = 'Enter'; 16 = 'Shift'; 17 = 'Ctrl'; 18 = 'Alt'; 27 = 'Esc'; 32 = 'Space'; 37 = 'Left'; 38 = 'Up'; 39 = 'Right'; 40 = 'Down' }
function Get-KeyFileName([int]$vk) {
    if (($vk -ge 0x30 -and $vk -le 0x39) -or ($vk -ge 0x41 -and $vk -le 0x5A)) { return [string][char]$vk }
    if ($keyFileNames.ContainsKey($vk)) { return $keyFileNames[$vk] }
    '0x{0:X2}' -f $vk
}
# A file's key name as shown: short in its box, in full in its tip.
$keyShort = @{ Mouse1 = 'L click'; Mouse2 = 'R click'; Mouse3 = 'M click'; Mouse4 = 'Mouse 4'; Mouse5 = 'Mouse 5'; Backspace = 'Bksp'
    WheelUp = "Wheel $([char]0x2191)"; WheelDown = "Wheel $([char]0x2193)"; Left = [string][char]0x2190; Up = [string][char]0x2191
    Right = [string][char]0x2192; Down = [string][char]0x2193 }
$keyLong = @{ Mouse1 = 'Left mouse button'; Mouse2 = 'Right mouse button'; Mouse3 = 'Middle mouse button (wheel click)'; Mouse4 = 'Mouse button 4'
    Mouse5 = 'Mouse button 5'; WheelUp = 'Mouse wheel up'; WheelDown = 'Mouse wheel down'; Left = 'Left arrow'; Up = 'Up arrow'
    Right = 'Right arrow'; Down = 'Down arrow' }
$keyOem = @{ OemTilde = '`'; Oem3 = '`'; OemMinus = '-'; OemPlus = '='; OemOpenBrackets = '['; Oem4 = '['; OemCloseBrackets = ']'; Oem6 = ']'
    OemPipe = '\'; Oem5 = '\'; OemSemicolon = ';'; Oem1 = ';'; OemQuotes = "'"; Oem7 = "'"; OemComma = ','; OemPeriod = '.'; OemQuestion = '/'
    Oem2 = '/'; OemBackslash = '\'; Oem102 = '\'; Capital = 'Caps Lock'; CapsLock = 'Caps Lock'; Insert = 'Insert'; Delete = 'Delete'
    PageUp = 'Page Up'; Prior = 'Page Up'; Next = 'Page Down'; PageDown = 'Page Down'; LWin = 'Windows'; RWin = 'Windows'; Apps = 'Menu key' }
function Get-KeyText([string]$name, [bool]$long) {
    if ($name -match '^0x([0-9A-Fa-f]{1,2})$') {
        $s = [string][Windows.Input.KeyInterop]::KeyFromVirtualKey([Convert]::ToInt32($Matches[1], 16))
        if ($keyOem.ContainsKey($s)) { return $keyOem[$s] }
        if ($s -match '^NumPad(\d)$') { return "Num $($Matches[1])" }
        if ($s -eq 'None') { return $name }
        return $s
    }
    if ($long -and $keyLong.ContainsKey($name)) { return $keyLong[$name] }
    if (-not $long -and $keyShort.ContainsKey($name)) { return $keyShort[$name] }
    $name
}
# The keys bound to control `$out` (none: an empty list).
function Get-Keys([string]$out) { @($binds.keys[$out] | Where-Object { $_ }) }

# The tab's rows for a button layout, made anew when it changed.
function Set-ControlRows([string]$layout) {
    if ($binds.layout -eq $layout) { return }
    $binds.layout = $layout
    $script:controlRows = $controlRowsOf[$layout]
    $binds.slots.Clear()
}
# A layout's own keys and settings in place of what was there.
function Set-LayoutKeys([string]$layout) {
    $binds.keys = @{}
    foreach ($o in $bindLayouts[$layout].Keys) { $binds.keys[$o] = @($bindLayouts[$layout][$o] -split ',\s*') }
    $binds.set = [ordered]@{ Layout = $layout; SprintMode = $bindSprint[$layout] }
    foreach ($s in $bindSettings.Keys) { $binds.set[$s] = $bindSettings[$s] }
}
# The player's own keys taken to the other layout: each action keeps its keys and presses that layout's button.
function Convert-Layout([string]$layout) {
    if ($binds.layout -eq $layout) { return }
    $a = @(Get-Keys 'A'); $b = @(Get-Keys 'B'); $x = @(Get-Keys 'X'); $ls = @(Get-Keys 'LS')
    if ($layout -eq 'classic') { $binds.keys['X'] = $a; $binds.keys['LS'] = $b; $binds.keys['B'] = $x; $binds.keys['A'] = @() }
    elseif ($binds.layout -eq 'classic') { $binds.keys['A'] = $x; $binds.keys['B'] = $ls; $binds.keys['X'] = $b; $binds.keys['LS'] = @() }
    $binds.set['Layout'] = $layout
    $binds.set['SprintMode'] = $bindSprint[$layout]
    Set-ControlRows $layout
    if (Write-Bindings) { Load-Controls }
}
# bindings.ini read: the keys by control, the settings, and lines this tab does not show (kept as they are).
function Read-Bindings {
    $binds.keys = @{}
    $binds.set = [ordered]@{}
    $binds.other = @()
    Update-BindFile $bindFile
    $layout = if (Test-Path -LiteralPath $bindFile) { Get-Content -LiteralPath $bindFile | Where-Object { $_ -match '^\s*Layout\s*=\s*(\w+)' } | ForEach-Object { $Matches[1].ToLowerInvariant() } | Select-Object -First 1 } else { 'standard' }
    Set-ControlRows $(if ($layout -in 'standard', 'auto') { $layout } else { 'classic' })
    if (Test-Path -LiteralPath $bindFile) {
        foreach ($ln in Get-Content -LiteralPath $bindFile) {
            $t = ($ln -replace '#.*$', '').Trim()
            if (-not $t) { continue }
            if ($t -notmatch '^([^=]+?)\s*=\s*(.*)$') { $binds.other += $ln; continue }
            $k = $Matches[1]
            $v = $Matches[2].Trim()
            $row = $controlRows | Where-Object { $_[0] -eq $k } | Select-Object -First 1
            if ($row) {
                $binds.keys[$row[0]] = @(Get-Keys $row[0]) + @($v -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ -and $_ -ne 'none' })
                continue
            }
            $s = $bindSettingNames | Where-Object { $_ -eq $k } | Select-Object -First 1
            if ($s) { $binds.set[$s] = $v } else { $binds.other += $ln }
        }
    } else {
        Set-LayoutKeys 'standard'
    }
}
function Write-Bindings {
    $lines = @($bindHead)
    foreach ($r in $controlRows) {
        $k = @(Get-Keys $r[0])
        if ($k.Count) { $lines += "$($r[0]) = $($k -join ', ')" } elseif ($bindPlaces.Contains($r[0])) { $lines += "$($r[0]) = none" }
    }
    foreach ($s in $binds.set.Keys) { $lines += "$s = $($binds.set[$s])" }
    $lines += $binds.other
    try { Save-Lines $bindFile $lines; Show-KeysBack; $true }
    catch { $ui.TxtStatus.Text = 'Controls not saved: bindings.ini could not be written.'; $false }
}

# A row of three key boxes per control.
function Add-KeyRows {
    $ui.PanKeys.Children.Clear()
    $binds.slots.Clear()
    $place = ''
    foreach ($r in $controlRows) {
        if (-not $r[0]) {
            $place = $r[1]
            $h = New-Object Windows.Controls.TextBlock
            $h.Style = $win.FindResource('Heading')
            $h.Text = $place
            [void]$ui.PanKeys.Children.Add($h)
            continue
        }
        $row = New-Object Windows.Controls.DockPanel
        $row.Style = $win.FindResource('Row')
        $right = New-Object Windows.Controls.StackPanel
        $right.Orientation = 'Horizontal'
        [Windows.Controls.DockPanel]::SetDock($right, 'Right')
        for ($i = 0; $i -lt 3; $i++) {
            $b = New-Object Windows.Controls.Button
            $b.Style = $win.FindResource('KeySlot')
            $b.Tag = @{ out = $r[0]; i = $i; label = $r[1]; place = $place }
            $b.Add_Click({ param($s) Start-Capture $s })
            $b.Add_MouseRightButtonUp({ param($s, $e) $e.Handled = $true; Clear-Key $s })
            [void]$right.Children.Add($b)
            $binds.slots.Add($b)
        }
        [void]$row.Children.Add($right)
        $lbl = New-Object Windows.Controls.TextBlock
        $lbl.Style = $win.FindResource('Label')
        $lbl.FontSize = 13
        $lbl.TextWrapping = 'Wrap'
        $lbl.Text = $r[1]
        if ($r.Count -gt 2) {
            # The control's own ?: what it does.
            $left = New-Object Windows.Controls.StackPanel
            $left.Orientation = 'Horizontal'
            $q = New-Object Windows.Controls.Border
            $q.Style = $win.FindResource('Q')
            $qm = New-Object Windows.Controls.TextBlock
            $qm.Text = '?'
            $qm.Style = $win.FindResource('QMark')
            $q.Child = $qm
            $q.ToolTip = New-Tip $r[2] $r[3]
            [void]$left.Children.Add($lbl)
            [void]$left.Children.Add($q)
            [void]$row.Children.Add($left)
        } else { [void]$row.Children.Add($lbl) }
        [void]$ui.PanKeys.Children.Add($row)
    }
}
# Each box: its key, "Press a key" while it waits for one, the next free box a faint +, the rest empty.
function Show-Keys {
    foreach ($b in $binds.slots) {
        $t = $b.Tag
        $k = @(Get-Keys $t.out)
        $tb = New-Object Windows.Controls.TextBlock
        $tb.TextTrimming = 'CharacterEllipsis'
        $b.ToolTip = $null
        $b.Opacity = 1.0
        if ($capture.slot -eq $b) {
            $tb.Text = 'Press...'
            $b.BorderBrush = Get-Brush '#FF2E97'
        } elseif ($t.i -lt $k.Count) {
            $tb.Text = Get-KeyText $k[$t.i] $false
            $b.ToolTip = Get-KeyText $k[$t.i] $true
            $b.BorderBrush = Get-Brush '#559D4EDD'
        } else {
            $tb.Text = if ($t.i -eq $k.Count) { '+' } else { '' }
            $b.BorderBrush = Get-Brush '#269D4EDD'
            $b.Opacity = 0.6
        }
        $b.Content = $tb
    }
}
function Start-Capture($b) {
    $capture.slot = $b
    if (-not $capture.timer) {
        $capture.timer = New-Object Windows.Threading.DispatcherTimer
        $capture.timer.Interval = [TimeSpan]::FromSeconds(6)
        $capture.timer.Add_Tick({ End-Capture '' })
    }
    $capture.timer.Stop()
    $capture.timer.Start()
    $ui.TxtStatus.Text = "$($b.Tag.label): press a key, a mouse button or the wheel."
    Show-Keys
}
function End-Capture([string]$name) {
    $b = $capture.slot
    $capture.slot = $null
    if ($capture.timer) { $capture.timer.Stop() }
    if ($b -and $name) { Set-Key $b $name } elseif ($b) { $ui.TxtStatus.Text = "$($b.Tag.label): unchanged." }
    Show-Keys
}
# Key `$name` into box `$b` (past the last key: after it); a key once per control.
function Set-Key($b, [string]$name) {
    $t = $b.Tag
    $k = @(Get-Keys $t.out)
    $new = New-Object Collections.Generic.List[string]
    for ($j = 0; $j -lt [Math]::Max($k.Count, $t.i + 1); $j++) {
        $v = if ($j -eq $t.i) { $name } elseif ($j -lt $k.Count) { $k[$j] } else { '' }
        if ($v -and -not ($new -contains $v)) { $new.Add($v) }
    }
    $binds.keys[$t.out] = @($new)
    if (-not (Write-Bindings)) { return }
    $place = ''
    $also = @(foreach ($r in $controlRows) {
        if (-not $r[0]) { $place = $r[1] } elseif ($place -eq $t.place -and $r[0] -ne $t.out -and ((Get-Keys $r[0]) -contains $name)) { $r[1] }
    })
    $ui.TxtStatus.Text = "$($t.label): $(Get-KeyText $name $true)." + $(if ($also) { " Also on: $($also -join ', ')." } else { '' })
}
function Clear-Key($b) {
    if ($capture.slot) { return }
    $t = $b.Tag
    $k = @(Get-Keys $t.out)
    if ($t.i -ge $k.Count) { return }
    $k = @(for ($j = 0; $j -lt $k.Count; $j++) { if ($j -ne $t.i) { $k[$j] } })
    $ui.TxtStatus.Text = "$($t.label): $(if ($k.Count) { ($k | ForEach-Object { Get-KeyText $_ $true }) -join ', ' } else { 'no key' })."
    $binds.keys[$t.out] = $k
    [void](Write-Bindings)
    Show-Keys
}
# While a box waits: the next key (Alt and the left or right Shift, Ctrl and Alt as one), mouse button
# or wheel notch is its key, and does nothing else in the launcher. F1 to F5 are the game's own.
$win.Add_PreviewKeyDown({
    param($s, $e)
    if (-not $capture.slot) { return }
    $e.Handled = $true
    $key = if ($e.Key -eq [Windows.Input.Key]::System) { $e.SystemKey } else { $e.Key }
    $vk = [Windows.Input.KeyInterop]::VirtualKeyFromKey($key)
    if ($vk -in 160, 161) { $vk = 16 } elseif ($vk -in 162, 163) { $vk = 17 } elseif ($vk -in 164, 165) { $vk = 18 }
    if ($vk -ge 112 -and $vk -le 116) { $ui.TxtStatus.Text = 'F1 to F5 are the game''s own keys (the panel, the pointer, the achievements, the free camera and first person).'; return }
    if ($vk -le 0 -or $vk -ge 255) { return }
    End-Capture (Get-KeyFileName $vk)
})
$win.Add_PreviewMouseDown({
    param($s, $e)
    if (-not $capture.slot) { return }
    $e.Handled = $true
    $vk = switch ([string]$e.ChangedButton) { 'Left' { 1 } 'Right' { 2 } 'Middle' { 4 } 'XButton1' { 5 } 'XButton2' { 6 } default { 0 } }
    if ($vk) { $capture.swallowUp = $true; End-Capture (Get-KeyFileName $vk) }
})
$win.Add_PreviewMouseUp({ param($s, $e) if ($capture.swallowUp) { $capture.swallowUp = $false; $e.Handled = $true } })
$win.Add_PreviewMouseWheel({
    param($s, $e)
    if (-not $capture.slot) { return }
    $e.Handled = $true
    End-Capture $(if ($e.Delta -gt 0) { 'WheelUp' } else { 'WheelDown' })
})

# The tab's switches and picks from options.ini and bindings.ini.
# The keys of the last run that ended well (kept by launch.ps1): offered while they differ from the ones now.
function Show-KeysBack {
    $good = "$bindFile.good"
    $other = $false
    try { $other = [IO.File]::Exists($good) -and [IO.File]::Exists($bindFile) -and [IO.File]::ReadAllText($good).Trim() -ne [IO.File]::ReadAllText($bindFile).Trim() } catch {}
    $ui.BtnKeysBack.Visibility = if ($other) { 'Visible' } else { 'Collapsed' }
}
$ui.BtnKeysBack.Add_Click({
    try { Save-Text $bindFile ([IO.File]::ReadAllText("$bindFile.good")); Load-Controls; $ui.TxtStatus.Text = 'Keys: as in the last run that ended well.' }
    catch { $ui.TxtStatus.Text = 'Controls not saved: bindings.ini could not be written.' }
})
function Load-Controls {
    $was = $state.loading
    $state.loading = $true
    Read-Bindings
    if (-not $binds.slots.Count) { Add-KeyRows }
    Show-KeysBack
    Select-Pick $ui.CmbLayout $binds.layout
    $ui.ChkKeyboard.IsChecked = ((Get-GameOption 'keyboard' 'on') -ne 'off')
    $aim = $lookBase
    if ($binds.set['AimSensitivity']) {
        $v = 0.0
        if ([double]::TryParse([string]$binds.set['AimSensitivity'], [Globalization.NumberStyles]::Float, [Globalization.CultureInfo]::InvariantCulture, [ref]$v) -and $v -gt 0) { $aim = $v }
    }
    $pct = $aim / $lookBase * 100
    Select-Pick $ui.CmbLook ($lookList | Sort-Object { [Math]::Abs([double]$_ - $pct) } | Select-Object -First 1)
    $ui.ChkInvert.IsChecked = ([string]$binds.set['InvertY']).ToLowerInvariant() -in '1', 'on', 'true', 'yes'
    foreach ($c in $mouseCombos) {
        $v = [string]$binds.set[$c.Tag.key]
        Select-Pick $c $(if ($v) { $v } else { $c.Tag.dflt })
    }
    Show-Keys
    $state.loading = $was
}
function Set-BindSetting([string]$k, $v) {
    if ($null -eq $v) { $binds.set.Remove($k) } else { $binds.set[$k] = [string]$v }
    [void](Write-Bindings)
}
function Reset-Controls {
    Set-ControlRows 'standard'
    Set-LayoutKeys 'standard'
    $binds.other = @()
    Set-GameOption 'keyboard' 'on'
    [void](Write-Bindings)
    Load-Controls
}
$ui.ChkKeyboard.Add_Click({ if (-not $state.loading) { Set-GameOption 'keyboard' $(if ($ui.ChkKeyboard.IsChecked) { 'on' } else { 'off' }) } })
$ui.CmbLayout.Add_SelectionChanged({
    if ($state.loading) { return }
    $v = Get-Pick $ui.CmbLayout
    if ($v) { Convert-Layout $v }
})
$ui.CmbLook.Add_SelectionChanged({
    if ($state.loading) { return }
    $v = Get-Pick $ui.CmbLook
    Set-BindSetting 'AimSensitivity' $(if ($v -eq '100') { $null } else { ($lookBase * [double]$v / 100).ToString('0.########', [Globalization.CultureInfo]::InvariantCulture) })
})
# The mouse and key settings of bindings.ini beside the two above: a pick each, a line in the file only when
# it is not the default.
$mouseRows = @(
    @{ key = 'AimFactor'; label = 'Mouse speed while aiming'; dflt = '0.75'; about = 'How fast the mouse turns the view with the aim held, of its normal speed.'
        values = @(@('0.5', '50%'), @('0.75', '75% (default)'), @('1', '100%'), @('1.25', '125%'), @('1.5', '150%')) }
    @{ key = 'ScopeFactor'; label = 'Mouse speed through a scope'; dflt = '0.75'; about = 'How fast the mouse turns the view through a weapon''s scope, of its normal speed there.'
        values = @(@('0.5', '50%'), @('0.75', '75% (default)'), @('1', '100%'), @('1.25', '125%'), @('1.5', '150%')) }
    @{ key = 'MouseSmoothing'; label = 'Even slow mouse turns'; dflt = '1'; about = 'Spreads a slow turn of the mouse evenly over the frames. Fast turns and stops are not touched; slow ones lag by about a frame.'
        values = @(@('0', 'Off'), @('1', 'On (default)')) }
    @{ key = 'MouseAhead'; label = 'Mouse look ahead'; dflt = '1'; about = 'While the mouse turns at an even speed the view goes half a frame further than the mouse, so a turn feels less late at 30 fps. A sudden stop swings back a little.'
        values = @(@('0', 'Off'), @('1', 'On (default)')) }
    @{ key = 'WheelZoomsScope'; label = 'Mouse wheel zooms a scope'; dflt = '0'; about = 'Through a weapon''s scope the wheel zooms in and out instead of its own keys.' }
    @{ key = 'CinemaKeys'; label = 'Cinema camera keys'; dflt = '0'; about = 'While a vehicle''s cinema camera is on, Space and the mouse buttons do what they do on foot, so they fit what the camera''s prompts say.' }
    @{ key = 'WheelStep'; label = 'Gas and brake by the mouse wheel'; dflt = '2'; about = 'How much one notch of the mouse wheel changes the gas or the brake while you hold W or S in a vehicle. W and S are full again at the next press.'
        values = @(@('1', '1% a notch'), @('2', '2% a notch (default)'), @('3', '3% a notch'), @('5', '5% a notch'), @('10', '10% a notch')) }
    @{ key = 'ThrottleBar'; label = 'Throttle bar'; dflt = '1'; about = 'A slim bar over the minimap that shows how far the mouse wheel has set the gas or the brake. It comes up while W or S is held below full and fades away after a second.'
        values = @(@('0', 'Off'), @('1', 'On (default)')) }
    @{ key = 'SmoothSteering'; label = 'Smooth keyboard steering'; dflt = '1'; about = 'The steering keys turn the wheel over three quarters of a second instead of at once, and let go faster.'
        values = @(@('0', 'Off'), @('1', 'On (default)')) }
)
$mouseCombos = New-Object Collections.ArrayList
foreach ($r in $mouseRows) {
    $row = New-Object Windows.Controls.DockPanel
    $row.Style = $win.FindResource('Row')
    $cmb = New-Object Windows.Controls.ComboBox
    $cmb.Style = $win.FindResource('Pick')
    $vals = if ($r.ContainsKey('values')) { $r['values'] } else { @(@('0', 'Off (default)'), @('1', 'On')) }
    foreach ($v in $vals) {
        $it = New-Object Windows.Controls.ComboBoxItem
        $it.Content = $v[1]
        $it.Tag = $v[0]
        [void]$cmb.Items.Add($it)
    }
    $cmb.Tag = $r
    $cmb.Add_SelectionChanged({
        param($s, $e)
        if ($state.loading) { return }
        $v = Get-Pick $s
        if ($v) { Set-BindSetting $s.Tag.key $(if ($v -eq $s.Tag.dflt) { $null } else { $v }) }
    })
    $txt = New-Object Windows.Controls.TextBlock
    $txt.Text = $r.label
    $txt.Style = $win.FindResource('Label')
    $txt.ToolTip = New-Tip $r.about
    $cmb.ToolTip = New-Tip $r.about
    [void]$row.Children.Add($cmb)
    [void]$row.Children.Add($txt)
    [void]$ui.PanMouse.Children.Add($row)
    [void]$mouseCombos.Add($cmb)
}
$ui.ChkInvert.Add_Click({ if (-not $state.loading) { Set-BindSetting 'InvertY' $(if ($ui.ChkInvert.IsChecked) { '1' } else { '0' }) } })
# ------------------------------------------------------------------ the game's settings (settings.ini)
# Every setting of the game beside the picks above: `vicious.exe settings <game>` lists them (its tab, heading,
# key, section, name, what it does, cost, memory, the value now, the default and the values), and each pick
# goes straight into the game's settings.ini beside the saves. The game reads the file when it starts.
$gameSettings = @{ file = $null; rows = New-Object Collections.Generic.List[object]; combos = New-Object Collections.Generic.List[object]
    buttons = @{}; tries = 0 }
$settingPanels = @{ display = 'PanDisplay'; dlss = 'PanDlss'; graphics = 'PanGraphics'; raytracing = 'PanRaytracing'
    effects = 'PanEffects'; performance = 'PanPerformance'; advanced = 'PanAdvanced'; controls = 'PanControls' }
# The rows show the console in use's own values as their defaults (a build from before the switch
# takes no console: then the last run's).
function Get-SettingsList([bool]$console = $true) {
    $exe = Join-Path $root "build\$(Get-BuildName (Get-Pick $ui.CmbBuild))\vicious.exe"
    $g = Get-GameDir
    if (-not $g -or -not (Test-Path -LiteralPath $exe)) { return $null }
    $psi = New-Object Diagnostics.ProcessStartInfo
    $psi.FileName = $exe
    $psi.Arguments = 'settings "' + (Join-Path $g 'game_scarlett_master.exe') + '"'
    if ($console) { $psi.Arguments += $(if ($state.console -eq 'Series S') { ' --console series-s' } else { ' --console series-x' }) }
    $psi.WorkingDirectory = Split-Path -Parent $exe
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.StandardOutputEncoding = New-Object Text.UTF8Encoding $false
    # The same switches a launch has: none from the shell, extra-env.txt's (its folders among them).
    foreach ($k in @($psi.EnvironmentVariables.Keys)) { if ($k -like 'VICIOUS_*') { $psi.EnvironmentVariables.Remove($k) } }
    $extra = Join-Path $here 'extra-env.txt'
    if (Test-Path -LiteralPath $extra) {
        foreach ($l in Get-Content -LiteralPath $extra) {
            if ($l -match '^\s*(VICIOUS_\w+)\s*=\s*(.*?)\s*$') { $psi.EnvironmentVariables[$Matches[1]] = [Environment]::ExpandEnvironmentVariables($Matches[2]) }
        }
    }
    try {
        $p = [Diagnostics.Process]::Start($psi)
        $o = $p.StandardOutput.ReadToEndAsync()
        $null = $p.StandardError.ReadToEndAsync()
        if (-not $p.WaitForExit(15000)) { try { $p.Kill() } catch { }; return $null }
        if ($p.ExitCode -ne 0) { if ($console) { return Get-SettingsList $false }; return $null }
        $o.Result
    } catch { $null }
}
# `key = value` in place of the key's line; a key the file lacks goes after its section's last setting (the
# section added at the end when the file has none). Comments and the rest stay; UTF-8 with no byte-order mark.
# `$pairs`: key -> @(value, section), all written at once.
# Settings the game no longer has: left out of what is kept for an Xbox, and their lines dropped at a write.
$goneSettings = @('frame_cap_counts', 'menu_font')
function Set-GameSettings($pairs) {
    $path = $gameSettings.file
    if (-not $path) { return $false }
    $lines = New-Object Collections.Generic.List[string]
    if (Test-Path -LiteralPath $path) { foreach ($l in ([IO.File]::ReadAllText($path) -split "`r?`n")) { $lines.Add($l) } }
    while ($lines.Count -and $lines[$lines.Count - 1] -eq '') { $lines.RemoveAt($lines.Count - 1) }
    for ($i = $lines.Count - 1; $i -ge 0; $i--) { if ($lines[$i] -match '^\s*(\w+)\s*=' -and $Matches[1] -in $goneSettings) { $lines.RemoveAt($i) } }
    foreach ($key in @($pairs.Keys)) {
        if ($key -in $goneSettings) { continue }
        $value = $pairs[$key][0]
        $section = $pairs[$key][1]
        $fresh = "$key = $value"
        $keyAt = "^\s*$([Regex]::Escape($key))\s*="
        $at = -1
        for ($i = $lines.Count - 1; $i -ge 0; $i--) { if ($lines[$i] -match $keyAt) { $at = $i; break } }
        if ($at -ge 0) { $lines[$at] = $fresh; continue }
        $head = -1
        for ($i = 0; $i -lt $lines.Count; $i++) { if ($lines[$i].Trim() -eq "[$section]") { $head = $i; break } }
        if ($head -lt 0) { $lines.Add(''); $lines.Add("[$section]"); $lines.Add($fresh); continue }
        $end = $lines.Count
        for ($i = $head + 1; $i -lt $lines.Count; $i++) { if ($lines[$i].Trim().StartsWith('[')) { $end = $i; break } }
        $after = $head
        for ($i = $end - 1; $i -gt $head; $i--) { if ($lines[$i] -match '^\s*[^;#\[\s][^=]*=') { $after = $i; break } }
        $lines.Insert($after + 1, $fresh)
    }
    try {
        Save-Text $path (($lines -join "`n") + "`n") (New-Object Text.UTF8Encoding $false)
        $true
    } catch { $false }
}
function Set-GameSetting([string]$key, [string]$value, [string]$section) { Set-GameSettings @{ $key = @($value, $section) } }
# Whether a preset holds the setting of row `$r`, and the value preset `$preset` gives it (the
# setting's default where the preset names none; a value the row lacks reads as its default).
# The rows a preset sets and locks: the ones the game's list gives preset values.
function Test-PresetRow($r) { $null -ne $r.presets -and $r.presets.Count -gt 0 }
# Texture streaming quality is the player's to pick at any time: it follows the preset until it was picked.
$ownRow = 'texture_streaming_quality'
function Get-PresetValue([string]$preset, $r, [switch]$plain) {
    if ($r.key -eq $ownRow -and -not $plain) { $own = Get-LauncherSetting $ownRow; if ($own -and $own -ne 'preset') { return $own } }
    # The Ray tracing tab's rows follow its level, not the quality (Off: the quality's, its shadows held off).
    if ($r.tab -eq 'raytracing') { $of = $rtPresets[(Get-Pick $ui.CmbRt)]; if ($of) { $preset = $of } }
    if ($r.presets -and $r.presets.ContainsKey($preset)) { $r.presets[$preset] } else { $r.dflt }
}
# A row only Custom shows: the presets' own, and the rest of the Graphics, Ray tracing, Effects and
# Advanced tabs (the frame generator is no picture setting). A preset gives the ones it has no value
# for their default, so none of Custom's values stays on out of sight.
function Test-CustomRow($r) {
    (Test-PresetRow $r) -or ($r.tab -in 'graphics', 'raytracing', 'effects', 'advanced' -and $r.key -ne 'frame_generator')
}
# The same for the launcher's ambient occlusion pick on the Graphics tab. True when it changed.
function Reset-CustomPicks {
    $changed = $false
    $was = $state.loading
    $state.loading = $true
    if ((Get-Pick $ui.CmbAo) -ne 'game') { Select-Pick $ui.CmbAo 'game'; $changed = $true }
    $state.loading = $was
    $changed
}
# A preset's values put in its rows and settings.ini (one write) and the rows locked; Custom unlocks
# them as they are.
function Set-PresetRows([string]$preset) {
    $write = [ordered]@{}
    $was = $state.loading
    $state.loading = $true
    foreach ($c in $gameSettings.combos) {
        $r = $c.Tag
        if (-not (Test-CustomRow $r)) { continue }
        $v = Get-PresetValue $preset $r
        if ((Get-Pick $c) -ne $v) { Select-Pick $c $v }
        $write[$r.key] = @($v, $r.section)
        $r.now = $v
        $c.IsEnabled = $r.key -eq $ownRow
    }
    # The game's own Ultra lock holds every quality setting at ultra, whatever its row says: off here and in
    # options.ini, Ultra is its rows alone.
    if ((Get-GameOption 'graphics' 'default') -ne $presets[$preset].graphics) { Set-GameOption 'graphics' $presets[$preset].graphics }
    if ($gameSettings.file) { $write['graphics'] = @($presets[$preset].graphics, 'picture') }
    foreach ($n in 'PanRaytracing', 'PanAdvanced') { if ($gameSettings.buttons[$n]) { $gameSettings.buttons[$n].IsEnabled = $false } }
    $state.loading = $was
    if ($write.Count -and -not (Set-GameSettings $write)) { $ui.TxtStatus.Text = 'Quality not saved: settings.ini could not be written.' }
}
function Add-SettingRow($panel, $r) {
    if ($r.heading) {
        $h = New-Object Windows.Controls.TextBlock
        $h.Text = $r.heading
        $h.Style = $win.FindResource('Heading')
        [void]$panel.Children.Add($h)
        $gameSettings.rows.Add(@($panel, $h))
    }
    $row = New-Object Windows.Controls.DockPanel
    $row.Style = $win.FindResource('Row')
    $cmb = New-Object Windows.Controls.ComboBox
    $cmb.Style = $win.FindResource('Pick')
    $cmb.MaxDropDownHeight = 260
    $dflt = ''
    foreach ($v in $r.values) {
        $it = New-Object Windows.Controls.ComboBoxItem
        $it.Content = $v[1]
        $it.Tag = $v[0]
        [void]$cmb.Items.Add($it)
        if ($v[0] -eq $r.dflt) { $dflt = $v[1] }
    }
    Select-Pick $cmb $r.now
    $cmb.Tag = $r
    $cmb.Add_SelectionChanged({
        param($s, $e)
        if ($state.loading) { return }
        $x = $s.Tag
        $v = Get-Pick $s
        if ($v -eq 'get') { Get-PluginFile $x.key; return }
        $x.now = $v
        if (-not (Set-GameSetting $x.key $v $x.section)) { $ui.TxtStatus.Text = "$($x.label) not saved: settings.ini could not be written." }
        if ($x.key -eq $ownRow) { Set-LauncherSetting $ownRow $(if ($v -eq (Get-PresetValue (Get-Quality) $x -plain)) { 'preset' } else { $v }) }
        # Under Advanced a quality row's change is kept beside the preset.
        if ((Test-CustomRow $x) -and (Get-Advanced)) { Note-AdvValue $x.key $v (Get-PresetValue (Get-Quality) $x) }
    })
    [void]$row.Children.Add($cmb)
    $gameSettings.combos.Add($cmb)
    # One line: the label (cut short with an ellipsis if too long) and its "?", whose tooltip says what
    # the setting does, then its default.
    $left = New-Object Windows.Controls.StackPanel
    $left.Orientation = 'Horizontal'
    $lbl = New-Object Windows.Controls.TextBlock
    $lbl.Style = $win.FindResource('Label')
    $lbl.TextTrimming = 'CharacterEllipsis'
    $lbl.MaxWidth = 290
    [void]$lbl.Inlines.Add((New-Object Windows.Documents.Run -ArgumentList $r.label))
    [void]$left.Children.Add($lbl)
    $q = New-Object Windows.Controls.Border
    $q.Style = $win.FindResource('Q')
    $qm = New-Object Windows.Controls.TextBlock
    $qm.Text = '?'
    $qm.Style = $win.FindResource('QMark')
    $q.Child = $qm
    $q.ToolTip = New-Tip $r.about $(if ($dflt) { "Default: $dflt$(if ($r.key -eq 'frame_generation') { ' (on: non-parity)' } elseif ($nonParitySettings.Contains([string]$r.key)) { ' (another value: non-parity)' })" })
    [void]$left.Children.Add($q)
    [void]$row.Children.Add($left)
    [void]$panel.Children.Add($row)
    $gameSettings.rows.Add(@($panel, $row))
}
# The picked build's program file is there, whole (a build takes it away and writes it anew). A time ahead of this
# PC's clock is another PC's: a zip and an update keep the maker's.
function Test-ProgramFile {
    $e = Get-Item -LiteralPath (Join-Path $root "build\$(Get-BuildName (Get-Pick $ui.CmbBuild))\vicious.exe") -ErrorAction SilentlyContinue
    [bool]$e -and $e.Length -gt 0 -and [Math]::Abs(((Get-Date) - $e.LastWriteTime).TotalSeconds) -ge 2
}
# No list although the game's folder is set: the program file is being written. Asked for again every second
# until it is there, then the rows are put in.
function Wait-SettingsList {
    if ($gameSettings.again) { return }
    $t = New-Object Windows.Threading.DispatcherTimer
    $t.Interval = [TimeSpan]::FromSeconds(1)
    $t.Add_Tick({
        if ($gameSettings.combos.Count) { $this.Stop(); $gameSettings.again = $null; return }
        if (-not (Test-ProgramFile)) { return }
        # (stopped first: a list that does not come starts the wait anew)
        $this.Stop(); $gameSettings.again = $null
        Load-GameSettings
    })
    $gameSettings.again = $t
    $t.Start()
}
# The rows made again from the list (at the start, and once the game's folder is known).
function Load-GameSettings {
    foreach ($pair in $gameSettings.rows) { [void]$pair[0].Children.Remove($pair[1]) }
    $gameSettings.rows.Clear()
    $gameSettings.combos.Clear()
    $gameSettings.file = $null
    $out = Get-SettingsList
    $list = @()
    if ($out) {
        foreach ($l in ($out -split "`r?`n")) {
            $f = $l -split "`t"
            if ($f[0] -eq 'file' -and $f.Count -ge 2) { $gameSettings.file = $f[1]; continue }
            if ($f[0] -ne 'row' -or $f.Count -lt 13) { continue }
            $vals = @(foreach ($pair in ($f[12] -split '\|')) { $kv = $pair -split '=', 2; if ($kv.Count -eq 2) { , @($kv[0], $kv[1]) } })
            $held = $null
            if ($f.Count -ge 14 -and $f[13]) {
                $held = @{}
                foreach ($pair in ($f[13] -split '\|')) { $kv = $pair -split '=', 2; if ($kv.Count -eq 2) { $held[$kv[0]] = $kv[1] } }
            }
            $list += [pscustomobject]@{ tab = $f[1]; heading = $f[2]; key = $f[3]; section = $f[4]; label = $f[5]; about = $f[6]
                now = $f[10]; dflt = $f[11]; values = $vals; presets = $held }
        }
    }
    # The game's own anti-aliasing is not a pick: it always runs at the console's value, so no row, and a value
    # saved while it was one goes back to the default.
    $aa = @($list | Where-Object { $_.key -eq 'taa' })
    $list = @($list | Where-Object { $_.key -ne 'taa' })
    if ($aa.Count -and $aa[0].now -ne 'default' -and $gameSettings.file) { [void](Set-GameSettings @{ taa = @('default', $aa[0].section) }) }
    # Async compute starts off here (the Xbox has it on): its default is off, written once, so a player who
    # turns it on keeps it.
    foreach ($a in $list) { if ($a.key -eq 'async_compute_enabled') { $a.dflt = 'off' } }
    if ($gameSettings.file -and (Get-LauncherSetting 'async_off') -ne 'done') {
        $a = @($list | Where-Object { $_.key -eq 'async_compute_enabled' })
        if ($a.Count -and (Set-GameSettings @{ async_compute_enabled = @('off', $a[0].section) })) { $a[0].now = 'off'; Set-LauncherSetting 'async_off' 'done' }
    }
    $was = $state.loading
    $state.loading = $true
    $gameSettings.buttons = @{}
    if (-not $gameSettings.file -or -not $list) {
        # A whole program file that gives no list is asked once more, not for good.
        $waits = [bool](Get-GameDir)
        if ($waits -and (Test-ProgramFile)) { $gameSettings.tries++; $waits = $gameSettings.tries -le 1 }
        foreach ($n in 'PanRaytracing', 'PanEffects', 'PanAdvanced') {
            $h = New-Object Windows.Controls.TextBlock
            $h.Style = $win.FindResource('Hint')
            $h.Margin = '0,8,0,0'
            $h.Text = if ($waits) { 'VIcious Cycle is being built. Your settings are kept and show here as soon as it is done.' }
                elseif (Get-GameDir) { 'This build gave no list of its settings, so none show here. Yours are kept. The PC check line may name the cause.' }
                else { 'The game settings show here once the game folder is set and VIcious Cycle is built.' }
            [void]$ui[$n].Children.Add($h)
            $gameSettings.rows.Add(@($ui[$n], $h))
        }
        if ($waits) { Wait-SettingsList }
    } else {
        $gameSettings.tries = 0
        foreach ($r in $list) {
            if ($r.key -in 'key_icons', 'camera_shake') { $r.tab = 'controls'; $r.heading = '' }
            if ($r.tab -eq 'performance' -and $r.heading -eq 'World') { $r.heading = 'World Settings' }
            $spot = $settingSpots[$r.key]
            $panel = if ($spot -and $ui[$spot]) { $ui[$spot] } else { $ui[$settingPanels[$r.tab]] }
            if ($panel) { Add-SettingRow $panel $r }
        }
        Add-UltraRows
    }
    # (the logo switch stays the page's last row, under the game's own)
    $ui.PanDisplay.Children.Remove($ui.ChkLogo)
    [void]$ui.PanDisplay.Children.Add($ui.ChkLogo)
    foreach ($n in $newLast) { $ui[$newPlaces[$n]].Children.Remove($ui[$n]); [void]$ui[$newPlaces[$n]].Children.Add($ui[$n]) }
    foreach ($n in $settingPanels.Values) { Add-DefaultButton $n }
    Show-Plugins
    $state.loading = $was
    if (-not $gameSettings.combos.Count) { return }
    # The kept preset, if the file still holds its values; else the preset the file's values make, or Custom. Then its locks.
    $q = Get-LauncherSetting 'quality'
    # An older Custom: High with Advanced, its values kept as the changes.
    if ($q -eq 'custom') {
        $q = 'high'
        Set-LauncherSetting 'quality' $q
        Set-LauncherSetting 'advanced' 'on'
    }
    # Higher and Ultra from before ray tracing had levels of its own: theirs, once.
    if ((Get-LauncherSetting 'rt_levels') -ne 'done') {
        if ($q -in 'higher', 'ultra' -and (Get-Pick $ui.CmbRt) -eq 'full') {
            $state.loading = $true
            Select-Pick $ui.CmbRt $presets[$q].ray_tracing
            $state.loading = $was
            Save-Picks
        }
        Set-LauncherSetting 'rt_levels' 'done'
    }
    Set-QualityRows
    # Advanced: what the file holds beyond the preset is its changes,
    # kept and put back on top of the preset.
    if (Get-Advanced) {
        $q = Get-Quality
        Save-AdvValues (Read-AdvValues $q)
        Use-Advanced $q
        return
    }
    if (-not ($q -and $presets.ContainsKey($q) -and (Test-PresetHeld $q))) {
        $kept = Get-Quality
        $q = $null
        foreach ($n in 'high', 'higher', 'medium', 'low', 'lowest', 'ultra') { if (Test-PresetHeld $n) { $q = $n; break } }
        # Values no preset holds (changed by hand): the kept preset with Advanced, those values its
        # changes.
        if (-not $q) {
            Set-LauncherSetting 'quality' $kept
            Set-LauncherSetting 'advanced' 'on'
            Save-AdvValues (Read-AdvValues $kept)
            Use-Advanced $kept
            return
        }
        Set-LauncherSetting 'quality' $q
    }
    $changed = Reset-CustomPicks
    Set-PresetRows $q
    if ($changed) { Save-Picks }
    Show-Preset
}
# Whether every row preset `$n` holds has its value.
function Test-PresetHeld([string]$n) {
    # (any ray tracing level is still the preset: its rows are held against that level)
    foreach ($c in $gameSettings.combos) {
        $r = $c.Tag
        if ((Test-PresetRow $r) -and $r.now -ne (Get-PresetValue $n $r)) { return $false }
    }
    $true
}
# A tab's Default settings button: its picks and its settings back to their defaults (the Graphics
# tab: the High preset). A tab whose settings a preset locks keeps them.
function Add-DefaultButton([string]$panelName) {
    $b = New-Object Windows.Controls.Button
    $b.Content = 'Default settings'
    $b.Style = $win.FindResource('Small')
    $b.HorizontalAlignment = 'Right'
    $b.Margin = '0,14,0,4'
    $b.Tag = $panelName
    $b.Add_Click({ param($s) Reset-Tab $s.Tag })
    [void]$ui[$panelName].Children.Add($b)
    $gameSettings.rows.Add(@($ui[$panelName], $b))
    $gameSettings.buttons[$panelName] = $b
}
function Reset-Tab([string]$panelName) {
    foreach ($k in @($newCombos.Keys)) { if ($newPlaces[$rowPlace[$k]] -eq $panelName) { Select-Pick $newCombos[$k] 'default' } }
    $tab = ($settingPanels.GetEnumerator() | Where-Object { $_.Value -eq $panelName } | Select-Object -First 1).Key
    # The game's list read again if it was not (the game folder set later, the game being built).
    if (-not $gameSettings.file -or -not $gameSettings.combos.Count) { Load-GameSettings }
    # Under Advanced a quality tab goes back to the preset's values: its kept changes dropped.
    if ((Get-Advanced) -and $tab -in 'graphics', 'raytracing', 'effects', 'advanced') {
        $h = Get-AdvValues
        foreach ($c in $gameSettings.combos) { $r = $c.Tag; if ($r.tab -eq $tab -and (Test-CustomRow $r) -and $h.Contains($r.key)) { $h.Remove($r.key) } }
        $own = @{ 'graphics' = 'ao'; 'raytracing' = 'ray_tracing' }[$tab]
        if ($own -and $h.Contains($own)) { $h.Remove($own) }
        if ($tab -eq 'graphics') { Select-Pick $ui.CmbDof 'on'; Select-Pick $ui.CmbShaders 'off' }
        if ($tab -eq 'advanced') { foreach ($r in $ultraRows) { if ($h.Contains($r.key)) { $h.Remove($r.key) } } }
        Save-AdvValues $h
        Use-Advanced (Get-Quality)
        $ui.TxtStatus.Text = "This tab is back to the $((Get-Pick $ui.CmbPreset)) preset's values; your other changes stay."
        return
    }
    $state.loading = $true
    switch ($panelName) {
        'PanDisplay' { Select-Pick $ui.CmbRes '1920x1080'; Select-Pick $ui.CmbCap 'off'; Select-Pick $ui.CmbVsync 'off'; $ui.ChkLogo.IsChecked = $true }
        'PanDlss' { Select-Pick $ui.CmbUp 'off'; Select-Pick $ui.CmbMode 'quality'; Select-Pick $ui.CmbReflex 'on'; Select-Pick $ui.CmbFgCam 'on'; $state.dlss5 = 'off' }
        'PanGraphics' { Select-Pick $ui.CmbDof 'on'; Select-Pick $ui.CmbShaders 'off'; Select-Pick $ui.CmbAo 'game'; if ((Get-GameOption 'graphics' 'default') -ne 'default') { Set-GameOption 'graphics' 'default' } }
        'PanControls' { Reset-Controls }
        'PanPerformance' { $ui.ChkCrash.IsChecked = $false; $ui.ChkPanelWin.IsChecked = $false; Select-Pick $ui.CmbPanel 'off'; Select-Pick $ui.CmbVram $vramDefault; Select-Pick $ui.CmbRead $readDefault }
    }
    $write = [ordered]@{}
    foreach ($c in $gameSettings.combos) {
        $r = $c.Tag
        if ($r.tab -ne $tab -or -not $c.IsEnabled) { continue }
        $d = $r.dflt
        if ($r.key -eq $ownRow) { Set-LauncherSetting $ownRow 'preset'; $d = Get-PresetValue (Get-Quality) $r }
        if ((Get-Pick $c) -ne $d) { Select-Pick $c $d }
        $write[$r.key] = @($d, $r.section)
        $r.now = $d
    }
    # The Graphics tab: the Ultra lock off too (the High preset's).
    if ($panelName -eq 'PanGraphics' -and $gameSettings.file) { $write['graphics'] = @('default', 'picture') }
    $state.loading = $false
    $saved = (-not $write.Count) -or (Set-GameSettings $write)
    Show-Render
    Save-Picks
    if ($panelName -eq 'PanGraphics') { Select-Pick $ui.CmbPreset 'high' } else { Show-Preset }
    $ui.TxtStatus.Text = if (-not $saved) { 'Defaults not saved: settings.ini could not be written.' }
        elseif (-not $gameSettings.file) { "This tab's picks are back to their defaults; the game's settings could not be read (is the game folder set?)." }
        elseif ($panelName -eq 'PanGraphics') { "Defaults: the High preset, every quality setting at the game's own ($($write.Count) on this tab)." }
        elseif (-not $write.Count) { "Defaults: this tab's picks are back to their defaults." }
        else { "Defaults: this tab's picks and its $($write.Count) settings back to their defaults." }
}
# --- finding a row --------------------------------------------------------------------------------------
$pickDefaults = @{ CmbPreset = 'high'; CmbRes = '1920x1080'; CmbUp = 'off'; CmbMode = 'quality'; CmbModel = 'k'; CmbShaders = 'off'; CmbDof = 'on'; CmbAo = 'game'; CmbCap = 'off'; CmbVsync = 'off'
    CmbReflex = 'on'; CmbFgCam = 'on'; CmbVram = $vramDefault; CmbRead = $readDefault; CmbPanel = 'off'; CmbDlss5 = 'off'; CmbLook = '100'; CmbLayout = 'standard' }
$switchDefaults = @{ ChkLogo = $true; ChkNoAch = $false; ChkPanelWin = $false; ChkCrash = $true; ChkKeyboard = $true; ChkInvert = $false }
# The text of a label or a tooltip.
function Get-Words($x) {
    if ($x -is [string]) { return $x }
    if ($x -is [Windows.Controls.TextBlock]) { return (New-Object Windows.Documents.TextRange $x.ContentStart, $x.ContentEnd).Text }
    ''
}
# The rows of one panel into `$to`: the page, the row, the control that holds its value, its name and what it does.
function Add-RowsOf($el, $page, $to) {
    if ($el.Visibility -ne 'Visible' -or $el -eq $ui.PanAchievements) { return }
    if ($el -is [Windows.Controls.CheckBox]) { $to.Add(@{ page = $page; row = $el; what = $el; label = [string]$el.Content; about = Get-Words $el.ToolTip }); return }
    if ($el -is [Windows.Controls.DockPanel]) {
        $r = @{ page = $page; row = $el; what = $null; label = ''; about = '' }
        $todo = New-Object Collections.Generic.Queue[object]
        foreach ($c in $el.Children) { $todo.Enqueue($c) }
        while ($todo.Count) {
            $c = $todo.Dequeue()
            if ($c -is [Windows.Controls.ComboBox]) { $r.what = $c }
            elseif ($c -is [Windows.Controls.Button]) { if ($page -eq $ui.PageTools) { $r.label = [string]$c.Content } }
            elseif ($c -is [Windows.Controls.TextBlock]) { if ($r.label) { $r.about += ' ' + (Get-Words $c) } else { $r.label = Get-Words $c } }
            elseif ($c -is [Windows.Controls.Border]) { $r.about += ' ' + (Get-Words $c.ToolTip) }
            elseif ($c -is [Windows.Controls.Panel]) { foreach ($d in $c.Children) { $todo.Enqueue($d) } }
        }
        if ($r.label) { $to.Add($r) }
        return
    }
    if ($el -is [Windows.Controls.Panel]) { foreach ($c in $el.Children) { Add-RowsOf $c $page $to } }
}
function Get-PageRows {
    $to = New-Object Collections.Generic.List[object]
    foreach ($p in $ui.Tabs.Items) { if ($p.Visibility -eq 'Visible') { Add-RowsOf $(if ($p -eq $ui.TabAch) { $ui.AchFoot } else { $p.Content.Content }) $p $to } }
    , $to
}
# What a row's control holds when nobody touched it ($null: not a setting of its own).
function Get-RowDefault($w) {
    if ($w -is [Windows.Controls.CheckBox]) { return $switchDefaults[$w.Name] }
    if ($w -isnot [Windows.Controls.ComboBox]) { return $null }
    $q = Get-Quality
    if ($w -eq $ui.CmbRt) { return Get-AdvBase $q 'ray_tracing' }
    if ($w.Name -and $pickDefaults.ContainsKey($w.Name)) { return $pickDefaults[$w.Name] }
    $r = $w.Tag
    if ($null -eq $r -or -not $r.key) { return $null }
    if ($newCombos.ContainsKey($r.key)) { return 'default' }
    if (Test-UltraKey $r.key) { return Get-AdvBase $q $r.key }
    if ($gameSettings.combos.Contains($w) -and (Test-CustomRow $r)) { return Get-PresetValue $q $r -plain }
    $r.dflt
}
function Test-RowChanged($w) {
    $d = Get-RowDefault $w
    if ($null -eq $d) { return $false }
    if ($w -is [Windows.Controls.CheckBox]) { return [bool]$w.IsChecked -ne $d }
    $v = Get-Pick $w
    # (a plug-in's row says so while its file is not there: nothing was picked)
    if ($v -notin 'on', 'off' -and ($w -eq $ui.CmbDlss5 -or $pluginFiles.ContainsKey([string]$w.Tag.key))) { return $false }
    $null -ne $v -and [string]$v -ne [string]$d
}
# Back to the default as if picked by hand, so it is saved the same way.
function Reset-Row($w) {
    $d = Get-RowDefault $w
    if ($w -is [Windows.Controls.CheckBox]) {
        $w.IsChecked = $d
        $w.RaiseEvent((New-Object Windows.RoutedEventArgs ([Windows.Controls.Primitives.ButtonBase]::ClickEvent)))
    } else { Select-Pick $w $d }
}
# The row's page opened, the row brought into view and lit for a moment.
function Show-Row($r) {
    $ui.TxtFind.Text = ''
    Show-Found
    $ui.Tabs.SelectedItem = $r.page
    $row = $r.row
    [void]$win.Dispatcher.BeginInvoke([Windows.Threading.DispatcherPriority]::Background, [Action]({
        $row.BringIntoView()
        $brush = New-Object Windows.Media.SolidColorBrush ([Windows.Media.ColorConverter]::ConvertFromString('#809D4EDD'))
        $row.Background = $brush
        $fade = New-Object Windows.Media.Animation.DoubleAnimation 1, 0, (New-Object Windows.Duration ([TimeSpan]::FromSeconds(2)))
        $brush.BeginAnimation([Windows.Media.Brush]::OpacityProperty, $fade)
    }.GetNewClosure()))
}
# The list in place of the pages: the rows with every typed word in their name or their tip.
function Show-Found {
    $words = @($ui.TxtFind.Text.Trim() -split '\s+' | Where-Object { $_ })
    $ui.TxtFindHint.Visibility = if ($ui.TxtFind.Text) { 'Collapsed' } else { 'Visible' }
    $on = [bool]$words.Count
    $ui.FoundPage.Visibility = if ($on) { 'Visible' } else { 'Collapsed' }
    $ui.Tabs.Visibility = if ($on) { 'Collapsed' } else { 'Visible' }
    $ui.PanFound.Children.Clear()
    if (-not $on) { return }
    $hits = @(foreach ($r in (Get-PageRows)) {
        $at = 0
        foreach ($w in $words) {
            if ($r.label.IndexOf($w, [StringComparison]::OrdinalIgnoreCase) -ge 0) { continue }
            if ("$($r.about) $($r.page.Header)".IndexOf($w, [StringComparison]::OrdinalIgnoreCase) -ge 0) { $at = 1 } else { $at = 2; break }
        }
        if ($at -lt 2) { $r.at = $at; $r }
    })
    # (named so first, then those whose tip says it)
    $hits = @($hits | Where-Object { $_.at -eq 0 }) + @($hits | Where-Object { $_.at -eq 1 })
    if (-not $hits.Count) {
        $n = New-Object Windows.Controls.TextBlock
        $n.Style = $win.FindResource('Hint')
        $n.Text = 'No setting has that in its name or its description.' + $(if (Get-Advanced) { '' } else { ' More of them show with Advanced on, next to Tools.' })
        [void]$ui.PanFound.Children.Add($n)
        return
    }
    foreach ($r in $hits) {
        $row = New-Object Windows.Controls.DockPanel
        $row.Margin = '0,3'
        $row.Background = [Windows.Media.Brushes]::Transparent
        $row.Cursor = [Windows.Input.Cursors]::Hand
        $row.Tag = $r
        $row.ToolTip = 'Shows it on its page.'
        $row.Add_MouseLeftButtonUp({ param($s) Show-Row $s.Tag })
        if ($r.what -and (Test-RowChanged $r.what)) {
            $b = New-Object Windows.Controls.Button
            $b.Content = 'Default'
            $b.Style = $win.FindResource('Small')
            $b.Padding = '9,3'
            $b.Margin = '8,0,0,0'
            $b.IsEnabled = $r.what.IsEnabled
            $b.Tag = $r.what
            $b.ToolTip = 'Puts it back to its default.'
            [Windows.Controls.DockPanel]::SetDock($b, 'Right')
            $b.Add_Click({ param($s, $e) $e.Handled = $true; Reset-Row $s.Tag; Show-Found })
            [void]$row.Children.Add($b)
        }
        $now = if ($r.what -is [Windows.Controls.ComboBox]) { if ($r.what.SelectedItem) { [string]$r.what.SelectedItem.Content } else { '' } } elseif ($r.what) { if ($r.what.IsChecked) { 'On' } else { 'Off' } } else { '' }
        $v = New-Object Windows.Controls.TextBlock
        $v.Text = $now
        $v.FontSize = 13
        $v.Foreground = $win.FindResource('Cyan')
        $v.VerticalAlignment = 'Center'
        [Windows.Controls.DockPanel]::SetDock($v, 'Right')
        [void]$row.Children.Add($v)
        $s = New-Object Windows.Controls.StackPanel
        foreach ($x in @('Label', $r.label), @('Hint', $r.page.Header)) {
            $l = New-Object Windows.Controls.TextBlock
            $l.Style = $win.FindResource($x[0])
            $l.Text = $x[1]
            $l.Margin = '0'
            $l.TextWrapping = 'NoWrap'
            $l.TextTrimming = 'CharacterEllipsis'
            [void]$s.Children.Add($l)
        }
        [void]$row.Children.Add($s)
        [void]$ui.PanFound.Children.Add($row)
    }
}
$ui.TxtFind.Add_TextChanged({ Show-Found })
# After a run: the picks as last-run.ini holds them shown in the
# drop-downs, so the next pick here does not write old values back. A value a list lacks is left.
function Sync-Picks {
    if (-not (Test-Path -LiteralPath $lastFile)) { return }
    $f = @{}
    foreach ($ln in Get-Content -LiteralPath $lastFile) { if ($ln -match '^\s*(\w+)\s*=\s*(.*?)\s*$') { $f[$Matches[1]] = $Matches[2] } }
    $state.loading = $true
    foreach ($pair in @(@('resolution', 'CmbRes'), @('upscaler', 'CmbUp'), @('upscaler_mode', 'CmbMode'), @('ray_tracing', 'CmbRt'),
            @('native_shaders', 'CmbShaders'), @('depth_of_field', 'CmbDof'), @('ambient_occlusion', 'CmbAo'), @('frame_cap', 'CmbCap'), @('vsync', 'CmbVsync'), @('reflex', 'CmbReflex'), @('fg_camera', 'CmbFgCam'), @('video_memory', 'CmbVram'), @('read_ahead', 'CmbRead'),
            @('perf_panel', 'CmbPanel'))) {
        $v = $f[$pair[0]]
        if (-not $v) { continue }
        $cmb = $ui[$pair[1]]
        for ($i = 0; $i -lt $cmb.Items.Count; $i++) { if ($cmb.Items[$i].Tag -eq $v) { $cmb.SelectedIndex = $i; break } }
    }
    $state.loading = $false
    Show-Render
    Show-Preset
}
# ------------------------------------------------------------------ Series S / Series X
# The switch under the name picks the Xbox the game runs as. Each keeps its own picture settings: the
# Quality, ray tracing, DLSS and its mode, the frame rate limit, depth of field, ambient occlusion and the
# game's settings (settings.ini's picture and untested sections). The Xbox in use has them where the
# game reads them (last-run.ini, launcher.ini's quality, options.ini's graphics, settings.ini);
# profiles.ini keeps the other's. What is the PC's own is shared: the resolution, Reflex, the VRAM and
# RAM limits, the panel, the crash report, the logo, the display mode, button icons, memory saver, the
# frame generation unlocks and maker, the brightness, the controls and the build.
$profileFile = Join-Path $here 'profiles.ini'
$profilePicks = @(@('upscaler', 'CmbUp'), @('upscaler_mode', 'CmbMode'), @('ray_tracing', 'CmbRt'), @('depth_of_field', 'CmbDof'),
    @('ambient_occlusion', 'CmbAo'), @('frame_cap', 'CmbCap'))
$sharedSettings = @('fullscreen', 'key_icons', 'dualsense_triggers', 'memory_saver', 'mfg_unlocker', 'dlss_mfg_unlock', 'frame_generator', 'reflex', 'fg_camera', 'gamma',
    'desired_fps', 'graphics_quality_preset', 'texture_quality', 'sharpen_intensity', 'hdr', 'hdr_windows', 'hdr_peak', 'hdr_black', 'hdr_menu', 'field_of_view', 'field_of_view_driving', 'camera_shake')
function Show-Console {
    $was = $state.loading
    $state.loading = $true
    $ui.ChkConsole.IsChecked = ($state.console -eq 'Series X')
    $state.loading = $was
    $ui.TxtPlayConsole.Text = $state.console
}
# An Xbox's section of profiles.ini (key -> value), or $null if it has none yet.
function Read-Profile([string]$c) {
    if (-not (Test-Path -LiteralPath $profileFile)) { return $null }
    $in = $false
    $p = $null
    foreach ($l in Get-Content -LiteralPath $profileFile) {
        $s = $l.Trim()
        if ($s -match '^\[(.+)\]$') { $in = ($Matches[1] -eq $c); if ($in) { $p = [ordered]@{} }; continue }
        if ($in -and $s -match '^([\w.]+)\s*=\s*(.*?)$') { $p[$Matches[1]] = $Matches[2] }
    }
    $p
}
# An Xbox's section written anew; the other's stays.
function Write-Profile([string]$c, $p) {
    $keep = New-Object Collections.Generic.List[string]
    $skip = $false
    if (Test-Path -LiteralPath $profileFile) {
        foreach ($l in Get-Content -LiteralPath $profileFile) {
            if ($l.Trim() -match '^\[(.+)\]$') { $skip = ($Matches[1] -eq $c) }
            if (-not $skip) { $keep.Add($l) }
        }
    } else {
        $keep.Add("; Each Xbox's own picks and game settings, for the launcher's Series S / Series X switch. The Xbox in")
        $keep.Add("; use has its own in last-run.ini, launcher.ini, options.ini and the game's settings.ini; this keeps the other's.")
    }
    while ($keep.Count -and $keep[$keep.Count - 1].Trim() -eq '') { $keep.RemoveAt($keep.Count - 1) }
    $keep.Add('')
    $keep.Add("[$c]")
    foreach ($k in $p.Keys) { $keep.Add("$k = $($p[$k])") }
    Save-Lines $profileFile $keep
}
# The settings of settings.ini an Xbox keeps its own of: section, key, value.
function Get-ProfileSettings {
    $path = $gameSettings.file
    if (-not $path -or -not (Test-Path -LiteralPath $path)) { return @() }
    $section = ''
    $out = @()
    foreach ($l in ([IO.File]::ReadAllText($path) -split "`r?`n")) {
        $s = $l.Trim()
        if ($s -match '^\[(\w+)\]$') { $section = $Matches[1]; continue }
        if ($section -notin 'picture', 'untested') { continue }
        if ($s -match '^([A-Za-z0-9_]+)\s*=\s*(.*?)$' -and $Matches[1] -notin $sharedSettings -and $Matches[1] -notin $goneSettings) { $out += , @($section, $Matches[1], $Matches[2]) }
    }
    $out
}
function Save-Profile([string]$c) {
    $p = [ordered]@{}
    foreach ($pair in $profilePicks) { $p["pick.$($pair[0])"] = Get-Pick $ui[$pair[1]] }
    $p['quality'] = Get-Quality
    $p['advanced'] = $(if (Get-Advanced) { 'on' } else { 'off' })
    $p['advanced_values'] = $(if (Get-LauncherSetting 'advanced_values') { Get-LauncherSetting 'advanced_values' } else { 'none' })
    $p['graphics'] = Get-GameOption 'graphics' 'default'
    $p['rt_levels'] = 'done'
    foreach ($kv in (Get-ProfileSettings)) { $p["setting.$($kv[0]).$($kv[1])"] = $kv[2] }
    Write-Profile $c $p
}
# An Xbox's own picks and settings put where the game reads them. The first switch to an Xbox gives it its
# own graphics: every setting it keeps at the console's own, the High preset, ray tracing Low, depth of
# field on and the game's own ambient occlusion; DLSS, its mode and the frame rate limit stay as they are.
function Restore-Profile([string]$c) {
    $p = Read-Profile $c
    $write = [ordered]@{}
    $state.loading = $true
    if ($p) {
        foreach ($pair in $profilePicks) { $v = $p["pick.$($pair[0])"]; if ($v) { Select-Pick $ui[$pair[1]] $v } }
        if ($p['pick.ray_tracing'] -eq 'reduced') { Select-Pick $ui.CmbRt 'off' }
        $quality = if ($p['quality']) { $p['quality'] } else { 'custom' }
        if ($p['rt_levels'] -ne 'done' -and $quality -in 'higher', 'ultra' -and $p['pick.ray_tracing'] -eq 'full') { Select-Pick $ui.CmbRt $presets[$quality].ray_tracing }
        $advanced = if ($p['advanced']) { $p['advanced'] } elseif ($quality -eq 'custom') { 'on' } else { 'off' }
        $advValues = if ($p['advanced_values']) { $p['advanced_values'] } else { 'none' }
        if ($quality -eq 'custom') { $quality = 'high' }
        $graphics = if ($p['graphics'] -eq 'ultra') { 'ultra' } else { 'default' }
        foreach ($k in @($p.Keys)) { if ($k -match '^setting\.(\w+)\.(\w+)$') { $write[$Matches[2]] = @($p[$k], $Matches[1]) } }
    } else {
        Select-Pick $ui.CmbRt 'full'
        Select-Pick $ui.CmbDof 'on'
        Select-Pick $ui.CmbAo 'game'
        $quality = 'high'
        $advanced = 'off'
        $advValues = 'none'
        $graphics = 'default'
        foreach ($kv in (Get-ProfileSettings)) { $write[$kv[1]] = @('default', $kv[0]) }
    }
    $state.loading = $false
    Set-LauncherSetting 'quality' $quality
    Set-LauncherSetting 'advanced' $advanced
    Set-LauncherSetting 'advanced_values' $advValues
    if ((Get-GameOption 'graphics' 'default') -ne $graphics) { Set-GameOption 'graphics' $graphics }
    if ($write.Count -and $gameSettings.file -and -not (Set-GameSettings $write)) { $ui.TxtStatus.Text = 'Settings not switched: settings.ini could not be written.' }
}
# The switch: the Xbox in use's picks and settings kept in profiles.ini, the other's put in place, and
# the rows shown again with that Xbox's own values as their defaults. Nothing restarts.
function Switch-Console([string]$to) {
    if ($to -eq $state.console) { Show-Console; return }
    Save-Profile $state.console
    $state.console = $to
    Restore-Profile $to
    Show-Render
    Save-Picks
    Show-Console
    Load-GameSettings
    Show-Preset
    $ui.TxtStatus.Text = "$to, with its own settings."
}
$ui.ChkConsole.Add_Click({ if (-not $state.loading) { Switch-Console $(if ($ui.ChkConsole.IsChecked) { 'Series X' } else { 'Series S' }) } })
$ui.ChkPanelWin.Add_Click({ if (-not $state.loading) { Save-Picks } })
$ui.ChkCrash.Add_Click({ if (-not $state.loading) { Save-Picks } })
$ui.ChkLogo.Add_Click({ if (-not $state.loading) { Save-Picks } })
$ui.ChkNoAch.Add_Click({ if (-not $state.loading) { Save-Picks } })
$ui.ChkMinimize.Add_Click({ Set-LauncherSetting 'minimize' $(if ($ui.ChkMinimize.IsChecked) { 'on' } else { 'off' }) })

# ------------------------------------------------------------------ running launch.ps1
function Set-Busy([bool]$b, [string]$text) {
    if ($b -and $egg) { Stop-Egg }
    foreach ($n in 'BtnPlay', 'ChkConsole', 'BtnPrepare', 'BtnPath', 'BtnSetup', 'BtnWipe', 'BtnDefender', 'BtnLarge', 'BtnNvidia') { $ui[$n].IsEnabled = -not $b }
    foreach ($n in 'CmbBuild', 'CmbPreset', 'CmbRes', 'CmbUp', 'CmbMode', 'CmbRt', 'CmbShaders', 'CmbDof', 'CmbAo', 'CmbCap', 'CmbVsync', 'CmbReflex', 'CmbFgCam', 'CmbVram', 'CmbRead', 'CmbPanel', 'ChkPanelWin', 'ChkCrash', 'ChkLogo', 'ChkNoAch') { $ui[$n].IsEnabled = -not $b }
    # While the game runs, the settings rows wait: the game read settings.ini when it started, so a
    # change made here would only show at the next start.
    if ($b) {
        foreach ($c in $gameSettings.combos) { $c.IsEnabled = $false }
        foreach ($c in $ultraCombos.Values) { $c.IsEnabled = $false }
        foreach ($k in @($gameSettings.buttons.Keys)) { $gameSettings.buttons[$k].IsEnabled = $false }
    } else { Set-RowLocks }
    if (-not $b) { Show-Render; Show-Preset }
    if ($text) { $ui.TxtStatus.Text = Hide-Home $text }
}
# The setting rows and Default buttons open, but those the preset in force locks.
function Set-RowLocks {
    $locked = -not (Get-Advanced)
    foreach ($c in $gameSettings.combos) { $c.IsEnabled = $c.Tag.key -eq $ownRow -or -not ($locked -and (Test-CustomRow $c.Tag)) }
    foreach ($c in $ultraCombos.Values) { $c.IsEnabled = -not $locked }
    foreach ($k in @($gameSettings.buttons.Keys)) { $gameSettings.buttons[$k].IsEnabled = -not ($locked -and $k -in 'PanRaytracing', 'PanAdvanced') }
}
# The launcher above normal priority while its ride starts a run: the ride is drawn before the compile work
# (Prepare runs below normal). Back to normal once the game starts for itself or the run ends.
function Set-RidePriority([bool]$up) {
    try { [Diagnostics.Process]::GetCurrentProcess().PriorityClass = $(if ($up) { 'AboveNormal' } else { 'Normal' }) } catch { }
}

# Runs launch.ps1 -Window (and -PrepareOnly for $kind 'prepare') with the ride on screen, then $done with its
# exit code and the error it wrote, if any. While Prepare runs, its progress lines (logs\prepare-progress.txt)
# give the count, the time left and the bar over the ride. A timer's tick sees script-level variables only, so the run is kept there.
function Start-Launch([string]$kind, [scriptblock]$done, [bool]$safe = $false) {
    Remove-Item -LiteralPath $progressFile, $errFile -ErrorAction SilentlyContinue
    $a = @('-STA', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$launchPs`"", '-Window')
    if ($kind -eq 'prepare') { $a += '-PrepareOnly' }
    if ($safe) { $a += '-SafeStart' }
    # No console window: launch.ps1 and the game it starts share a console that is never shown.
    $si = New-Object Diagnostics.ProcessStartInfo (Join-Path $PSHOME 'powershell.exe'), ($a -join ' ')
    $si.UseShellExecute = $false; $si.CreateNoWindow = $true; $si.WorkingDirectory = $root
    $script:run = @{ proc = [Diagnostics.Process]::Start($si); kind = $kind; done = $done
        minimized = $false; t0 = Get-Date; first = $null; firstDone = 0; prepared = $false; long = '' }
    $null = $script:run.proc.Handle
    Set-RidePriority $true
    Show-Ride $kind
    $t = New-Object Windows.Threading.DispatcherTimer
    $t.Interval = [TimeSpan]::FromMilliseconds(250)
    $t.Add_Tick({
        $r = $script:run
        if ($r.proc.HasExited) {
            $this.Stop()
            Set-RidePriority $false
            if ($r.minimized) { Show-FromTray }
            $msg = if (Test-Path -LiteralPath $errFile) { "$(Get-Content -LiteralPath $errFile -Raw)".Trim() } else { '' }
            $ride.failed = [bool]$msg -or $r.proc.ExitCode -ne 0
            if (-not $ride.failed) { $ride.prepared = $true }
            $ride.ending = $true
            if ($r.kind -ne 'prepare') { Sync-Picks; Load-GameSettings }
            & $r.done $r.proc.ExitCode $msg
            return
        }
        if (-not $r.prepared) { Show-Progress $r }
    })
    $t.Start()
}
# Every process that process $id started, and those that they started: the ones begun since $since, as a number
# is used again once its process is gone.
function Get-RunTree([int]$id, [datetime]$since) {
    foreach ($c in @(Get-CimInstance Win32_Process -Filter "ParentProcessId=$id" -ErrorAction SilentlyContinue)) {
        if ($c.ProcessId -eq $id -or ($c.CreationDate -and $c.CreationDate -lt $since)) { continue }
        [int]$c.ProcessId
        Get-RunTree ([int]$c.ProcessId) $since
    }
}
# The launcher is closing: what it started and that is still loading ends with it, the shaders' compile and the
# start of the game alike, so nothing opens afterwards. A game whose window is open is left running.
function Stop-Loading {
    $r = $script:run
    if (-not $r -or $r.proc.HasExited) { return }
    $since = $r.t0.AddSeconds(-5)
    if ($r.kind -eq 'game') {
        foreach ($id in @(Get-RunTree $r.proc.Id $since)) {
            $g = Get-Process -Id $id -ErrorAction SilentlyContinue
            if ($g -and $g.MainWindowHandle -ne [IntPtr]::Zero) { return }
        }
    }
    # launch.ps1 first, so that it starts nothing more; then whatever it had started.
    try { $r.proc.Kill(); [void]$r.proc.WaitForExit(3000) } catch { }
    foreach ($id in @(Get-RunTree $r.proc.Id $since)) {
        $g = Get-Process -Id $id -ErrorAction SilentlyContinue
        if (-not $g) { continue }
        # (Horn first, stone after: he puts tools down by himself, five breaths.)
        $asked = $false
        try {
            $horn = [Threading.EventWaitHandle]::OpenExisting("Local\vicious-loading-end-$id")
            $asked = $horn.Set(); $horn.Dispose()
        } catch { }
        try { if (-not ($asked -and $g.WaitForExit(5000))) { $g.Kill(); [void]$g.WaitForExit(5000) } } catch { }
    }
}
# The last progress line of Prepare's file (its tail only: a line is written per pipeline).
function Show-Progress($r) {
    if (-not (Test-Path -LiteralPath $progressFile)) { return }
    $text = ''
    try {
        $fs = [IO.File]::Open($progressFile, 'Open', 'Read', 'ReadWrite')
        $start = [Math]::Max(0L, $fs.Length - 4096)
        [void]$fs.Seek($start, 'Begin')
        $buf = New-Object byte[] ($fs.Length - $start)
        [void]$fs.Read($buf, 0, $buf.Length)
        $fs.Close()
        $text = [Text.Encoding]::ASCII.GetString($buf)
    } catch { return }
    # Mammoth long one (head dawn, wet born picture magic spirit tamer or tongue turner): howled out one time, at
    # dawn, and hoarded beside tally from next sun on.
    $notes = [regex]::Matches($text, 'Prepare: note: ([^\r\n]+)')
    if ($notes.Count) { $r.long = '  -  ' + $notes[$notes.Count - 1].Groups[1].Value.Trim() }
    if ($text -match 'Prepare: done') {
        $r.prepared = $true; $ride.prepared = $true
        $ui.TxtLoad.Text = 'Shaders ready.'
        return
    }
    $m = [regex]::Matches($text, '(\d+) / (\d+) pipelines')
    if (-not $m.Count) { return }
    $done = [int]$m[$m.Count - 1].Groups[1].Value; $total = [int]$m[$m.Count - 1].Groups[2].Value
    if ($total -le 0) { return }
    if (-not $r.first) { $r.first = Get-Date; $r.firstDone = $done }
    $frac = [Math]::Min(1.0, $done / $total)
    $ride.frac = $frac
    $secs = ((Get-Date) - $r.first).TotalSeconds
    $made = $done - $r.firstDone
    $eta = if ($made -gt 0 -and $frac -lt 1 -and $secs -gt 5) { ' - about {0} min left' -f [Math]::Ceiling($secs / $made * ($total - $done) / 60) } else { '' }
    $work = ((Get-Date) - $r.t0).TotalSeconds -gt 15
    $verb = if ($work) { 'Preparing shaders' } else { 'Checking shaders' }
    $ui.TxtLoad.Text = ('{0}: {1:N1}%  ({2:N0} of {3:N0}){4}{5}' -f $verb, (100 * $frac), $done, $total, $eta, $r.long)
}
# Said after a run that ended with the graphics card lost, and when the launcher opens after one (picks.ps1).
$lostText = 'The last run ended because the graphics card stopped. Your settings are as you left them.'
# Whether the picked build lacks files of others that it does not start without (runtime-dir.txt: launch.ps1
# copies them from the folder it names).
$filesText = 'VIcious Cycle needs these files of others beside it, and they are not there.'
function Test-FilesMissing { -not (Test-Path -LiteralPath (Join-Path $here 'runtime-dir.txt')) -and [bool](Get-MissingFiles (Get-ExeDir) $fetchNeeded).Count }
# The game's files before a start (gamefiles.ps1): true to go on. Looked at whole after a run that a damaged one
# ended ('checkfiles' in launcher.ini, until a run ends well), else their sizes.
function Test-FilesWhole {
    $whole = (Get-LauncherSetting 'checkfiles') -eq 'yes'
    if ($whole) {
        $ui.TxtStatus.Text = "Checking the game's files..."
        $win.Dispatcher.Invoke([Action]{ }, [Windows.Threading.DispatcherPriority]::Background)
    }
    try { $bad = @(Test-GameData (Get-GameDir) $whole) } catch { return $true }
    if (-not $bad.Count) { return $true }
    $some = ($bad | Select-Object -First 6) -join "`n"
    if ($bad.Count -gt 6) { $some += "`nand $($bad.Count - 6) more" }
    $ask = "Some of the game's files are not whole:`n`n$some`n`nThe game can close in the middle of play with these. Copy them again from your own game.`n`nStart anyway?"
    if ([Windows.MessageBox]::Show($win, $ask, 'VIcious Cycle', 'YesNo', 'Warning', 'No') -eq 'Yes') { return $true }
    $ui.TxtStatus.Text = "Not started: $($bad.Count) of the game's files $(if ($bad.Count -eq 1) { 'is' } else { 'are' }) not whole."
    $false
}
function Start-Game {
    Stop-Egg
    if (-not (Get-GameDir)) { if (-not (Browse-Game)) { return } }
    if (-not $builds) { $ui.TxtStatus.Text = 'VIcious Cycle is not built yet (Build.cmd).'; return }
    if (-not (Test-ProgramFile)) { $ui.TxtStatus.Text = 'VIcious Cycle is being built. Press Play again when it is done.'; return }
    if (Get-Process vicious, game_scarlett_master -ErrorAction SilentlyContinue) { $ui.TxtStatus.Text = 'The game is already running.'; return }
    if (Test-FilesMissing) { Start-Fetch $fetchNeeded $filesText { param($msg) if (-not $msg) { Start-Game } }; return }
    if (-not (Test-FilesWhole)) { return }
    $safe = $false
    if (Test-AskSafeStart) {
        $ask = "The last run ended because the graphics card stopped.`n`nStart this once with safe settings (frame generation and ray-traced shadows off, 1 GB less VRAM$(if ($devKit) { ', experimental switches at their defaults' }))?`n`nNo starts with your own settings. They stay saved either way."
        $safe = [Windows.MessageBox]::Show($win, $ask, 'VIcious Cycle', 'YesNo', 'Question', 'No') -eq 'Yes'
    }
    $console = $state.console
    Save-Picks
    Request-Owed
    Set-Busy $true $(if ($safe) { "Starting ($console) with safe settings: frame generation and ray-traced shadows off, 1 GB less VRAM..." } else { "Starting ($console)..." })
    Start-Launch 'game' {
        param($code, $msg)
        if ($msg) { Set-Busy $false "Could not start: $msg" }
        elseif ($code -ne 0 -and (Test-AskSafeStart)) { Set-Busy $false $lostText }
        elseif ($code -ne 0) {
            $words = Get-EndWords $code (Join-Path $logs 'last-run.log')
            if ($words -match 'a damaged game file') { Set-LauncherSetting 'checkfiles' 'yes' }
            Set-Busy $false $words
        }
        else {
            if ((Get-LauncherSetting 'checkfiles') -eq 'yes') { Set-LauncherSetting 'checkfiles' 'no' }
            Set-Busy $false 'Game closed. Ready to play again.'
        }
    } $safe
}
$ui.BtnPlay.Add_Click({ Start-Game })
function Start-Prewarm {
    if (-not (Get-GameDir)) { if (-not (Browse-Game)) { return } }
    if (-not $builds) { $ui.TxtStatus.Text = 'VIcious Cycle is not built yet (Build.cmd).'; return }
    if (Test-FilesMissing) { Start-Fetch $fetchNeeded $filesText { param($msg) if (-not $msg) { Start-Prewarm } }; return }
    Save-Picks
    Request-Owed
    Set-Busy $true 'Prewarming shaders, the game stays closed...'
    Start-Launch 'prepare' { param($code, $msg) Set-Busy $false $(if ($msg) { "Prewarm failed: $msg" } elseif ($code -ne 0) { "Prewarm failed (exit $code, see logs\prepare.log)." } else { 'Shaders ready. Play starts the game.' }) }
}
$ui.BtnPrepare.Add_Click({ Start-Prewarm })
$ui.BtnPath.Add_Click({ $g = Browse-Game; if ($g) { Load-GameSettings; $ui.TxtStatus.Text = "Game: $(Hide-Home $g)" } })
# A list over the window: a head, a line under it, and rows of text, each with a button at its right (its Tag goes to
# `$do`). `$folder`: what "Open the folder" opens.
$listPage = @{ folder = ''; do = $null }
function Show-ListPage([string]$head, [string]$text, [string]$folder, [object[]]$rows, [string]$button, [scriptblock]$do) {
    $listPage.folder = $folder; $listPage.do = $do
    $ui.ListMore.Children.Clear()
    $ui.TxtListHead.Text = $head; $ui.TxtListText.Text = $text
    $ui.PanList.Children.Clear()
    foreach ($r in $rows) {
        $row = New-Object Windows.Controls.DockPanel; $row.Margin = '0,0,8,10'
        if ($r.tag) {
            $b = New-Object Windows.Controls.Button; $b.Content = $(if ($r.button) { $r.button } else { $button }); $b.Style = $win.FindResource('Small'); $b.Tag = $r.tag
            [Windows.Controls.DockPanel]::SetDock($b, 'Right')
            $b.Add_Click({ param($from, $e) & $listPage.do $from.Tag })
            [void]$row.Children.Add($b)
        }
        $two = New-Object Windows.Controls.StackPanel; $two.VerticalAlignment = 'Center'
        $l = New-Object Windows.Controls.TextBlock; $l.Text = $r.text; $l.Foreground = '#FFFFFF'; $l.FontSize = 14; $l.TextWrapping = 'Wrap'
        [void]$two.Children.Add($l)
        if ($r.more) {
            $m = New-Object Windows.Controls.TextBlock; $m.Text = $r.more; $m.Foreground = '#9A9AAE'; $m.FontSize = 12.5; $m.TextWrapping = 'Wrap'; $m.Margin = '0,2,0,0'
            [void]$two.Children.Add($m)
        }
        [void]$row.Children.Add($two); [void]$ui.PanList.Children.Add($row)
    }
    $ui.ListPage.Visibility = 'Visible'
}
# One more button at the foot of the page that is open.
function Add-ListButton([string]$text, [string]$about, [scriptblock]$do) {
    $b = New-Object Windows.Controls.Button; $b.Content = $text; $b.Style = $win.FindResource('Small'); $b.ToolTip = New-Tip $about ''
    $b.Add_Click($do)
    [void]$ui.ListMore.Children.Add($b)
}
$ui.ListClose.Add_Click({ $ui.ListPage.Visibility = 'Collapsed' })
$ui.ListFolder.Add_Click({ New-Item -ItemType Directory -Force $listPage.folder | Out-Null; Start-Process explorer.exe "`"$($listPage.folder)`"" })
# The past runs (logs\runs.txt, a line each from launch.ps1), the newest first.
function Show-RunsPage {
    $rows = @(Read-Runs (Join-Path $root 'logs') | Select-Object -First 60 | ForEach-Object {
        $n = @()
        if ($_.fps) { $n += "$($_.fps) fps" + $(if ($_.low) { ", 1% low $($_.low)" }) }
        if ($_.card) { $n += "$($_.card) GB of the card's memory at most" }
        if ($_.held) { $n += "held back by $($_.held)" }
        if ($_.memory) { $n += $_.memory }
        $log = Join-Path (Join-Path $root 'logs\runs') $_.log
        @{ text = "$($_.when), $($_.minutes) min, $($_.what): $($_.end)"; more = $n -join "   $([char]0x00B7)   "; tag = $(if ($_.log -and [IO.File]::Exists($log)) { $log }) }
    })
    Show-ListPage 'PAST RUNS' $(if ($rows.Count) { 'Kept on this PC only.' } else { 'No runs yet: each run is listed here once it has ended.' }) (Join-Path $root 'logs') $rows 'Open the log' { param($file) Start-Process notepad.exe "`"$file`"" }
}
# The end of the log of the run that is on, once a second as long as the page is open.
function Read-LogEnd([string]$file, [int]$lines) {
    if (-not [IO.File]::Exists($file)) { return '' }
    $f = [IO.File]::Open($file, 'Open', 'Read', 'ReadWrite, Delete')
    try {
        $from = [Math]::Max(0L, $f.Length - 400 * $lines)
        [void]$f.Seek($from, 'Begin')
        $text = (New-Object IO.StreamReader $f, ([Text.Encoding]::UTF8)).ReadToEnd()
    } finally { $f.Dispose() }
    $all = @($text -split "`r?`n" | Where-Object { $_ })
    # (The first line is a part of one, unless the file was read whole.)
    if ($from -gt 0) { $all = @($all | Select-Object -Skip 1) }
    ($all | Select-Object -Last $lines | ForEach-Object { $_ -replace '^\d{4}-\d\d-\d\dT(\d\d:\d\d:\d\d)\.\d+Z\s+', '$1 ' -replace 'ThreadId\(\d+\) ', '' }) -join "`n"
}
function Show-LivePage {
    $logs = Join-Path $root 'logs'
    Show-ListPage 'LIVE LOG' 'What the game writes while it runs, newest at the bottom.' $logs @() '' $null
    $l = New-Object Windows.Controls.TextBlock; $l.Foreground = '#C8C8D8'; $l.FontSize = 11; $l.FontFamily = 'Consolas'; $l.TextWrapping = 'Wrap'
    [void]$ui.PanList.Children.Add($l)
    $script:live = @{ line = $l; logs = $logs; was = '' }
    $show = {
        $v = $script:live
        $now = Join-Path $v.logs 'last-run.log.err'
        try { $text = Hide-Names (Read-LogEnd $(if ([IO.File]::Exists($now)) { $now } else { Join-Path $v.logs 'last-run.log' }) 120) } catch { return }
        if ($text -ceq $v.was) { return }
        $v.was = $text; $v.line.Text = $(if ($text) { $text } else { 'Nothing written yet.' })
        $box = $ui.PanList.Parent
        # (Left where it is when scrolled up to read.)
        if ($box.VerticalOffset -ge $box.ScrollableHeight - 40) { $box.ScrollToEnd() }
    }
    & $show
    $ui.PanList.Parent.ScrollToEnd()
    $t = New-Object Windows.Threading.DispatcherTimer
    $t.Interval = [TimeSpan]::FromSeconds(1); $t.Tag = $show
    # (Ends with the page: closed, or another one in its place.)
    $t.Add_Tick({ if ($ui.ListPage.Visibility -ne 'Visible' -or -not $ui.PanList.Children.Contains($script:live.line)) { $this.Stop() } elseif ($win.IsVisible) { & $this.Tag } })
    $t.Start()
}
$ui.BtnLogs.Add_Click({
    Show-RunsPage
    Add-ListButton 'Pack a report' "Puts the last two runs' logs, your settings and what this PC has into one zip in the reports folder. Your account's and your PC's names and folders are taken out. It stays on this PC until you send it." { Save-ReportFromPage }
    Add-ListButton 'Live log' 'The last lines of the run that is on, as they are written. Without one, the last run''s.' { Show-LivePage }
    Add-ListButton 'Update from a zip' 'Puts a newer version from a zip you have over this one. Your saves, settings, prepared shaders and logs stay, and one step back is kept.' { Show-UpdatePage }
    Add-ListButton 'Folder sizes' 'How much the prepared shaders, the textures and the logs take on your drive, and a way to empty each.' { Show-SizesPage }
})
# Text without what names the person or the PC: every full path as its last part, then the account's and
# the PC's names, where they stand as words.
function Hide-Names([string]$t) {
    $t = [Regex]::Replace($t, '(?i)(?<![a-z])[a-z]:[\\/](?:[^\\/:*?"<>|\r\n]+[\\/]+)*([^\\/:*?"<>|\r\n]*)', '...\$1')
    $t = [Regex]::Replace($t, '\\\\[^\\/:*?"<>|\s]+\\(?:[^\\/:*?"<>|\r\n]+\\)*', '...\')
    foreach ($n in @($env:USERNAME, $env:COMPUTERNAME, $(if ($env:USERPROFILE) { Split-Path -Leaf $env:USERPROFILE }))) {
        if ($n) { $t = [Regex]::Replace($t, "(?<![\w])$([Regex]::Escape($n))(?![\w])", '(name)', 'IgnoreCase') }
    }
    $t
}
# The lines of the last run's log that tell of a fault, each kind once, the newest last. The file is read
# while the game may still write it.
function Get-LogFaults([string]$file, [int]$most) {
    if (-not (Test-Path -LiteralPath $file)) { return @() }
    $seen = @{}; $found = New-Object Collections.Generic.List[string]
    $f = New-Object IO.FileStream($file, 'Open', 'Read', 'ReadWrite, Delete')
    try {
        $r = New-Object IO.StreamReader($f, [Text.Encoding]::UTF8)
        while ($null -ne ($l = $r.ReadLine())) {
            if (-not ($l.Contains(' ERROR ') -or $l.Contains(' WARN ') -or $l.StartsWith('vicious: '))) { continue }
            $l = $l -replace '^\S+Z\s+', '' -replace 'ThreadId\(\d+\)\s*', ''
            $kind = $l.Substring(0, [Math]::Min(110, $l.Length)) -replace '[0-9]+', '#'
            if ($seen.ContainsKey($kind)) { $seen[$kind]++; continue }
            $seen[$kind] = 1
            $found.Add($l.Substring(0, [Math]::Min(320, $l.Length)))
        }
    } finally { $f.Dispose() }
    @($found | Select-Object -Last $most)
}
function Get-Report {
    $out = New-Object Collections.Generic.List[string]
    $build = Get-Pick $ui.CmbBuild
    $exe = Join-Path $root "build\$(Get-BuildName $build)\vicious.exe"
    $made = if (Test-Path -LiteralPath $exe) { (Get-Item -LiteralPath $exe).LastWriteTime.ToString('yyyy-MM-dd HH:mm') } else { 'not found' }
    $out.Add("VIcious Cycle report"); $out.Add("Build: $build, $made")
    $os = Get-CimInstance Win32_OperatingSystem -ErrorAction SilentlyContinue
    if ($os) { $out.Add("Windows: $($os.Caption) $($os.Version), $([Math]::Round($os.TotalVisibleMemorySize / 1MB)) GB of memory") }
    foreach ($c in @(Get-CimInstance Win32_Processor -ErrorAction SilentlyContinue)) { $out.Add("Processor: $($c.Name.Trim()), $($c.NumberOfCores) cores") }
    foreach ($g in @(Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue)) { $out.Add("Graphics: $($g.Name), driver $($g.DriverVersion)") }
    foreach ($n in 'last-run.ini', 'options.ini') {
        $f = Join-Path $PSScriptRoot $n
        if (-not (Test-Path -LiteralPath $f)) { continue }
        $out.Add(''); $out.Add("[$n]")
        Get-Content -LiteralPath $f | Where-Object { $_.Trim() -and $_ -notmatch '^\s*[;#]' } | ForEach-Object { $out.Add($_) }
    }
    $logs = Join-Path $root 'logs'
    $out.Add(''); $out.Add('[the last run: warnings and errors, each kind once]')
    # (The .err file holds the lines of a run that has not ended, or that ended without joining the two.)
    $faults = @('last-run.log', 'last-run.log.err' | ForEach-Object { Get-LogFaults (Join-Path $logs $_) 40 })
    if ($faults.Count -eq 0) { $out.Add('none') } else { $faults | ForEach-Object { $out.Add($_) } }
    Hide-Names ($out -join "`r`n")
}
$ui.BtnReport.Add_Click({
    try {
        [Windows.Clipboard]::SetText((Get-Report))
        $ui.TxtStatus.Text = 'Report copied. Paste it where you want to send it.'
    } catch { $ui.TxtStatus.Text = "The report could not be copied: $($_.Exception.Message)" }
})
# The report as a file: one zip with Copy report's text, the logs of the last two runs and the settings files, each
# without what names the person or the PC (Hide-Names). It goes nowhere by itself.
function Save-ReportZip([string]$to) {
    Add-Type -AssemblyName System.IO.Compression
    $logs = Join-Path $root 'logs'
    $files = @(Get-ChildItem -LiteralPath (Join-Path $logs 'runs') -Filter '*.log' -File -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending | Select-Object -First 2 -ExpandProperty FullName)
    $files += @('runs.txt' | ForEach-Object { Join-Path $logs $_ })
    $files += @('last-run.ini', 'options.ini', 'choices.ini', 'experimental.ini', 'bindings.ini', 'extra-env.txt' | ForEach-Object { Join-Path $PSScriptRoot $_ })
    if ($gameSettings.file) { $files += $gameSettings.file }
    New-Item -ItemType Directory -Force (Split-Path -Parent $to) | Out-Null
    $out = [IO.File]::Open($to, 'Create')
    $zip = New-Object IO.Compression.ZipArchive $out, ([IO.Compression.ZipArchiveMode]::Create)
    try {
        $add = {
            param([string]$name, [string]$text)
            $w = New-Object IO.StreamWriter ($zip.CreateEntry($name).Open()), (New-Object Text.UTF8Encoding $false)
            try { $w.Write($text) } finally { $w.Dispose() }
        }
        & $add 'report.txt' (Get-Report)
        foreach ($f in $files) {
            if (-not [IO.File]::Exists($f)) { continue }
            # (A log may still be written by the game.)
            $r = New-Object IO.StreamReader ([IO.File]::Open($f, 'Open', 'Read', 'ReadWrite'))
            try { $text = $r.ReadToEnd() } finally { $r.Dispose() }
            & $add (Split-Path -Leaf $f) (Hide-Names $text)
        }
    } finally { $zip.Dispose(); $out.Dispose() }
}
function Save-ReportFromPage {
    try {
        $to = Join-Path $root "reports\report $(Get-Date -Format 'yyyy-MM-dd HH-mm-ss').zip"
        Save-ReportZip $to
        Start-Process explorer.exe "/select,`"$to`""
        $ui.TxtListText.Text = "Packed: reports\$(Split-Path -Leaf $to)"
    } catch { $ui.TxtListText.Text = "The report could not be packed: $($_.Exception.Message)" }
}
# The game's own folders, by the game's rule: the variable if set (here or in extra-env.txt), else beside the
# project's marker (.vicious-root), else under %LOCALAPPDATA%\VIcious.
function Get-GameUserDir([string]$var, [string]$projectSub, [string]$localSub) {
    $v = [Environment]::GetEnvironmentVariable($var)
    $extra = Join-Path $here 'extra-env.txt'
    if (-not $v -and (Test-Path -LiteralPath $extra)) {
        foreach ($l in Get-Content -LiteralPath $extra) { if ($l -match "^\s*$var\s*=\s*(.+?)\s*$") { $v = [Environment]::ExpandEnvironmentVariables($Matches[1]) } }
    }
    if ($v) { return $v }
    if (Test-Path -LiteralPath (Join-Path $root '.vicious-root')) { return (Join-Path $root $projectSub) }
    Join-Path $env:LOCALAPPDATA "VIcious\$localSub"
}
# --- PC checks: what on this PC costs the game speed or ends it, one line over the status (each in full in its
# tooltip). Run off the window's thread at start; launcher.ini `pc_checks = off` turns them off.
# How far Windows' memory limit (RAM + page file) can go, in GB: $limitGB now, and what each page file can
# still grow by. $files: @{ drive; now (MB); most (MB, 0: Windows sizes it) }; $drives: by letter,
# @{ size; free } in GB. One Windows sizes itself goes to three times the RAM (at least 4 GB), not past an
# eighth of its drive; the last 5 GB of a drive are not counted on.
$memoryReach = {
    param([double]$ramGB, [double]$limitGB, $files, $drives)
    $grow = 0.0
    foreach ($p in $files) {
        $d = $drives[$p.drive]
        if (-not $d) { continue }
        $most = if ($p.most -gt 0) { $p.most / 1024 } else { [Math]::Min([Math]::Max(3 * $ramGB, 4), $d.size / 8) }
        $grow += [Math]::Max(0, [Math]::Min($most - $p.now / 1024, $d.free - 5))
    }
    [Math]::Floor($limitGB + $grow)
}
$pcChecks = {
    param([string]$cacheDir, [string]$logFile, [string]$memoryReach, [string]$exe, [string]$gameDir, [int]$launcherNumber)
    $say = New-Object Collections.Generic.List[object]
    function Add-Warn([string]$short, [string]$long) { $say.Add(@($short, $long)) }
    # What Windows itself tells the program best: hardware scheduling, power, ray tracing in the driver, a start
    # as administrator, a program from another version.
    if (Test-Path -LiteralPath $exe) {
        try {
            $psi = New-Object Diagnostics.ProcessStartInfo $exe, "pccheck --launcher $launcherNumber"
            $psi.WorkingDirectory = Split-Path -Parent $exe
            $psi.UseShellExecute = $false; $psi.CreateNoWindow = $true
            $psi.RedirectStandardOutput = $true; $psi.RedirectStandardError = $true
            $psi.StandardOutputEncoding = New-Object Text.UTF8Encoding $false
            $p = [Diagnostics.Process]::Start($psi)
            $o = $p.StandardOutput.ReadToEndAsync(); $null = $p.StandardError.ReadToEndAsync()
            if (-not $p.WaitForExit(15000)) { $p.Kill() }
            elseif ($p.ExitCode -eq 2) { Add-Warn 'mixed versions' 'The launcher is newer than the game program: copy the whole new folder over the old one.' }
            else { foreach ($l in $o.Result -split "`r?`n") { $a = $l -split "`t", 2; if ($a.Count -eq 2) { Add-Warn $a[0] $a[1] } } }
        } catch {}
        try {
            # Files with a system file's name beside the program load into it in the system file's place.
            $dir = Split-Path -Parent $exe
            $stray = @('dxgi', 'd3d12', 'd3d11', 'd3d9', 'winmm', 'version', 'dinput8', 'dbghelp', 'winhttp', 'wininet', 'xinput1_3', 'xinput1_4', 'xinput9_1_0' |
                Where-Object { [IO.File]::Exists((Join-Path $dir "$_.dll")) } | ForEach-Object { "$_.dll" })
            if ($stray.Count) { Add-Warn "$($stray[0]) beside the game" "$($stray -join ', ') beside vicious.exe: from a mod or an overlay, loaded into the game in the system file's place. If the game closes or the picture breaks, take it out." }
        } catch {}
        try {
            # Every file of the build there (a folder not there at all is copied in at the start, where launch\runtime-dir.txt names one).
            $dir = Split-Path -Parent $exe
            $copies = Test-Path -LiteralPath (Join-Path $dir '..\..\launch\runtime-dir.txt')
            $gone = @(('SDL3.dll', 'D3D12\D3D12Core.dll', 'dlss\nvngx_dlss.dll', 'dlss\nvngx_dlssd.dll', 'dlss\nvngx_dlssg.dll') +
                ('interposer', 'common', 'dlss', 'dlss_g', 'pcl', 'reflex' | ForEach-Object { "streamline\sl.$_.dll" }) | Where-Object {
                    -not [IO.File]::Exists((Join-Path $dir $_)) -and -not ($copies -and -not (Test-Path -LiteralPath (Join-Path $dir ($_ -split '\\')[0]))) })
            if ($gone.Count) { Add-Warn "$(Split-Path -Leaf $gone[0]) is missing" "$($gone -join ', ') should be beside vicious.exe. A virus scanner may have taken it (look in its quarantine), or not everything was copied: copy the whole build folder over again." }
        } catch {}
        try {
            # The Visual C++ runtime is at least as new as the compiler that built the program (its header says which).
            $b = New-Object byte[] 1024
            $f = [IO.File]::OpenRead($exe); try { [void]$f.Read($b, 0, 1024) } finally { $f.Dispose() }
            $at = [BitConverter]::ToInt32($b, 0x3C) + 24
            $built = New-Object Version $b[$at + 2], $b[$at + 3]
            $lack = @(); $old = @()
            foreach ($n in 'msvcp140.dll', 'vcruntime140.dll', 'vcruntime140_1.dll') {
                $file = @((Join-Path (Split-Path -Parent $exe) $n), (Join-Path $env:WINDIR "System32\$n")) | Where-Object { [IO.File]::Exists($_) } | Select-Object -First 1
                if (-not $file) { $lack += $n; continue }
                $v = [Diagnostics.FileVersionInfo]::GetVersionInfo($file)
                if ((New-Object Version $v.FileMajorPart, $v.FileMinorPart) -lt $built) { $old += $n }
            }
            $get = "Install Microsoft's Visual C++ Redistributable (x64), from https://aka.ms/vc14/vc_redist.x64.exe."
            if ($lack.Count) { Add-Warn 'Visual C++ runtime missing' "$($lack -join ', ') is not on this PC, and the game does not start without it. $get" }
            elseif ($old.Count) { Add-Warn 'Visual C++ runtime old' "$($old -join ', ') is older than the game needs, which can close it. $get" }
        } catch {}
        try {
            # Files Windows marked as downloaded: it may hold some of them back.
            $marked = @(Get-ChildItem -LiteralPath (Split-Path -Parent $exe) -Recurse -Depth 1 -File -ErrorAction Stop | Where-Object { $_.Extension -in '.exe', '.dll' } |
                Where-Object { Get-Item -LiteralPath $_.FullName -Stream Zone.Identifier -ErrorAction SilentlyContinue })
            if ($marked.Count) { Add-Warn 'files marked as downloaded' "Windows marked $($marked.Count) of the game's program files as downloaded and may hold them back. Right-click the zip, Properties, tick Unblock, then unpack it again over this folder." }
        } catch {}
    }
    try {
        # Bottom-up placement switched off for every program: bits 16 and 17 of Windows' mitigation options at 2.
        $m = (Get-ItemProperty -LiteralPath 'HKLM:\SYSTEM\CurrentControlSet\Control\Session Manager\kernel' -Name MitigationOptions -ErrorAction Stop).MitigationOptions
        $third = if ($m -is [byte[]]) { $m[2] } else { [int](([uint64]$m -shr 16) -band 0xFF) }
        if (($third -band 3) -eq 2) { Add-Warn 'random placement off' 'Bottom-up ASLR is switched off for all programs, and the game then closes at its start. Turn it back on: Windows Security, App and browser control, Exploit protection, System settings.' }
    } catch {}
    try {
        Add-Type -Namespace VIciousCheck -Name Cpu -MemberDefinition '[DllImport("kernel32.dll")] public static extern bool IsProcessorFeaturePresent(uint feature);'
        # 40: PF_AVX2_INSTRUCTIONS_AVAILABLE.
        if (-not [VIciousCheck.Cpu]::IsProcessorFeaturePresent(40)) { Add-Warn 'no AVX2' 'This CPU has no AVX2: the game is built for it and closes at start.' }
    } catch {}
    try {
        if (Test-Path -LiteralPath $logFile) {
            # Only the log's top (the line comes within its first hundred), read with the file left free to be
            # moved: Play moves last-run.log aside as it starts, and a whole read of a long log held it.
            $bar = $null
            $f = New-Object IO.FileStream($logFile, 'Open', 'Read', 'ReadWrite, Delete')
            try {
                $r = New-Object IO.StreamReader($f, [Text.Encoding]::UTF8)
                for ($i = 0; $i -lt 2000 -and $null -ne ($l = $r.ReadLine()); $i++) {
                    if ($l -match 'GPU upload heaps \(Resizable BAR.*supported=(true|false)') { $bar = $Matches[1]; break }
                }
            } finally { $f.Dispose() }
            if ($bar -eq 'false') { Add-Warn 'Resizable BAR off' 'Resizable BAR is off (the last run found no GPU upload heaps): turned on in the BIOS, the card takes the game''s uploads directly.' }
        }
    } catch {}
    try {
        $drive = [IO.Path]::GetPathRoot([IO.Path]::GetFullPath($cacheDir))
        $free = [Math]::Floor((New-Object IO.DriveInfo $drive).AvailableFreeSpace / 1GB)
        $name = $drive.TrimEnd('\')
        if ($free -lt 20) { Add-Warn "$name nearly full" "The cache drive ($name) has $free GB free: the translated shaders, the built pipelines and the decoded store need room." }
        $disk = Get-Partition -DriveLetter $drive.Substring(0, 1) -ErrorAction Stop | Get-Disk -ErrorAction Stop
        $media = (Get-PhysicalDisk -ErrorAction Stop | Where-Object { $_.DeviceId -eq [string]$disk.Number } | Select-Object -First 1).MediaType
        if ($media -eq 'HDD') { Add-Warn "$name is a hard drive" "The cache drive ($name) is a hard drive: loads and first sights stall on it; an SSD is far faster." }
        $its = if ($gameDir) { [IO.Path]::GetPathRoot($gameDir) }
        if ($its -and $its -ne $drive) {
            $disk = Get-Partition -DriveLetter $its.Substring(0, 1) -ErrorAction Stop | Get-Disk -ErrorAction Stop
            if ((Get-PhysicalDisk -ErrorAction Stop | Where-Object { $_.DeviceId -eq [string]$disk.Number } | Select-Object -First 1).MediaType -eq 'HDD') {
                Add-Warn 'game on a hard drive' "The game's folder is on a hard drive ($($its.TrimEnd('\'))): textures come late and the picture stops for seconds. Move it to an SSD."
            }
        }
    } catch {}
    try {
        # Memory below its rated speed: its profile is off in the BIOS. (A laptop's cannot be changed.)
        if ((Get-CimInstance Win32_ComputerSystem -ErrorAction Stop).PCSystemType -ne 2) {
            $slow = @(Get-CimInstance Win32_PhysicalMemory -ErrorAction Stop | Where-Object { $_.ConfiguredClockSpeed -and $_.Speed -and $_.ConfiguredClockSpeed -lt 0.9 * $_.Speed }) | Select-Object -First 1
            if ($slow) { Add-Warn 'memory below its speed' "The memory runs at $($slow.ConfiguredClockSpeed) MT/s and is made for $($slow.Speed): turn on its profile (XMP or EXPO) in the BIOS for a few fps more." }
        }
    } catch {}
    try {
        $card = Get-CimInstance Win32_VideoController -ErrorAction Stop | Where-Object { $_.Name -match 'GeForce|RTX|Radeon RX|Arc' } | Select-Object -First 1
        if ($card -and $card.DriverDate -lt (Get-Date).AddMonths(-12)) { Add-Warn 'old graphics driver' "The driver of the $($card.Name) is from $($card.DriverDate.ToString('MMMM yyyy', [Globalization.CultureInfo]::InvariantCulture)): install a newer one from the card's maker." }
    } catch {}
    try {
        $hooks = @{ RTSS = 'RivaTuner'; Overwolf = 'Overwolf'; fraps = 'Fraps'; bdcam = 'Bandicam'; SpecialKUI = 'Special K' }
        $open = @(Get-Process -Name @($hooks.Keys) -ErrorAction SilentlyContinue | ForEach-Object { $hooks[$_.Name] } | Select-Object -Unique)
        if ($open.Count) { Add-Warn "$($open -join ', ') open" "$($open -join ' and ') draws into the game's picture. If the game closes or flickers, close it first." }
    } catch {}
    try {
        $dev = (Get-ItemProperty -LiteralPath 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\AppModelUnlock' -Name AllowDevelopmentWithoutDevLicense -ErrorAction Stop).AllowDevelopmentWithoutDevLicense
    } catch { $dev = 0 }
    if ($dev -ne 1) { Add-Warn 'Developer Mode off' 'Developer Mode is off: the graphics driver keeps its background shader work running beside the game (Settings, System, For developers).' }
    try {
        $cs = Get-CimInstance Win32_ComputerSystem -ErrorAction Stop
        $os = Get-CimInstance Win32_OperatingSystem -ErrorAction Stop
        # The RAM fitted (what Windows states is less: the processor's graphics keep a part of it).
        $ram = $cs.TotalPhysicalMemory / 1GB
        $fitted = (Get-CimInstance Win32_PhysicalMemory -ErrorAction SilentlyContinue | Measure-Object Capacity -Sum).Sum / 1GB
        $has = [Math]::Round([Math]::Max($ram, $fitted))
        if ($has -lt 16) { Add-Warn "$has GB of RAM" "This PC has $has GB of RAM. The game alone holds up to 9 GB of it, on top of Windows and everything else open: below 16 GB it stutters while Windows moves memory to the drive, and can close." }
        # TotalVirtualMemorySize: the commit limit (RAM + page file), in KB.
        $limit = $os.TotalVirtualMemorySize / 1MB
        $set = @{}
        if (-not $cs.AutomaticManagedPagefile) { foreach ($s in @(Get-CimInstance Win32_PageFileSetting -ErrorAction Stop)) { $set["$($s.Name)".Substring(0, 1).ToUpper()] = [int]$s.MaximumSize } }
        $files = @(Get-CimInstance Win32_PageFileUsage -ErrorAction Stop | ForEach-Object {
            $l = "$($_.Name)".Substring(0, 1).ToUpper()
            @{ drive = $l; now = [double]$_.AllocatedBaseSize; most = [double]$set[$l] }
        })
        $drives = @{}
        foreach ($p in $files) { $i = New-Object IO.DriveInfo "$($p.drive):\"; $drives[$p.drive] = @{ size = $i.TotalSize / 1GB; free = $i.AvailableFreeSpace / 1GB } }
        $reach = & ([scriptblock]::Create($memoryReach)) $ram $limit $files $drives
        if ($reach -lt 48) {
            $how = if ($cs.AutomaticManagedPagefile -and $files.Count) { "Windows sizes the page file itself, but its drive ($($files[0].drive):) has no room for it to grow: free some space there" } else { 'A page file of 32768-65536 MB fixes it (System, Advanced system settings, Performance, Virtual memory)' }
            Add-Warn "memory limit $reach GB" "Windows' memory limit (RAM + page file) goes to $reach GB on this PC. When it runs out the game closes: a PC with 37 GB ran out while the world loaded. $how."
        }
    } catch {}
    , $say.ToArray()
}
function Start-PcChecks {
    if ((Get-LauncherSetting 'pc_checks') -eq 'off') { return }
    $ps = [PowerShell]::Create()
    [void]$ps.AddScript($pcChecks).AddArgument((Get-GameUserDir 'VICIOUS_CACHE_DIR' 'cache' 'cache')).AddArgument((Join-Path $root 'logs\last-run.log')).AddArgument("$memoryReach").
        AddArgument((Join-Path (Get-ExeDir) 'vicious.exe')).AddArgument("$(Get-GameDir)").AddArgument($launcherNumber)
    $script:pcc = @{ ps = $ps; job = $ps.BeginInvoke() }
    $t = New-Object Windows.Threading.DispatcherTimer
    $t.Interval = [TimeSpan]::FromMilliseconds(300)
    $t.Add_Tick({
        $c = $script:pcc
        if (-not $c.job.IsCompleted) { return }
        $this.Stop()
        $found = @()
        try { $found = @($c.ps.EndInvoke($c.job) | ForEach-Object { $_ }) } catch {}
        $c.ps.Dispose()
        $found = @($found | Where-Object { $_ -is [object[]] -and $_.Count -eq 2 })
        foreach ($s in $found) { if ($s[0] -eq 'screen shape') { Add-OwnSizes $s[1] } }
        $found = @($found | Where-Object { $_[0] -ne 'screen shape' })
        # (Mammoth leafs hunger for administrator: then no grunt over it.)
        if ((Get-LauncherSetting 'largepages') -eq 'on') { $found = @($found | Where-Object { $_[0] -ne 'run as administrator' }) }
        if (-not $found.Count) { return }
        $ui.TxtWarn.Text = "$([char]0x26A0) PC check: " + (($found | ForEach-Object { $_[0] }) -join " $([char]0x00B7) ")
        $ui.TxtWarn.ToolTip = ($found | ForEach-Object { $_[1] }) -join "`n`n"
        $ui.TxtWarn.Visibility = 'Visible'
    })
    $t.Start()
}

# The copies of the saves (picks.ps1, made by launch.ps1 before each start), each with a button that puts it back.
function Show-SavesPage {
    $saves = Get-GameUserDir 'VICIOUS_DATA_DIR' 'saves' 'data'
    $rows = @(Get-SaveCopies $saves | ForEach-Object {
        $last = @([IO.Directory]::GetFiles($_, '*', 'AllDirectories')) | ForEach-Object { [IO.File]::GetLastWriteTime($_) } | Sort-Object | Select-Object -Last 1
        $made = [DateTime]::ParseExact((Split-Path -Leaf $_), 'yyyy-MM-dd HH-mm-ss', [Globalization.CultureInfo]::InvariantCulture)
        @{ text = $made.ToString('d MMMM yyyy, HH:mm', [Globalization.CultureInfo]::InvariantCulture); tag = $_
           more = $(if ($last) { "last saved $($last.ToString('d MMMM, HH:mm', [Globalization.CultureInfo]::InvariantCulture))" }) }
    })
    $text = if ($rows.Count) { "Before each start your saves are copied here if they changed; the $saveCopies newest copies stay. Putting one back keeps what you have now as a copy too." }
        else { 'No copies yet. Before each start your saves are copied here if they changed.' }
    Show-ListPage 'SAVES' $text $saves $rows 'Put back' { param($copy) Restore-FromPage $copy }
}
function Restore-FromPage([string]$copy) {
    if (Get-Process vicious -ErrorAction SilentlyContinue) { [void][Windows.MessageBox]::Show($win, 'Close the game first.', 'Saves'); return }
    $ask = "Put the saves of $(Split-Path -Leaf $copy) back?`n`nWhat you have now is kept as a copy and can be put back the same way."
    if ([Windows.MessageBox]::Show($win, $ask, 'Saves', 'YesNo', 'Warning', 'No') -ne 'Yes') { return }
    try { Restore-SaveCopy (Get-GameUserDir 'VICIOUS_DATA_DIR' 'saves' 'data') $copy; $ui.TxtStatus.Text = "The saves of $(Split-Path -Leaf $copy) are back." }
    catch { [void][Windows.MessageBox]::Show($win, "Could not put them back: $(Hide-Home $_.Exception.Message)", 'Saves', 'OK', 'Error') }
    Show-SavesPage
}
# The settings in one file: every pick, quality setting, switch and key (Save-SettingsZip, Restore-SettingsZip in picks.ps1).
function Get-SettingsFiles { @{ launch = $here; game = $gameSettings.file } }
function Save-SettingsFromPage {
    Add-Type -AssemblyName System.Windows.Forms
    $d = New-Object Windows.Forms.SaveFileDialog
    $d.FileName = "VIcious settings $(Get-Date -Format 'yyyy-MM-dd').zip"; $d.Filter = 'Settings (*.zip)|*.zip'
    if ($d.ShowDialog() -ne 'OK') { return }
    try { $n = Save-SettingsZip $d.FileName (Get-SettingsFiles); $ui.TxtListText.Text = "Your settings are in $(Split-Path -Leaf $d.FileName) ($n files)." }
    catch { $ui.TxtListText.Text = "The settings could not be saved: $(Hide-Home $_.Exception.Message)" }
}
function Restore-SettingsFromPage {
    if (Get-Process vicious -ErrorAction SilentlyContinue) { [void][Windows.MessageBox]::Show($win, 'Close the game first.', 'Settings'); return }
    Add-Type -AssemblyName System.Windows.Forms
    $d = New-Object Windows.Forms.OpenFileDialog
    $d.Filter = 'Settings (*.zip)|*.zip'
    $kept = Join-Path $here 'settings-kept'
    if (Test-Path -LiteralPath $kept) { $d.InitialDirectory = $kept }
    if ($d.ShowDialog() -ne 'OK') { return }
    $ask = "Use the settings in $(Split-Path -Leaf $d.FileName)?`n`nYour own are kept in launch\settings-kept and can be taken back the same way. The memory limits stay this PC's. The launcher opens again."
    if ([Windows.MessageBox]::Show($win, $ask, 'Settings', 'YesNo', 'Question', 'No') -ne 'Yes') { return }
    try {
        New-Item -ItemType Directory -Force $kept | Out-Null
        [void](Save-SettingsZip (Join-Path $kept "$(Get-Date -Format 'yyyy-MM-dd HH-mm-ss').zip") (Get-SettingsFiles))
        [void](Restore-SettingsZip $d.FileName (Get-SettingsFiles))
    } catch { $ui.TxtListText.Text = "The settings could not be read: $(Hide-Home $_.Exception.Message)"; return }
    $starter = Join-Path $root 'VIcious Cycle.exe'
    if (Test-Path -LiteralPath $starter) { Start-Process -FilePath $starter -WorkingDirectory $root }
    $win.Close()
}
$ui.BtnSaves.Add_Click({
    Show-SavesPage
    Add-ListButton 'Settings to a file' 'Every pick, quality setting, switch and key in one file, to keep or to give to someone.' { Save-SettingsFromPage }
    Add-ListButton 'Settings from a file' 'Takes over the settings in such a file. Your own are kept first.' { Restore-SettingsFromPage }
})
# The mods folder (picks.ps1), each file with a button that switches it on or off.
function Show-ModsPage {
    $rows = @(Get-Mods $root $here | ForEach-Object {
        $more = if ($_.on) { 'On' } elseif ($_.changed) { 'Off: the file is not the one you switched on' } else { 'Off' }
        @{ text = $_.name; more = "$more   $([char]0x00B7)   $([Math]::Max(1, [long]($_.bytes / 1KB))) KB"; tag = $_.name; button = $(if ($_.on) { 'Switch off' } else { 'Switch on' }) }
    })
    $text = if ($rows.Count) { 'Loaded at the start of the game, in the order of their names. A file that changes is off until you switch it on again.' }
        else { 'No mods yet. Put .asi or .dll files into the mods folder, then open this page again.' }
    Show-ListPage 'MODS' $text (Get-ModFolder $root) $rows 'Switch on' { param($name) Switch-ModFromPage $name }
}
function Switch-ModFromPage([string]$name) {
    $mod = Get-Mods $root $here | Where-Object { $_.name -eq $name } | Select-Object -First 1
    if ($mod -and -not $mod.on) {
        $ask = "Switch on $name?`n`nA mod is a program made by someone else. It runs inside the game with the same rights as anything you start yourself: it can read, change and delete your files. It can also stop the game or damage a save.`n`nSwitch on only what you trust."
        if ([Windows.MessageBox]::Show($win, $ask, 'Mods', 'YesNo', 'Warning', 'No') -ne 'Yes') { return }
    }
    if ($mod) {
        try { Set-Mod $root $here $name (-not $mod.on) }
        catch { [void][Windows.MessageBox]::Show($win, "Could not change it: $(Hide-Home $_.Exception.Message)", 'Mods', 'OK', 'Error') }
    }
    Show-ModsPage
}
$ui.BtnMods.Add_Click({ Show-ModsPage })
# Folders of the cache renamed at once, then deleted by a background process with no window, with what an
# earlier time left. How many were renamed.
function Clear-CacheFolders([string]$cache, [string[]]$parts, [string]$title) {
    $old = @(Get-ChildItem -LiteralPath $cache, (Join-Path $cache 'pipelines') -Directory -Filter '*.wiped-*' -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName })
    $stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
    $gone = @($old)
    try { foreach ($p in $parts) { Rename-Item -LiteralPath $p -NewName "$(Split-Path -Leaf $p).wiped-$stamp"; $gone += "$p.wiped-$stamp" } }
    catch { [void][Windows.MessageBox]::Show($win, "Could not empty it: $(Hide-Home $_.Exception.Message)`n`nClose the game and try again.", $title, 'OK', 'Error') }
    foreach ($g in $gone) {
        $si = New-Object Diagnostics.ProcessStartInfo (Join-Path $env:WINDIR 'System32\cmd.exe'), "/d /c rd /s /q `"$g`""
        $si.UseShellExecute = $false; $si.CreateNoWindow = $true; [void][Diagnostics.Process]::Start($si)
    }
    $gone.Count - $old.Count
}
# Wipe: the translated shaders (cache\shaders) and the built pipelines (cache\pipelines\blobs); the pipeline
# lists, saves and settings stay.
function Clear-Shaders {
    $cache = Get-GameUserDir 'VICIOUS_CACHE_DIR' 'cache' 'cache'
    $parts = @((Join-Path $cache 'shaders'), (Join-Path $cache 'pipelines\blobs')) | Where-Object { Test-Path -LiteralPath $_ }
    $old = @(Get-ChildItem -LiteralPath $cache, (Join-Path $cache 'pipelines') -Directory -Filter '*.wiped-*' -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName })
    if (-not $parts -and -not $old) { [void][Windows.MessageBox]::Show($win, 'The shader cache is already empty.', 'VIcious Cycle'); return }
    $ask = "Wipe the shader cache?`n`nThis deletes every translated shader and built pipeline in`n$cache`n`nThe next Play or Prewarm makes them all again, which takes a long time. Your saves, settings and the game's pipeline lists stay."
    if ([Windows.MessageBox]::Show($win, (Hide-Home $ask), 'Wipe shader cache', 'YesNo', 'Warning', 'No') -ne 'Yes') { return }
    if ((Clear-CacheFolders $cache $parts 'Wipe shader cache') -gt 0) { $ui.TxtStatus.Text = 'Shader cache wiped. The next Play or Prewarm makes it again.' }
}
$ui.BtnWipe.Add_Click({ Clear-Shaders })
# How much each folder of this program takes, counted behind the window; the saves' copies are shown, never offered.
$countFolders = {
    param($folders)
    foreach ($f in $folders) {
        [long]$n = 0
        foreach ($d in $f.paths) { if ([IO.Directory]::Exists($d)) { try { foreach ($x in (New-Object IO.DirectoryInfo $d).EnumerateFiles('*', 'AllDirectories')) { $n += $x.Length } } catch {} } }
        , @($f.key, $n)
    }
}
function Get-SizedFolders {
    $cache = Get-GameUserDir 'VICIOUS_CACHE_DIR' 'cache' 'cache'
    @(
        @{ key = 'shaders'; empty = $true; paths = @((Join-Path $cache 'shaders'), (Join-Path $cache 'pipelines\blobs')); text = 'Prepared shaders'; more = 'Emptied, the next Play or Prewarm makes them all again.' }
        @{ key = 'textures'; empty = $true; paths = @(Join-Path $cache 'dstorage'); text = 'Prepared textures'; more = 'Emptied, they are made again while you play, with some stutter at first.' }
        @{ key = 'logs'; empty = $true; paths = @((Join-Path $root 'logs\runs'), (Join-Path $root 'logs\capture')); text = 'Logs of past runs'; more = 'Emptied, the last two stay.' }
        @{ key = 'saves'; empty = $false; paths = @(Join-Path $root 'saves-kept'); text = 'Copies of your saves'; more = "The $saveCopies newest stay; older ones go by themselves." }
        @{ key = 'own'; empty = $false; paths = @((Join-Path $root 'screenshots'), (Join-Path $root 'reports')); text = 'Screenshots and reports'; more = 'Yours to keep or to delete in their folder.' }
        @{ key = 'driver'; empty = $false; paths = @((Join-Path $env:LOCALAPPDATA 'NVIDIA\DXCache'), (Join-Path $env:USERPROFILE 'AppData\LocalLow\NVIDIA\PerDriverVersion\DXCache'), (Join-Path $env:LOCALAPPDATA 'AMD\DxCache'), (Join-Path $env:LOCALAPPDATA 'AMD\DxcCache'))
           text = 'The graphics driver''s finished shaders'; more = 'All your games share these. Leave them: without them the next start of each game compiles again.' }
    )
}
function Show-SizesPage([hashtable]$sizes) {
    $rows = @(Get-SizedFolders | ForEach-Object {
        $size = if (-not $sizes) { 'counting' } elseif ($sizes[$_.key] -ge 1GB) { '{0:0.0} GB' -f ($sizes[$_.key] / 1GB) } else { '{0:0} MB' -f ($sizes[$_.key] / 1MB) }
        @{ text = "$($_.text): $size"; more = $_.more; tag = $(if ($sizes -and $_.empty -and $sizes[$_.key] -gt 0) { $_.key }) }
    })
    Show-ListPage 'FOLDER SIZES' 'What this program and your graphics driver keep on your drive. Your saves are not touched here.' $root $rows 'Empty' { param($key) Clear-FromPage $key }
    if ($sizes) { return }
    $ps = [PowerShell]::Create()
    [void]$ps.AddScript($countFolders).AddArgument((Get-SizedFolders))
    $script:counted = @{ ps = $ps; job = $ps.BeginInvoke() }
    $t = New-Object Windows.Threading.DispatcherTimer
    $t.Interval = [TimeSpan]::FromMilliseconds(200); $t.Tag = $script:counted
    $t.Add_Tick({
        $c = $this.Tag
        if (-not $c.job.IsCompleted) { return }
        $this.Stop()
        $sizes = @{}
        try { foreach ($r in $c.ps.EndInvoke($c.job)) { $sizes[$r[0]] = [long]$r[1] } } catch {}
        $c.ps.Dispose()
        if ($c -eq $script:counted -and $ui.ListPage.Visibility -eq 'Visible' -and $ui.TxtListHead.Text -eq 'FOLDER SIZES') { Show-SizesPage $sizes }
    })
    $t.Start()
}
# An update from a zip (update.ps1), and the versions kept from the last two.
function Show-UpdatePage {
    $kept = @(Get-Kept); $n = 0
    $rows = @($kept | ForEach-Object {
        $lines = @([IO.File]::ReadAllLines((Join-Path $_.FullName 'files.txt')) | Where-Object { $_ })
        @{ text = "Before the update of $($_.Name.Substring(0, 10)), $($_.Name.Substring(11, 5).Replace('-', ':'))"; more = "$($lines.Count) files were changed or added"; tag = $(if ($n++ -eq 0) { $_.FullName }) }
    })
    Show-ListPage 'UPDATE' 'Pick the zip of a newer version. Your saves, settings, prepared shaders and logs are left alone. The files it replaces are kept, for the last two updates.' (Join-Path $root 'update-kept') $rows 'Put it back' { param($kept) Undo-FromPage $kept }
    Add-ListButton 'Pick the zip' 'Shows what would change before anything does.' { Update-FromPage }
}
function Open-Again([string]$text) {
    [void][Windows.MessageBox]::Show($win, "$text`n`nThe launcher opens again now.", 'Update')
    $starter = Join-Path $root 'VIcious Cycle.exe'
    if ([IO.File]::Exists($starter)) { Start-Process -FilePath $starter -WorkingDirectory $root }
    $win.Close()
}
function Update-FromPage {
    if (Get-Process vicious -ErrorAction SilentlyContinue) { [void][Windows.MessageBox]::Show($win, 'Close the game first.', 'Update'); return }
    $d = New-Object Microsoft.Win32.OpenFileDialog
    $d.Filter = 'Zip files (*.zip)|*.zip'; $d.Title = 'Pick the zip of the newer version'
    if (-not $d.ShowDialog($win)) { return }
    try {
        $win.Cursor = [Windows.Input.Cursors]::Wait
        try { $plan = Get-UpdatePlan $d.FileName } finally { $win.Cursor = $null }
        if (-not $plan.files.Count) { [void][Windows.MessageBox]::Show($win, 'Nothing in this zip differs from what you have.', 'Update'); return }
        $new = @($plan.files | Where-Object { $_.new }).Count
        $ask = "$($plan.files.Count - $new) files change and $new are added; $($plan.same) are the same already."
        $exe = Get-Item -LiteralPath (Join-Path (Get-ExeDir) 'vicious.exe') -ErrorAction SilentlyContinue
        if ($plan.made -and $exe) {
            $ask += "`n`nThe zip's build is of $($plan.made.ToString('yyyy-MM-dd HH:mm')), yours of $($exe.LastWriteTime.ToString('yyyy-MM-dd HH:mm'))."
            if ($plan.made -lt $exe.LastWriteTime.AddMinutes(-1)) { $ask += ' The zip is the older one.' }
        }
        if ([Windows.MessageBox]::Show($win, "$ask`n`nUpdate now?", 'Update', 'YesNo', 'Question', 'No') -ne 'Yes') { return }
        $win.Cursor = [Windows.Input.Cursors]::Wait
        try { [void](Invoke-Update $plan) } finally { $win.Cursor = $null }
    } catch { [void][Windows.MessageBox]::Show($win, "Not updated: $(Hide-Home $_.Exception.Message)", 'Update', 'OK', 'Error'); return }
    Open-Again 'Updated.'
}
function Undo-FromPage([string]$kept) {
    if (Get-Process vicious -ErrorAction SilentlyContinue) { [void][Windows.MessageBox]::Show($win, 'Close the game first.', 'Update'); return }
    if ([Windows.MessageBox]::Show($win, 'Put the files from before that update back? Your saves and settings stay as they are.', 'Update', 'YesNo', 'Question', 'No') -ne 'Yes') { return }
    try { Undo-Update $kept } catch { [void][Windows.MessageBox]::Show($win, "Could not put them back: $(Hide-Home $_.Exception.Message)", 'Update', 'OK', 'Error'); return }
    Open-Again 'The version from before is back.'
}
function Clear-FromPage([string]$key) {
    if (Get-Process vicious -ErrorAction SilentlyContinue) { [void][Windows.MessageBox]::Show($win, 'Close the game first.', 'Folder sizes'); return }
    if ($key -eq 'shaders') { Clear-Shaders; Show-SizesPage; return }
    $ask = if ($key -eq 'textures') { "Empty the prepared textures?`n`nThey are made again while you play, which can stutter at first and takes the same room again." } else { "Delete the logs of your past runs?`n`nThe last two stay, for a report." }
    if ([Windows.MessageBox]::Show($win, $ask, 'Folder sizes', 'YesNo', 'Warning', 'No') -ne 'Yes') { return }
    if ($key -eq 'textures') {
        $cache = Get-GameUserDir 'VICIOUS_CACHE_DIR' 'cache' 'cache'
        [void](Clear-CacheFolders $cache @(@(Join-Path $cache 'dstorage') | Where-Object { Test-Path -LiteralPath $_ }) 'Folder sizes')
    } elseif ($key -eq 'logs') {
        $files = @(Get-ChildItem -LiteralPath (Join-Path $root 'logs\runs') -File -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending | Select-Object -Skip 2)
        $files += @(Get-ChildItem -LiteralPath (Join-Path $root 'logs\capture') -File -ErrorAction SilentlyContinue)
        foreach ($f in $files) { try { [IO.File]::Delete($f.FullName) } catch {} }
    }
    Show-SizesPage
}
# Antivirus exclusion: Holes Defender scans each bark scroll Prepare scratches into winter store, that slows Prepare
# down. Winter store's data bundles (no chants in them) can walked off out of scans; Holes grunts for for
# administrator rights to heap on or to remove that. Launcher grunts for one time, before anything is knapped, and
# remembers echo (wish 'defender': on, asleep, no, empty paw) and for which winter store ('defenderat': tribe that moved
# its cave is grunted at anew); Defender exclusion nub it any sun time.
function Get-ExclusionFolders {
    $cache = Get-GameUserDir 'VICIOUS_CACHE_DIR' 'cache' 'cache'
    foreach ($sub in 'shaders', 'pipelines', 'dstorage', 'images') {
        $p = [IO.Path]::GetFullPath((Join-Path $cache $sub))
        New-Item -ItemType Directory -Force -Path $p -ErrorAction SilentlyContinue | Out-Null
        $p
    }
}
function Get-ExclusionMark {
    $sha = [Security.Cryptography.SHA1]::Create()
    $all = ((Get-ExclusionFolders) -join '|').ToLowerInvariant()
    -join ($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($all))[0..5] | ForEach-Object { $_.ToString('x2') })
}
function Set-DefenderWish([string]$v) { Set-LauncherSetting 'defender' $v; Set-LauncherSetting 'defenderat' (Get-ExclusionMark) }
# Whether Windows Defender is the antivirus at work here: true, false, or $null when Windows does not say.
function Test-DefenderActive {
    try { $s = Get-MpComputerStatus -ErrorAction Stop; return [bool]($s.AMServiceEnabled -and $s.RealTimeProtectionEnabled) }
    catch { return $null }
}
function Show-DefenderButton {
    if ((Get-LauncherSetting 'defender') -eq 'on') { $ui.BtnDefender.Content = 'Remove Defender exclusion' }
    else { $ui.BtnDefender.Content = 'Defender exclusion' }
}
# Adds the exclusion, or takes it away when `$on` says it is there. Not added: 'no' is kept, so nothing asks again.
function Switch-DefenderExclusion([bool]$on) {
    $folders = @(Get-ExclusionFolders)
    # A path passed to the elevated PowerShell in single quotes: one holding a quote or a shell character is not passed.
    if (@($folders | Where-Object { $_ -match '[''"`$;&|<>%^*?\[\]\u2018-\u201F]' -or $_.StartsWith('\\') }).Count) {
        [void][Windows.MessageBox]::Show($win, (Hide-Home "The cache folder's path has characters that cannot be passed safely:`n$($folders[0])"), 'VIcious Cycle', 'OK', 'Error')
        if (-not $on) { Set-DefenderWish 'no' }
        return
    }
    $verb = if ($on) { 'Remove-MpPreference' } else { 'Add-MpPreference' }
    $script = "`$ErrorActionPreference='Stop';try{" + (($folders | ForEach-Object { "$verb -ExclusionPath '$_'" }) -join ';') + "}catch{exit 1};exit 0"
    $encoded = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($script))
    $shell = Join-Path $env:WINDIR 'System32\WindowsPowerShell\v1.0\powershell.exe'
    try {
        $p = Start-Process -FilePath $shell -ArgumentList "-NoProfile -NonInteractive -WindowStyle Hidden -EncodedCommand $encoded" `
            -Verb RunAs -WindowStyle Hidden -Wait -PassThru -ErrorAction Stop
    } catch {
        if (-not $on) { Set-DefenderWish 'no' }
        $ui.TxtStatus.Text = 'Antivirus exclusion not changed: administrator rights were not given.'; return
    }
    if ($p.ExitCode -ne 0) {
        if (-not $on) { Set-DefenderWish 'no' }
        $ui.TxtStatus.Text = 'Antivirus exclusion not changed: Windows refused it.'; return
    }
    Set-DefenderWish $(if ($on) { 'off' } else { 'on' })
    Show-DefenderButton
    $ui.TxtStatus.Text = if ($on) { 'Antivirus exclusion removed: Windows Defender scans the shader cache again.' }
                         else { 'Antivirus exclusion active: Windows Defender leaves the shader cache alone, so Prepare runs faster.' }
}
function Test-DefenderOwed {
    if ($script:defenderMute) { return $false }
    if (Get-LauncherSetting 'defender') {
        # (Echo from before caves were told apart counts for this one.)
        $at = Get-LauncherSetting 'defenderat'
        if (-not $at) { Set-LauncherSetting 'defenderat' (Get-ExclusionMark); return $false }
        if ($at -eq (Get-ExclusionMark)) { return $false }
    }
    $active = Test-DefenderActive
    # (Holes howls nothing: grunted for anew next dawn.)
    if ($null -eq $active) { $script:defenderMute = $true; return $false }
    if (-not $active) { Set-DefenderWish 'none'; return $false }
    $true
}
$ui.BtnDefender.Add_Click({
    $on = (Get-LauncherSetting 'defender') -eq 'on'
    if (-not $on -and (Test-DefenderActive) -eq $false) {
        [void][Windows.MessageBox]::Show($win, 'Windows Defender is not the antivirus at work on this PC: there is nothing to exclude in it.', 'VIcious Cycle'); return
    }
    Switch-DefenderExclusion $on
})
Show-DefenderButton
# NVIDIA driver settings: `vicious nvprofile` puts settings into this game's own NVIDIA driver profile, a
# larger shader heap and an unlimited shader cache, and Resizable BAR where Windows has no such way itself; writing them needs administrator rights. The launcher asks
# once, the first time it opens on an NVIDIA card, and remembers the answer (setting 'nvidia': on, no, none);
# the NVIDIA settings button does it any time.
function Test-NvidiaCard {
    try { return [bool]@(Get-CimInstance Win32_VideoController -ErrorAction Stop | Where-Object { $_.Name -match 'NVIDIA' }).Count }
    catch { return $false }
}
function Invoke-NvidiaSettings {
    $exe = Join-Path $root "build\$(Get-BuildName (Get-Pick $ui.CmbBuild))\vicious.exe"
    if (-not (Test-Path -LiteralPath $exe)) { $ui.TxtStatus.Text = 'NVIDIA settings: VIcious Cycle is not built yet.'; return }
    try {
        $p = Start-Process -FilePath $exe -ArgumentList 'nvprofile' -Verb RunAs -WindowStyle Hidden -Wait -PassThru -ErrorAction Stop
    } catch { Set-LauncherSetting 'nvidia' 'no'; $ui.TxtStatus.Text = 'NVIDIA settings not set: administrator rights were not given.'; return }
    switch ($p.ExitCode) {
        0 { Set-LauncherSetting 'nvidia' 'on'; $ui.TxtStatus.Text = 'NVIDIA settings set for this game: a larger shader heap and an unlimited shader cache.' }
        3 { Set-LauncherSetting 'nvidia' 'none'; $ui.TxtStatus.Text = 'NVIDIA settings: no NVIDIA driver here, nothing to set.' }
        default { Set-LauncherSetting 'nvidia' 'no'; $ui.TxtStatus.Text = "NVIDIA settings not set (exit $($p.ExitCode))." }
    }
}
$script:nvidiaCard = Test-NvidiaCard
if (-not $script:nvidiaCard) { $ui.BtnNvidia.Visibility = 'Collapsed' }
$ui.BtnNvidia.Add_Click({ Invoke-NvidiaSettings })
# Mammoth leafs: `vicious largepages` howls out if good paw for them is in man's grip (exit 0: yes; 4: just when woken as
# administrator; 5: no), and with `on` or `off` and man's tribe tag, woken as administrator, gives it or grabs it away. It
# counts from man's next sign in. Echo remembered: wish 'largepages' (on, off, no, empty paw).
function Invoke-LargePages([string]$how) {
    $exe = Join-Path $root "build\$(Get-BuildName (Get-Pick $ui.CmbBuild))\vicious.exe"
    if (-not (Test-Path -LiteralPath $exe)) { return 9 }
    if (-not $how) { return (Start-Process -FilePath $exe -ArgumentList 'largepages' -WindowStyle Hidden -Wait -PassThru).ExitCode }
    $who = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
    try { return (Start-Process -FilePath $exe -ArgumentList "largepages $how $who" -Verb RunAs -WindowStyle Hidden -Wait -PassThru -ErrorAction Stop).ExitCode }
    catch { return 8 }
}
function Show-LargeButton { $ui.BtnLarge.Content = if ((Get-LauncherSetting 'largepages') -eq 'on') { 'Remove 2 MB pages' } else { '2 MB pages' } }
function Switch-LargePages([bool]$on) {
    $code = Invoke-LargePages $(if ($on) { 'off' } else { 'on' })
    if ($code -ne 0) {
        if (-not $on) { Set-LauncherSetting 'largepages' 'no' }
        $ui.TxtStatus.Text = "2 MB pages not changed: $(switch ($code) { 8 { 'administrator rights were not given' } 9 { 'VIcious Cycle is not built yet' } default { 'Windows refused it' } })."
        return
    }
    Set-LauncherSetting 'largepages' $(if ($on) { 'off' } else { 'on' })
    Show-LargeButton
    $ui.TxtStatus.Text = if ($on) { '2 MB pages removed. It counts after you sign out of Windows and back in.' }
                         else { "2 MB pages set. It counts after you sign out of Windows and back in$(if (Test-AdminAccount) { ' and VIcious Cycle.exe runs as administrator: right-click it, Properties, Compatibility, tick Run this program as an administrator, Apply, then open the launcher again' })." }
}
# If so man's account is one of administrators (woken plain or not).
function Test-AdminAccount {
    try { [bool]([Security.Principal.WindowsIdentity]::GetCurrent().Claims | Where-Object { $_.Value -eq 'S-1-5-32-544' }) } catch { $false }
}
function Test-LargeOwed {
    if (Get-LauncherSetting 'largepages') { return $false }
    # (Held already, by man's own hand: nothing to ask.)
    if ((Invoke-LargePages '') -ne 5) { return $false }
    $true
}
$ui.BtnLarge.Add_Click({ Switch-LargePages ((Get-LauncherSetting 'largepages') -eq 'on') })
Show-LargeButton

# What this Camp can be given before head spell compile: each with its why, and man says yes or skips it. Setup points at
# them leaf by leaf; whoever has setup behind him is asked each one time before compile. `owed`: not asked yet, and of use
# on this rock.
$asks = @(
    @{ name = 'Windows Defender'; key = 'defender'; owed = { Test-DefenderOwed }
       fits = { (Test-DefenderActive) -eq $true }
       short = 'leaves four folders of VIcious Cycle''s cache out of its scans (shaders, pipelines, dstorage, images). Files in them are no longer scanned; everything else is, as before.'
       head = 'Leave the shader cache out of Windows Defender''s scans?'
       why = "Before the first start your graphics card compiles tens of thousands of shaders. Each one is written to the disk and read back, and Defender's real-time protection opens every one of those files to scan it. That makes the compile take longer.`n`n" +
             "Yes: Defender leaves out four folders of VIcious Cycle's cache: shaders, pipelines, dstorage and images. Windows asks for administrator rights once.`n" +
             "What you give up: files in those four folders are no longer scanned. The program itself, your game and everything else on this PC are scanned as before.`n" +
             "Skip: everything works the same, compiling only takes longer.`n`n" +
             "The Defender exclusion button on the Tools page adds or removes it any time."
       yes = { Switch-DefenderExclusion $false }; no = { Set-DefenderWish 'no' } }
    @{ name = 'NVIDIA driver'; key = 'nvidia'; owed = { $script:nvidiaCard -and -not (Get-LauncherSetting 'nvidia') }
       fits = { $script:nvidiaCard }
       short = 'this game gets a larger shader heap, an unlimited shader cache on the disk, and Resizable BAR where Windows does not do it by itself. No other game changes.'
       head = 'Give this game its own NVIDIA driver settings?'
       why = "The driver sets aside a fixed amount of memory for compiled shaders and limits their cache on the disk. This game has far more shaders than those limits are made for. When the memory for them runs out, the driver can drop the graphics card in the middle of play, and the game closes.`n`n" +
             "Yes: this game's own driver profile gets a larger shader heap and an unlimited shader cache, so compiled shaders stay on the disk. Where Windows does not let the processor write into the card's memory by itself, Resizable BAR is switched on for this game too. Windows asks for administrator rights once.`n" +
             "What you give up: some disk space for the shader cache. No other game changes.`n" +
             "Skip: the driver's defaults stay, and the card can be lost after a while in play.`n`n" +
             "The NVIDIA profile button on the Tools page sets it any time."
       yes = { Invoke-NvidiaSettings }; no = { Set-LauncherSetting 'nvidia' 'no' } }
    @{ name = '2 MB pages'; key = 'largepages'; owed = { Test-LargeOwed }
       fits = { (Invoke-LargePages '') -eq 5 }
       short = 'your account gets the right "Lock pages in memory". It counts after you sign out of Windows and back in. 1.6 to 2.3 GB of the game''s memory then stays in RAM.'
       head = 'Use 2 MB pages for the game''s memory?'
       why = "Windows normally hands out memory in pages of 4 KB. The processor keeps a short list of where those pages are, and a game this size uses more pages than fit on it, so it often has to look one up. A 2 MB page covers the same memory as 512 small ones, so there is less to look up. The gain is small: a little on foot in the city, none while driving.`n`n" +
             "Yes: Windows asks for administrator rights once and gives your account the right `"Lock pages in memory`". It counts after you sign out of Windows and back in. While the game runs, 1.6 GB (Series S) to 2.3 GB (Series X) of its memory stays in RAM.`n" +
             $(if (Test-AdminAccount) { "`nThen, on your administrator account:`n" +
                "1. Right-click VIcious Cycle.exe, Properties.`n" +
                "2. Compatibility tab.`n" +
                "3. Tick `"Run this program as an administrator`", Apply.`n" +
                "4. Relaunch the launcher.`n`n" } else { '' }) +
             "Skip: the game uses 4 KB pages, as it does now.`n`n" +
             "The 2 MB pages button on the Tools page turns it on or off any time."
       yes = { Switch-LargePages $false }; no = { Set-LauncherSetting 'largepages' 'no' } }
)
function Request-Owed {
    foreach ($a in $asks) {
        if (-not (& $a.owed)) { continue }
        if ([Windows.MessageBox]::Show($win, "$($a.head)`n`n$($a.why.Replace("`nSkip: ", "`nNo: "))", $a.name, 'YesNo', 'Question', 'Yes') -eq 'Yes') { & $a.yes }
        else { & $a.no; $ui.TxtStatus.Text = "$($a.name): skipped. The Tools page sets it any time." }
    }
}
$ui.BtnClose.Add_Click({ $win.Close() })
$ui.BtnMin.Add_Click({ $win.WindowState = 'Minimized' })
$ui.TitleBar.Add_MouseLeftButtonDown({ $win.DragMove() })

# ------------------------------------------------------------------ first-time setup
$setup = @{ step = 0; asks = @(); at = 0; note = '' }
function Show-Step {
    $ui.SetupAlt.Visibility = 'Collapsed'
    $ui.SetupNext.IsEnabled = $true
    switch ($setup.step) {
        0 {
            $ui.TxtStep.Text = 'Step 1 of 5: your game'
            $g = Get-GameDir
            if ($g) {
                $ui.TxtSetupHead.Text = 'Your game:'
                $ui.TxtSetupBody.Text = "$(Hide-Home $g)`n`nIf that is not the one, pick another."
                $ui.SetupAlt.Content = 'Pick another'; $ui.SetupAlt.Visibility = 'Visible'; $ui.SetupNext.Content = 'Next'
            } else {
                $ui.TxtSetupHead.Text = 'Where is your game?'
                $ui.TxtSetupBody.Text = 'Pick game_scarlett_master.exe in the folder of your own game dump.'
                $ui.SetupNext.Content = 'Browse...'
            }
        }
        1 {
            $ui.TxtStep.Text = 'Step 2 of 5: VIcious Cycle itself'
            if ($builds) {
                $ui.TxtSetupHead.Text = 'VIcious Cycle is ready.'
                $ui.TxtSetupBody.Text = ''
                $ui.SetupNext.Content = 'Next'
            } else {
                $ui.TxtSetupHead.Text = 'VIcious Cycle is not built yet.'
                $ui.TxtSetupBody.Text = 'Build it once (Build.cmd), then press Check again.'
                $ui.SetupNext.Content = 'Check again'
            }
        }
        2 {
            $ui.TxtStep.Text = 'Step 3 of 5: settings'
            $ui.TxtSetupHead.Text = 'Choose your settings on the right of the main screen. You can change them any time.'
            $ui.TxtSetupBody.Text = ''
            $ui.SetupNext.Content = 'Use these'
        }
        3 {
            $a = $setup.asks[$setup.at]
            $ui.TxtStep.Text = "Step 4 of 5: Windows and driver, $($setup.at + 1) of $($setup.asks.Count): $($a.name)"
            $ui.TxtSetupHead.Text = $a.head
            $ui.TxtSetupBody.Text = $(if ($setup.note) { "$($setup.note)`n`n" }) + $a.why
            $ui.SetupAlt.Content = 'Skip'; $ui.SetupAlt.Visibility = 'Visible'; $ui.SetupNext.Content = 'Yes, set it'
        }
        4 {
            $ui.TxtStep.Text = 'Step 5 of 5: shaders'
            $ui.TxtSetupHead.Text = 'Prepare the shaders now? (recommended)'
            $ui.TxtSetupBody.Text = $(if ($setup.note) { "$($setup.note)`n`n" }) + 'Your graphics card builds them once, so the game runs smooth from the start. The first time takes a while; a short chase keeps you company on the way.'
            $ui.SetupAlt.Content = 'Later'; $ui.SetupAlt.Visibility = 'Visible'; $ui.SetupNext.Content = 'Prepare now'
        }
        5 {
            $ui.TxtStep.Text = 'Done'
            $ui.TxtSetupHead.Text = "You're set. Press PLAY to start."
            $ui.TxtSetupBody.Text = $(if ($setup.note) { "$($setup.note)`n`n" }) + 'Each start passes through a short loading screen first.'
            $ui.SetupNext.Content = 'Go to the launcher'
        }
        6 {
            $ui.TxtStep.Text = 'Step 4 of 5: Windows, driver and shaders'
            $ui.TxtSetupHead.Text = 'Run everything now?'
            $n = 0
            $lines = @($setup.asks | ForEach-Object { $n++; "$n. $($_.name): $($_.short)" }) + "$($n + 1). Shaders: your graphics card builds them once, so the game runs smooth from the start. The first time takes a while."
            $ui.TxtSetupBody.Text = "One after another, with the settings you picked:`n`n$($lines -join "`n`n")`n`nWindows asks for administrator rights for each step but the shaders. The Tools page changes each of them any time."
            $ui.SetupAlt.Content = 'One by one'; $ui.SetupAlt.Visibility = 'Visible'; $ui.SetupNext.Content = 'Run all'
        }
    }
}
# On to next ask of setup, or behind last one to shaders.
function Step-Ask { $setup.at++; if ($setup.at -ge $setup.asks.Count) { $setup.step = 4 }; Show-Step }
# (Grunted for by hand: all that fits this rock, said no to before or not, and set once more where it is on.)
function Start-Asks {
    $setup.asks = @($asks | Where-Object { & $_.fits }); $setup.at = 0; $setup.note = ''
    $setup.step = $(if ($setup.asks.Count) { 6 } else { 4 }); Show-Step
}
function Start-SetupShaders {
    $ui.SetupNext.IsEnabled = $false; $ui.SetupAlt.Visibility = 'Collapsed'
    Save-Picks
    Start-Launch 'prepare' { param($code, $msg) $setup.step = 5; Show-Step; if ($msg -or $code -ne 0) { $ui.TxtSetupBody.Text = $(if ($setup.note) { "$($setup.note)`n`n" }) + "Prepare stopped: $(if ($msg) { Hide-Home $msg } else { "exit $code, see logs\prepare.log" }). It runs again before the game starts." } }
}
# All asks one behind other, each with own word of how it went, then spells.
function Start-All {
    $ui.SetupNext.IsEnabled = $false; $ui.SetupAlt.Visibility = 'Collapsed'
    $said = @(foreach ($a in $setup.asks) { $ui.TxtStatus.Text = ''; & $a.yes; if ($ui.TxtStatus.Text) { $ui.TxtStatus.Text } })
    $setup.note = $said -join "`n`n"
    $ui.TxtSetupHead.Text = 'Now the shaders.'; $ui.TxtSetupBody.Text = $setup.note
    Start-SetupShaders
}
$ui.SetupAlt.Add_Click({
    if ($setup.step -eq 0) { if (Browse-Game) { Show-Step } }
    elseif ($setup.step -eq 3) { & $setup.asks[$setup.at].no; $setup.note = "$($setup.asks[$setup.at].name): skipped."; Step-Ask }
    elseif ($setup.step -eq 4) { $setup.step = 5; Show-Step }
    elseif ($setup.step -eq 6) { $setup.step = 3; Show-Step }
})
$ui.SetupNext.Add_Click({
    switch ($setup.step) {
        0 { if (-not (Get-GameDir)) { if (Browse-Game) { Show-Step }; return }; $setup.step = 1; Show-Step }
        1 { if ($builds) { $setup.step = 2 }; Show-Step }
        2 { Save-Picks; Start-Asks }
        3 { $ui.TxtStatus.Text = ''; & $setup.asks[$setup.at].yes; $setup.note = $ui.TxtStatus.Text; Step-Ask }
        4 { Start-SetupShaders }
        6 { Start-All }
        5 { Set-LauncherSetting 'setup' 'done'; $ui.Setup.Visibility = 'Collapsed'; Load-GameSettings; $ui.TxtStatus.Text = "Game: $(Hide-Home (Get-GameDir))" }
    }
})
# (Big beast found and build there: straight to all steps at one time.)
$ui.BtnSetup.Add_Click({
    $ui.Setup.Visibility = 'Visible'
    if ((Get-GameDir) -and $builds) { Start-Asks } else { $setup.step = 0; Show-Step }
})

# ------------------------------------------------------------------ the landscape, the splashes, the ride
# The landscape's measures (the same as in loading\make\scene.ps1): the horizon, the stretch the ripples repeat
# after, the stretch the road repeats while the game gets ready and its drawbridge's hinge, where it
# ends. Once the road has stopped, the hinge is at hingeAt on screen. The snake's head is shown headScale of the
# window's units to one of the drawing's pixels. The backdrop is dimmed under the launcher.
$land = @{ horizon = 429.6; wavesSlide = 420.0; period = 1152.0; hinge = 2420.0; hingeAt = 470.0
    headScale = 1.1; dim = 0.5 }
$land.scrollEnd = $land.hinge - $land.hingeAt
function Get-Bitmap([string]$path) {
    if (-not (Test-Path -LiteralPath $path)) { return $null }
    $b = New-Object Windows.Media.Imaging.BitmapImage
    $b.BeginInit(); $b.CacheOption = 'OnLoad'; $b.UriSource = New-Object Uri $path; $b.EndInit(); $b.Freeze()
    $b
}
$logoBmp = Get-Bitmap $logoFile
$softBmp = Get-Bitmap (Join-Path $root 'loading\logo-soft.png')
if (-not $softBmp) { $softBmp = $logoBmp }
$ui.LogoSoft.Source = $softBmp
$sceneDir = Join-Path $root 'loading\scene'
$ui.SceneSea.Source = Get-Bitmap (Join-Path $sceneDir 'sea.png')
$ui.SceneWaves.Source = Get-Bitmap (Join-Path $sceneDir 'waves.png')
$ui.SceneFar.Source = Get-Bitmap (Join-Path $sceneDir 'far.png')
$ui.SceneRoad.Source = Get-Bitmap (Join-Path $sceneDir 'road.png')
# The logo apart (its snake sinks at the end of the ride, its boulder stays as the sun), and the snake's head at the
# road's end, its size and its mouth's middle from head.txt (picture pixels, and those to one of the drawing's).
$ui.LogoSnake.Source = Get-Bitmap (Join-Path $root 'loading\logo-snake.png')
$ui.LogoSun.Source = Get-Bitmap (Join-Path $root 'loading\logo-sun.png')
$land.split = [bool]($ui.LogoSnake.Source -and $ui.LogoSun.Source)
$headBmp = Get-Bitmap (Join-Path $sceneDir 'head.png')
$ui.Head.Source = $headBmp
$land.mouth = @(0.0, 0.0)
if ($headBmp) {
    $hd = @("$(Get-Content -LiteralPath (Join-Path $sceneDir 'head.txt') -TotalCount 1 -ErrorAction SilentlyContinue)".Trim() -split '\s+')
    $per = if ($hd.Count -ge 3) { [double]$hd[2] } else { 2.0 }
    $k = $land.headScale / $per
    $ui.Head.Width = $headBmp.PixelWidth * $k; $ui.Head.Height = $headBmp.PixelHeight * $k
    if ($hd.Count -ge 2) { $land.mouth = @(([double]$hd[0] * $k), ([double]$hd[1] * $k)) }
}

function Get-Tween([double]$from, [double]$to, [int]$ms, [int]$delay = 0, [string]$mode = 'EaseInOut') {
    $a = New-Object Windows.Media.Animation.DoubleAnimation($from, $to, [Windows.Duration][TimeSpan]::FromMilliseconds($ms))
    $e = New-Object Windows.Media.Animation.CubicEase; $e.EasingMode = $mode; $a.EasingFunction = $e
    if ($delay -gt 0) { $a.BeginTime = [TimeSpan]::FromMilliseconds($delay) }
    $a
}
$opacityProp = [Windows.UIElement]::OpacityProperty
$xProp = [Windows.Media.TranslateTransform]::XProperty
$yProp = [Windows.Media.TranslateTransform]::YProperty
function Set-At($el, [double]$x, [double]$y) { [Windows.Controls.Canvas]::SetLeft($el, $x); [Windows.Controls.Canvas]::SetTop($el, $y) }
function Get-Clamp([double]$v) { [Math]::Max(0.0, [Math]::Min(1.0, $v)) }
function Get-Smooth([double]$v) { $v = Get-Clamp $v; $v * $v * (3 - 2 * $v) }

# One frame clock for everything that moves frame by frame (the landing, the ride, the drops and rings); it
# stops when nothing does. Drops fly and fall (into the water they leave a small ring); rings spread on the
# water and fade.
$fx = @{ timer = $null; clock = [Diagnostics.Stopwatch]::StartNew(); last = 0.0; drops = @(); rings = @(); rnd = New-Object Random; brushes = @{} }
foreach ($i in 1..90) { $e = New-Object Windows.Shapes.Ellipse; $e.Visibility = 'Collapsed'; [void]$ui.FxDrops.Children.Add($e); $fx.drops += @{ el = $e; on = $false } }
foreach ($i in 1..28) { $e = New-Object Windows.Shapes.Ellipse; $e.Visibility = 'Collapsed'; [void]$ui.FxRipples.Children.Add($e); $fx.rings += @{ el = $e; on = $false } }
function Get-Brush([string]$hex) {
    if (-not $fx.brushes[$hex]) { $b = New-Object Windows.Media.SolidColorBrush ([Windows.Media.ColorConverter]::ConvertFromString($hex)); $b.Freeze(); $fx.brushes[$hex] = $b }
    $fx.brushes[$hex]
}
function Add-Drop([double]$x, [double]$y, [double]$vx, [double]$vy, [double]$size, [string]$color, [double]$gravity, [double]$life, [double]$water, [bool]$ring) {
    foreach ($d in $fx.drops) {
        if ($d.on) { continue }
        $d.on = $true; $d.x = $x; $d.y = $y; $d.vx = $vx; $d.vy = $vy; $d.g = $gravity; $d.age = 0.0; $d.life = $life; $d.water = $water; $d.ring = $ring
        $d.size = $size; $d.el.Width = $size; $d.el.Height = $size; $d.el.Fill = Get-Brush $color; $d.el.Opacity = 1; $d.el.Visibility = 'Visible'
        Set-At $d.el ($x - $size / 2) ($y - $size / 2)
        Start-Fx; return
    }
}
function Add-Ring([double]$cx, [double]$cy, [double]$r0, [double]$speed, [double]$flat, [double]$life, [double]$delay, [double]$alpha) {
    foreach ($r in $fx.rings) {
        if ($r.on) { continue }
        $r.on = $true; $r.cx = $cx; $r.cy = $cy; $r.r = $r0; $r.v = $speed; $r.flat = $flat; $r.life = $life; $r.age = -$delay; $r.alpha = $alpha
        $r.el.Stroke = Get-Brush '#BFF4FF'; $r.el.Visibility = 'Collapsed'
        Start-Fx; return
    }
}
function Start-Fx {
    if (-not $fx.timer) {
        $t = New-Object Windows.Threading.DispatcherTimer
        $t.Interval = [TimeSpan]::FromMilliseconds(15)
        $t.Add_Tick({ Step-Fx })
        $fx.timer = $t
    }
    if (-not $fx.timer.IsEnabled) { $fx.last = $fx.clock.Elapsed.TotalSeconds; $fx.timer.Start() }
}
function Step-Fx {
    $now = $fx.clock.Elapsed.TotalSeconds
    $dt = [Math]::Min(0.05, $now - $fx.last); $fx.last = $now
    $busy = $false
    if ($landing.on) { Step-Landing $now; $busy = $true }
    if ($ride.on) { Step-Ride $now $dt; $busy = $true }
    if ($egg.on) { Step-Egg $now $dt; $busy = $true }
    foreach ($d in $fx.drops) {
        if (-not $d.on) { continue }
        $busy = $true
        $d.age += $dt; $d.vy += $d.g * $dt; $d.x += $d.vx * $dt; $d.y += $d.vy * $dt
        $wet = $d.vy -gt 0 -and $d.y -ge $d.water
        if ($wet -or $d.age -ge $d.life) {
            if ($wet -and $d.ring) { Add-Ring $d.x ($d.water + 1) 1 24 0.3 0.8 0 0.55 }
            $d.on = $false; $d.el.Visibility = 'Collapsed'; continue
        }
        Set-At $d.el ($d.x - $d.size / 2) ($d.y - $d.size / 2)
        $d.el.Opacity = 1 - $d.age / $d.life
    }
    foreach ($r in $fx.rings) {
        if (-not $r.on) { continue }
        $busy = $true
        $r.age += $dt
        if ($r.age -lt 0) { continue }
        if ($r.age -ge $r.life) { $r.on = $false; $r.el.Visibility = 'Collapsed'; continue }
        $r.r += $r.v * $dt
        $e = $r.el; $e.Visibility = 'Visible'
        $e.Width = 2 * $r.r; $e.Height = [Math]::Max(1, 2 * $r.r * $r.flat)
        Set-At $e ($r.cx - $r.r) ($r.cy - $r.r * $r.flat)
        $k = $r.age / $r.life
        $e.Opacity = $r.alpha * (1 - $k) * [Math]::Min(1, $r.age / 0.15)
        $e.StrokeThickness = 0.6 + 2 * (1 - $k)
    }
    if (-not $busy) { $fx.timer.Stop() }
}
# A splash where something big meets the water at ($cx, $wy), $half wide: white and pink drops thrown up and
# out (each leaving a small ring where it falls back), then rings spreading away and dissipating.
function Add-Splash([double]$cx, [double]$wy, [double]$half, [int]$drops, [double]$power, [double]$ringFrom, [double]$ringSpeed, [double]$flat, [int]$rings, [double]$ringLife) {
    $rnd = $fx.rnd
    for ($i = 0; $i -lt $drops; $i++) {
        $x = $cx + ($rnd.NextDouble() * 2 - 1) * $half
        $edge = [Math]::Abs($x - $cx) / $half
        $vy = -(0.35 + 0.65 * $rnd.NextDouble()) * $power * (0.55 + 0.6 * $edge)
        $vx = ($x - $cx) / $half * $power * (0.25 + 0.5 * $rnd.NextDouble())
        $col = if ($rnd.Next(5) -eq 0) { '#FF8FC8' } elseif ($rnd.Next(3) -eq 0) { '#9FF5FF' } else { '#EAFBFF' }
        Add-Drop $x ($wy - 1) $vx $vy (1.8 + 3 * $rnd.NextDouble()) $col 760 3 $wy ($rnd.Next(2) -eq 0)
    }
    for ($i = 0; $i -lt $rings; $i++) { Add-Ring $cx ($wy + 1) $ringFrom ($ringSpeed * (1 + 0.12 * $i)) $flat $ringLife (0.3 * $i) 0.85 }
}

# ------------------------------------------------------------------ the sun's glitter
# Glints on the water inside the sun's cone (the sea picture keeps only a faint trace of them, loading\make\Road.cs):
# each flashes up for under a second at a random place in the cone, stretching a little and drifting with the
# water's ripples, then shows up somewhere else. Its rows are spaced as the sea's (closer toward the horizon), the
# cone widens toward the viewer, gold near the horizon, then coral, then pink. WPF plays each glint's animations;
# the timer only places new ones, and rests while the window is minimized, the landscape is not up or the game runs.
$glint = @{ sunX = 958 / 2 + 96 * (320 / 454.0); rows = @(); pool = @(); rnd = New-Object Random; timer = $null
    clock = [Diagnostics.Stopwatch]::StartNew(); last = 0.0; owed = 0.0; wx = 0.0; rate = 150.0
    brushes = @(); lives = @(); stretches = @() }
# The rows (the sea picture's, at twice the size): y below the horizon, depth d (0 at the horizon, 1 at the
# bottom), the cone's half width there, the glints' thickness and colour band. Made in a block of its own, so its
# names stay out of the script's.
& {
    $yh2 = $land.horizon * 2; $h2 = 688 * 2
    for ($y = $yh2 + 3; $y -lt $h2; $y += 5 + ($y - $yh2) * 0.025) {
        $d = ($y - $yh2) / ($h2 - $yh2)
        $glint.rows += @{ y = ($y - $yh2) / 2; d = $d; half = 5 + 60 * $d; thick = [Math]::Max(1.0, 0.8 + 1.2 * $d)
            band = [int][Math]::Min(7, [Math]::Floor($d * 8)) }
    }
    for ($b = 0; $b -lt 8; $b++) {
        $d = ($b + 0.5) / 8
        $rgb = if ($d -lt 0.35) { 242, 182, 72 } elseif ($d -lt 0.7) { 236, 112, 84 } else { 214, 52, 132 }
        $c = [Windows.Media.Color]::FromArgb([byte](235 * (1 - $d * 0.7)), [byte]$rgb[0], [byte]$rgb[1], [byte]$rgb[2])
        $br = New-Object Windows.Media.SolidColorBrush $c; $br.Freeze(); $glint.brushes += $br
    }
    # A glint's life: up fast, a moment bright, then gone; it widens as it goes.
    foreach ($life in 0.3, 0.4, 0.5, 0.65, 0.8, 1.0) {
        $span = New-Object Windows.Duration ([TimeSpan]::FromSeconds($life))
        $a = New-Object Windows.Media.Animation.DoubleAnimationUsingKeyFrames
        $a.Duration = $span
        foreach ($k in @(@(0.0, 0.0), @(0.22, 1.0), @(0.6, 0.8), @(1.0, 0.0))) {
            $at = [Windows.Media.Animation.KeyTime]::FromPercent($k[0])
            [void]$a.KeyFrames.Add((New-Object Windows.Media.Animation.LinearDoubleKeyFrame ([double]$k[1]), $at))
        }
        $a.Freeze(); $glint.lives += $a
        $w = New-Object Windows.Media.Animation.DoubleAnimation (0.55, 1.1, $span); $w.Freeze(); $glint.stretches += $w
    }
    foreach ($i in 1..140) {
        $e = New-Object Windows.Shapes.Rectangle
        $e.Opacity = 0; $e.IsHitTestVisible = $false; $e.RenderTransformOrigin = New-Object Windows.Point (0.5, 0.5)
        $size = New-Object Windows.Media.ScaleTransform; $move = New-Object Windows.Media.TranslateTransform
        $tg = New-Object Windows.Media.TransformGroup; $tg.Children.Add($size); $tg.Children.Add($move); $e.RenderTransform = $tg
        [void]$ui.Glitter.Children.Add($e)
        $glint.pool += @{ el = $e; size = $size; move = $move; until = 0.0 }
    }
}
# $n new glints, wherever one has ended; $v is how fast the ripples drift now (window units a second).
function Add-Glints([int]$n, [double]$now, [double]$v) {
    $r = $glint.rnd
    foreach ($g in $glint.pool) {
        if ($n -le 0) { return }
        if ($g.until -gt $now) { continue }
        $row = $glint.rows[$r.Next($glint.rows.Count)]
        $len = $row.half * (0.15 + 0.35 * $r.NextDouble())
        $x = $glint.sunX + ($r.NextDouble() * 2 - 1) * $row.half
        $li = $r.Next($glint.lives.Count)
        $life = $glint.lives[$li].Duration.TimeSpan.TotalSeconds
        $e = $g.el
        $e.Width = $len; $e.Height = $row.thick; $e.RadiusX = $row.thick / 2; $e.RadiusY = $row.thick / 2
        $e.Fill = $glint.brushes[$row.band]
        [Windows.Controls.Canvas]::SetLeft($e, $x - $len / 2); [Windows.Controls.Canvas]::SetTop($e, $row.y - $row.thick / 2)
        $dx = ($v + ($r.NextDouble() * 2 - 1) * 3) * $life
        $drift = New-Object Windows.Media.Animation.DoubleAnimation (0.0, $dx, (New-Object Windows.Duration ([TimeSpan]::FromSeconds($life))))
        $drift.Freeze()
        $g.move.BeginAnimation([Windows.Media.TranslateTransform]::XProperty, $drift)
        $g.size.BeginAnimation([Windows.Media.ScaleTransform]::ScaleXProperty, $glint.stretches[$li])
        $e.BeginAnimation([Windows.UIElement]::OpacityProperty, $glint.lives[$li])
        $g.until = $now + $life
        $n--
    }
}
function Step-Glints {
    $now = $glint.clock.Elapsed.TotalSeconds
    $dt = [Math]::Min(0.2, $now - $glint.last); $glint.last = $now
    $playing = $script:run -and $script:run.kind -eq 'game' -and -not $script:run.proc.HasExited -and $ride.over
    if ($win.WindowState -eq 'Minimized' -or $ui.Land.Opacity -le 0 -or $playing) { $glint.owed = 0.0; return }
    $wx = $ui.SceneWaves.RenderTransform.Children[1].X
    $v = if ($dt -gt 0) { ($wx - $glint.wx) / $dt } else { 0.0 }
    $glint.wx = $wx
    $glint.owed += $glint.rate * $dt
    $n = [int][Math]::Floor($glint.owed); $glint.owed -= $n
    if ($n -gt 0) { Add-Glints $n $now ([Math]::Max(-15.0, [Math]::Min(15.0, $v))) }
}
function Start-Glints {
    if ($glint.timer -or $glint.rows.Count -eq 0) { return }
    $t = New-Object Windows.Threading.DispatcherTimer
    $t.Interval = [TimeSpan]::FromMilliseconds(50)
    $t.Add_Tick({ Step-Glints })
    $glint.timer = $t
    $glint.last = $glint.clock.Elapsed.TotalSeconds
    $t.Start()
}

# ------------------------------------------------------------------ the opening: the name, the logo's intro, the landing
# The name materializes and fades (about 5 s); the logo's intro plays in the middle (loading\intro, 60 frames a
# second: a 6 rises out of the ripples of humming water, is struck seven times and flows open into the ouroboros,
# which spins after its own tail and settles as the logo);
# then the logo lifts a little, its disc fading into the window, the landscape comes up round it, and it drops
# into the sea with a splash whose rings spread away; it stays there, behind the landscape, the boulder the
# setting sun, and the launcher fades in over it. A click or a key skips to the end.
$introDir = Join-Path $root 'loading\intro'
$intro = @{ running = $true; frames = @(); timer = $null; sb = $null; clock = $null; drawn = $null; shown = -1; pool = $null }
$ahead = [hashtable]::Synchronized(@{ files = @(); ready = @(); shown = -1; stop = $true })
$landing = @{ on = $false; t0 = 0.0; splashed = $false; behind = $false; menu = $false }
function Finish-Opening {
    if (-not $intro.running) { return }
    $intro.running = $false; $landing.on = $false
    Stop-IntroFrames
    if ($intro.sb) { $intro.sb.Stop() }
    foreach ($el in $ui.Main, $ui.Splash, $ui.Backdrop, $ui.IntroWrap) { $el.BeginAnimation($opacityProp, $null) }
    $ui.Splash.Visibility = 'Collapsed'
    [Windows.Controls.Panel]::SetZIndex($ui.Backdrop.Parent, 0)
    $ui.Backdrop.Opacity = $land.dim
    $ui.IntroWrap.Opacity = 1; $ui.IntroWrap.RenderTransform.Y = 0; $ui.IntroWrap.Effect.Opacity = 0.12
    $ui.Intro.Opacity = 0; $ui.LogoSoft.Opacity = 1; $ui.Intro.Source = $null
    # (Pictures the opening showed hold some 300 MB until the runtime tidies up, which nothing here makes it do.)
    [void]$win.Dispatcher.BeginInvoke([Action]{ [GC]::Collect(); [GC]::WaitForPendingFinalizers(); [GC]::Collect() }, [Windows.Threading.DispatcherPriority]::ApplicationIdle)
    $ui.Land.Opacity = 1; $ui.SceneFar.RenderTransform.Y = 0
    $ui.Main.Opacity = 1; $ui.Main.IsHitTestVisible = $true
    # Setup on a first start: no setup done here, and no game folder or no picks yet.
    if ((Get-LauncherSetting 'setup') -ne 'done' -and (-not (Get-GameDir) -or -not (Test-Path -LiteralPath $lastFile))) {
        $setup.step = 0; $ui.Setup.Visibility = 'Visible'; Show-Step
    } else {
        # Man with setup behind him: what he was not asked yet, each one time.
        Request-Owed
    }
}
# Three helpers decode the frames up to a second ahead of the one shown, from the moment the name comes in, so the
# window's own thread only has to show them.
function Start-IntroFrames {
    $intro.frames = @(Get-ChildItem -LiteralPath $introDir -Filter '*.jpg' -ErrorAction SilentlyContinue | Sort-Object Name | ForEach-Object { $_.FullName })
    if (-not $intro.frames.Count) { return }
    $ahead.files = $intro.frames; $ahead.ready = New-Object object[] $intro.frames.Count; $ahead.shown = -1; $ahead.stop = $false
    $intro.pool = [runspacefactory]::CreateRunspacePool(1, 3); $intro.pool.Open()
    foreach ($w in 0..2) {
        $ps = [powershell]::Create(); $ps.RunspacePool = $intro.pool
        [void]$ps.AddScript({
            param($ahead, $from)
            for ($i = $from; $i -lt $ahead.files.Count -and -not $ahead.stop; $i += 3) {
                while ($i - $ahead.shown -gt 60 -and -not $ahead.stop) { [Threading.Thread]::Sleep(4) }
                if ($i -le $ahead.shown) { continue }
                $b = New-Object Windows.Media.Imaging.BitmapImage
                $b.BeginInit(); $b.CreateOptions = 'IgnoreImageCache'; $b.CacheOption = 'OnLoad'; $b.UriSource = New-Object Uri $ahead.files[$i]; $b.EndInit(); $b.Freeze()
                $ahead.ready[$i] = $b
            }
        }).AddArgument($ahead).AddArgument($w)
        [void]$ps.BeginInvoke()
    }
}
function Stop-IntroFrames {
    if ($intro.drawn) { [Windows.Media.CompositionTarget]::remove_Rendering($intro.drawn); $intro.drawn = $null }
    if ($intro.timer) { $intro.timer.Stop() }
    $ahead.stop = $true; $ahead.ready = @()
    if ($intro.pool) { [void]$intro.pool.BeginClose($null, $null); $intro.pool = $null }
}
function Get-IntroFrame([int]$i) {
    $b = New-Object Windows.Media.Imaging.BitmapImage
    $b.BeginInit(); $b.CacheOption = 'OnLoad'; $b.UriSource = New-Object Uri $intro.frames[$i]; $b.EndInit(); $b.Freeze()
    $b
}
function Step-Landing([double]$now) {
    $t = $now - $landing.t0
    $lift = 90.0
    # Up out of the intro's spot, a breath at the top, then down into the sea, a bob after it.
    if ($t -lt 0.6) { $p = $t / 0.6; $off = -$lift * (1 - (1 - $p) * (1 - $p)) }
    elseif ($t -lt 1.0) { $off = -$lift }
    elseif ($t -lt 1.35) { $p = ($t - 1.0) / 0.35; $off = -$lift * (1 - $p * $p) }
    elseif ($t -lt 1.9) { $p = ($t - 1.35) / 0.55; $off = 9 * [Math]::Sin([Math]::PI * $p) * (1 - 0.5 * $p) }
    else { $off = 0.0 }
    $ui.IntroWrap.RenderTransform.Y = $off
    # The intro's last frame (the logo on its disc) gives way to the logo whose disc fades into the window.
    $cf = Get-Clamp ($t / 0.6)
    $ui.Intro.Opacity = 1 - $cf; $ui.LogoSoft.Opacity = $cf
    $ui.IntroWrap.Effect.Opacity = 0.7 - 0.58 * $cf
    $ui.Splash.Opacity = 1 - $cf
    if ($t -ge 0.6 -and -not $landing.behind) { $landing.behind = $true; $ui.Splash.Visibility = 'Collapsed'; [Windows.Controls.Panel]::SetZIndex($ui.Backdrop.Parent, 0) }
    # The landscape comes up round it while it hangs: the sea fades in, the far shore rises.
    $lp = Get-Clamp (($t - 0.35) / 0.6)
    $ui.Land.Opacity = $lp
    $ui.SceneFar.RenderTransform.Y = 120 * (1 - $lp) * (1 - $lp)
    # The ring's foot reaches the water.
    if (-not $landing.splashed -and $t -ge 1.0 -and $off -ge -63) { $landing.splashed = $true; Add-Splash 479 ($land.horizon + 0.5) 150 70 560 150 125 0.2 5 3.4 }
    if ($t -ge 1.9 -and -not $landing.menu) {
        $landing.menu = $true
        $ui.Backdrop.BeginAnimation($opacityProp, (Get-Tween 1 $land.dim 900))
        $a = Get-Tween 0 1 900
        $a.Add_Completed({ Finish-Opening })
        $ui.Main.BeginAnimation($opacityProp, $a)
    }
    if ($t -ge 2.0) { $landing.on = $false }
}
function Start-Landing {
    if (-not $intro.running) { return }
    $ui.IntroWrap.BeginAnimation($opacityProp, $null); $ui.IntroWrap.Opacity = 1
    $landing.on = $true; $landing.t0 = $fx.clock.Elapsed.TotalSeconds; $landing.splashed = $false; $landing.behind = $false; $landing.menu = $false
    Start-Fx
}
# The intro's frames, each at its time (a slow tick skips frames rather than slowing down); without frames, the
# logo itself.
function Step-Intro {
    if (-not $intro.drawn) { return }
    $i = [int][Math]::Floor($intro.clock.Elapsed.TotalSeconds * 60)
    if ($i -ge $intro.frames.Count) { Stop-IntroFrames; $ui.Intro.Source = Get-IntroFrame ($intro.frames.Count - 1); Start-Landing; return }
    if ($i -le $intro.shown) { return }
    $b = $ahead.ready[$i]
    for ($k = $intro.shown; $k -le $i; $k++) { $ahead.ready[$k] = $null }
    $intro.shown = $i; $ahead.shown = $i
    if ($b) { $ui.Intro.Source = $b }
}
function Start-Intro {
    if (-not $intro.running) { return }
    if (-not $intro.frames.Count) {
        $ui.Intro.Source = $logoBmp
        $ui.IntroWrap.BeginAnimation($opacityProp, (Get-Tween 0 1 500))
        $t = New-Object Windows.Threading.DispatcherTimer
        $t.Interval = [TimeSpan]::FromMilliseconds(1200)
        $t.Add_Tick({ $this.Stop(); Start-Landing })
        $intro.timer = $t; $t.Start()
        return
    }
    $ui.Intro.Source = Get-IntroFrame 0
    $intro.shown = 0
    $ui.IntroWrap.BeginAnimation($opacityProp, (Get-Tween 0 1 400))
    # Asked for at every picture the window draws, and by a timer besides, should those come slowly.
    $intro.clock = [Diagnostics.Stopwatch]::StartNew()
    $intro.drawn = [EventHandler]{ Step-Intro }
    $t = New-Object Windows.Threading.DispatcherTimer
    $t.Interval = [TimeSpan]::FromMilliseconds(8)
    $t.Add_Tick({ Step-Intro })
    $intro.timer = $t; $t.Start()
    [Windows.Media.CompositionTarget]::add_Rendering($intro.drawn)
}

# ------------------------------------------------------------------ the ride while the game gets ready
# The launcher fades out and the landscape comes up to full; the road slides in at the bottom and two riders on a
# sport bike come in with two police cars on their tail. The road rolls by under them, the same stretch over and
# over while the game gets ready (the count, the time left and a bar at the top), the sea's ripples sliding by
# slower. Once it is ready the logo's snake sinks into the sea, its boulder staying as the sun, and the road runs on
# to its end: a drawbridge's leaf standing open over the water, the snake's head waiting past it with its mouth open.
# The riders ride up the leaf and jump into the mouth, the police brake and swerve to a stop, and the head sinks with
# a splash; the game starts (the launcher minimizes, if it is set to). When the run ends, the launcher comes back and
# the snake rises again behind the sun.
$ride = @{ on = $false }
$leafTipX = $land.hingeAt + 64 * [Math]::Cos(40 * [Math]::PI / 180); $leafTipY = 628 - 64 * [Math]::Sin(40 * [Math]::PI / 180)
# The jump off the leaf's tip (window units a second, and its fall), and the moment of it at which the bike is in
# the middle of the mouth: the head stands there.
$jump = @{ vx = 377.0; vy = -316.0; fall = 450.0; inMouth = 0.24 }
$jump.mouthX = $leafTipX + $jump.vx * $jump.inMouth
$jump.mouthY = $leafTipY + $jump.vy * $jump.inMouth + $jump.fall * $jump.inMouth * $jump.inMouth - 19
$land.headLeft = $jump.mouthX - $land.mouth[0]; $land.headTop = $jump.mouthY - $land.mouth[1]
function Set-Cop($cop, [double]$x, [double]$rot, [double]$t) {
    Set-At $cop $x (603 + 0.5 * [Math]::Sin($t * 14))
    $cop.RenderTransform.Angle = $rot
}
# The logo whole, or apart: its snake (with Sisyphus) and its boulder laid over each other.
function Set-LogoSplit([bool]$split) {
    $tr = $ui.LogoSnake.RenderTransform
    $tr.BeginAnimation($yProp, $null); $tr.Y = 0
    $ui.LogoSnake.Opacity = [int]$split; $ui.LogoSun.Opacity = [int]$split; $ui.LogoSoft.Opacity = [int](-not $split)
}
# After the ride the snake rises again behind the sun, rings spreading where it comes out of the sea.
function Start-Rise {
    if ($ui.LogoSnake.Opacity -eq 0) { return }
    $tr = $ui.LogoSnake.RenderTransform
    if ($tr.Y -le 0.5) { Set-LogoSplit $false; return }
    $a = Get-Tween $tr.Y 0 1800 300 'EaseOut'
    $a.Add_Completed({ if (-not $ride.on) { Set-LogoSplit $false } })
    $tr.BeginAnimation($yProp, $a)
    for ($i = 0; $i -lt 3; $i++) { Add-Ring 479 ($land.horizon + 1) 130 26 0.1 2.6 (0.4 + 0.5 * $i) 0.6 }
}
function Show-Ride([string]$kind) {
    $r = $ride
    $r.kind = $kind; $r.frac = 0.0; $r.prepared = $false; $r.t0 = $fx.clock.Elapsed.TotalSeconds
    $r.scroll = 0.0; $r.travel = 0.0; $r.v = 0.0; $r.final = $false; $r.sinkAt = $null
    $r.bx = -90.0; $r.c1 = -170.0; $r.c2 = -260.0; $r.finale = $null; $r.over = $false; $r.overAt = 0.0
    $r.ending = $false; $r.failed = $false; $r.closing = $false; $r.sank = $false; $r.puff = 0
    $r.setup = $ui.Setup.Visibility -eq 'Visible'
    if ($r.setup) { $ui.Setup.Visibility = 'Collapsed' }
    $ui.Main.IsHitTestVisible = $false
    $ui.Main.BeginAnimation($opacityProp, (Get-Tween $ui.Main.Opacity 0 350))
    $ui.Backdrop.BeginAnimation($opacityProp, (Get-Tween $ui.Backdrop.Opacity 1 600))
    Set-LogoSplit $false
    $tr = $ui.SceneWaves.RenderTransform.Children[0]; $tr.BeginAnimation($xProp, $null)
    $ui.RoadLayer.RenderTransform.X = 0
    $ui.Leaf.RenderTransform.Angle = -40
    $ui.SigA.Opacity = 0.15; $ui.SigB.Opacity = 0.15
    $ui.HeadWell.Visibility = 'Collapsed'; $ui.Head.RenderTransform.Y = 0; Set-At $ui.Head 2000 $land.headTop
    $ui.Bike.Opacity = 1; $ui.Bike.RenderTransform.Children[0].ScaleX = 1; $ui.Bike.RenderTransform.Children[0].ScaleY = 1; $ui.Bike.RenderTransform.Children[1].Angle = 0
    Set-At $ui.Bike -119 590; Set-Cop $ui.Cop1 -170 0 0; Set-Cop $ui.Cop2 -260 0 0
    $ui.Loading.BeginAnimation($opacityProp, $null); $ui.Loading.Opacity = 1; $ui.Loading.Visibility = 'Visible'
    $ui.RoadClip.RenderTransform.BeginAnimation($yProp, (Get-Tween 160 0 800 200 'EaseOut'))
    $ui.TxtLoad.Text = 'Starting...'; $ui.LoadFill.Width = 0
    $r.on = $true
    Start-Fx
}
function Hide-Ride {
    $r = $ride
    $r.closing = $true
    $a = Get-Tween 1 0 500
    $a.Add_Completed({ if ($ride.closing) { $ride.on = $false; $ui.Loading.Visibility = 'Collapsed' } })
    $ui.Loading.BeginAnimation($opacityProp, $a)
    $ui.Backdrop.BeginAnimation($opacityProp, (Get-Tween 1 $land.dim 700))
    $ui.Main.BeginAnimation($opacityProp, (Get-Tween 0 1 500)); $ui.Main.IsHitTestVisible = $true
    if ($r.setup) { $ui.Setup.Visibility = 'Visible' }
    Start-Rise
}
function Step-Ride([double]$now, [double]$dt) {
    $r = $ride
    $t = $now - $r.t0
    $end = $land.scrollEnd; $h1 = $land.hingeAt
    $by = 628.0; $rot = 0.0
    # Ready: the logo's snake goes down into the sea behind the sun, and the road runs on to its end.
    if ($r.prepared -and -not $r.failed -and $null -eq $r.sinkAt) {
        $r.sinkAt = $t; $r.final = $true
        $ui.HeadWell.Visibility = 'Visible'
        if ($land.split) { Set-LogoSplit $true; Add-Splash 479 ($land.horizon + 0.5) 140 18 170 140 28 0.1 4 3.0 }
    }
    if ($null -ne $r.sinkAt -and $land.split) {
        $p = Get-Clamp (($t - $r.sinkAt) / 1.6)
        $ui.LogoSnake.RenderTransform.Y = 280 * $p * $p * (3 - 2 * $p)
    }
    if ($null -eq $r.finale) {
        # In from the left, then about a third of the way across, the road rolling by under them: the same stretch
        # over and over, then faster on to its end, easing into the stop.
        $spot = 300 + 12 * [Math]::Sin($t * 1.3)
        if ($t -gt 0.6) { if ($r.bx -lt $spot - 2) { $r.bx += 420 * $dt } else { $r.bx = $spot } }
        $want = if ($t -lt 0.7) { 0.0 } elseif ($r.final) { 520.0 } else { 300.0 }
        $r.v += [Math]::Max(-900 * $dt, [Math]::Min(500 * $dt, $want - $r.v))
        $v = $r.v
        if ($r.final) {
            $v = [Math]::Min($v, 40 + [Math]::Sqrt(2800 * [Math]::Max(0.0, $end - $r.scroll)))
            $r.scroll = [Math]::Min($end, $r.scroll + $v * $dt)
            if ($r.scroll -ge $end - 0.5 -and $r.bx -ge 280 -and ($t - $r.sinkAt) -ge 1.6) { $r.finale = $t; $r.fb = $r.bx }
        } else {
            # Back by one stretch once past it and 8 more: the road's first few units differ from the repeat.
            $r.scroll += $v * $dt
            if ($r.scroll -ge $land.period + 8) { $r.scroll -= $land.period }
        }
        $r.travel += $v * $dt
        $g1 = $r.bx - 100 + 8 * [Math]::Sin($t * 2.1); $g2 = $r.bx - 190 + 10 * [Math]::Sin($t * 1.7 + 1)
        $k = [Math]::Min(1.0, $dt * 3); $r.c1 += ($g1 - $r.c1) * $k; $r.c2 += ($g2 - $r.c2) * $k
        Set-Cop $ui.Cop1 $r.c1 0 $t; Set-Cop $ui.Cop2 $r.c2 0 ($t + 1)
        $bx = $r.bx; $by = 628 + 0.7 * [Math]::Sin($t * 19)
    } else {
        $tc = $t - $r.finale
        # On to the leaf, up it, off its tip and into the mouth: gone behind the head as they go in.
        if ($tc -lt 0.7) { $p = $tc / 0.7; $bx = $r.fb + ($h1 - $r.fb) * [Math]::Pow($p, 1.3) }
        elseif ($tc -lt 0.83) { $p = ($tc - 0.7) / 0.13; $bx = $h1 + ($leafTipX - $h1) * $p; $by = 628 + ($leafTipY - 628) * $p; $rot = -40 * [Math]::Min(1, $p * 3) }
        else { $f = $tc - 0.83; $bx = $leafTipX + $jump.vx * $f; $by = $leafTipY + $jump.vy * $f + $jump.fall * $f * $f; $rot = -40 + 120 * $f }
        $gone = Get-Clamp (($tc - 0.83 - $jump.inMouth + 0.06) / 0.1)
        $ui.Bike.Opacity = 1 - $gone
        $ui.Bike.RenderTransform.Children[0].ScaleX = 1 - 0.35 * $gone; $ui.Bike.RenderTransform.Children[0].ScaleY = 1 - 0.35 * $gone
        # A beat, then the head goes down into the sea with a splash.
        $sink = Get-Clamp (($tc - 1.45) / 0.8)
        $ui.Head.RenderTransform.Y = 330 * $sink * $sink
        if ($tc -ge 1.95 -and -not $r.sank) {
            $r.sank = $true
            Add-Splash ($jump.mouthX + 40) 661 85 45 420 40 95 0.25 4 2.4
            Add-Splash ($land.headLeft + $ui.Head.Width * 0.9) 661 30 12 220 20 60 0.25 2 1.6
        }
        # The police brake hard and swerve to a stop before the open bridge, the tyres smoking.
        $k = [Math]::Min(1.0, $dt * 3.2)
        $r.c1 += ($h1 - 92 - $r.c1) * $k; $r.c2 += ($h1 - 178 - $r.c2) * $k
        Set-Cop $ui.Cop1 $r.c1 (12 * [Math]::Sin($tc * 11) * [Math]::Exp(-$tc * 2.2)) $t
        Set-Cop $ui.Cop2 $r.c2 (-10 * [Math]::Sin($tc * 10 + 0.5) * [Math]::Exp(-$tc * 2.0)) $t
        if ($tc -lt 0.9) {
            $r.puff++
            if ($r.puff % 3 -eq 0) {
                foreach ($c in $r.c1, $r.c2) { Add-Drop ($c + 4 + 6 * $fx.rnd.NextDouble()) 626 (-30 - 30 * $fx.rnd.NextDouble()) (-18 - 14 * $fx.rnd.NextDouble()) (6 + 6 * $fx.rnd.NextDouble()) '#9A9AAE' -20 0.8 10000 $false }
            }
        }
        # The game opens its window only once its pipelines are made (about a minute): the text says so,
        # held a few seconds longer than the ride before the launcher leaves the screen.
        if ($tc -ge 1.1 -and $r.kind -eq 'game') { $ui.TxtLoad.Text = 'Starting game (~60s)...' }
        if ($tc -ge $(if ($r.kind -eq 'game') { 5.1 } else { 2.6 }) -and -not $r.over) {
            $r.over = $true; $r.overAt = $t
            if ($r.kind -eq 'game') { Set-RidePriority $false }
            if ($r.kind -eq 'game' -and $ui.ChkMinimize.IsChecked -and $script:run -and -not $script:run.proc.HasExited) {
                Hide-ToTray; $script:run.minimized = $true
            }
        }
    }
    Set-At $ui.Bike ($bx - 29) ($by - 38)
    $ui.Bike.RenderTransform.Children[1].Angle = $rot
    # The signal at the road's end flashes red.
    $on = [Math]::Floor($t * 3) % 2 -eq 0
    $ui.SigA.Opacity = if ($on) { 1 } else { 0.15 }; $ui.SigB.Opacity = if ($on) { 0.15 } else { 1 }
    $ui.RoadLayer.RenderTransform.X = -$r.scroll
    if ($r.final) { [Windows.Controls.Canvas]::SetLeft($ui.Head, $land.headLeft + $end - $r.scroll) }
    $ui.SceneWaves.RenderTransform.Children[0].X = -(($r.travel * 0.27) % $land.wavesSlide)
    $ui.LoadFill.Width = 260 * $(if ($r.prepared) { 1.0 } else { $r.frac })
    # The run has ended: back to the launcher once the ride is over (at once if it failed).
    if ($r.ending -and -not $r.closing) {
        if ($r.failed) { Hide-Ride }
        elseif ($r.over -and ($t - $r.overAt) -ge $(if ($r.kind -eq 'game') { 0 } else { 1.2 })) { Hide-Ride }
    }
}

function Start-Splash {
    # The name materializes: from a soft blur, slightly large and invisible, to sharp and full size while its purple
    # glow builds, settles, holds; then the subtitle; then both fade and the logo's intro begins.
    $sb = New-Object Windows.Media.Animation.Storyboard
    function Add-Key($target, [string]$path, [object[]]$keys, [string]$kind = 'Spline') {
        $a = New-Object Windows.Media.Animation.DoubleAnimationUsingKeyFrames
        foreach ($k in $keys) {
            $kf = if ($kind -eq 'Linear') { New-Object Windows.Media.Animation.LinearDoubleKeyFrame }
                  else { $s = New-Object Windows.Media.Animation.SplineDoubleKeyFrame; $s.KeySpline = New-Object Windows.Media.Animation.KeySpline(0.25, 0.1, 0.25, 1); $s }
            $kf.Value = $k[1]; $kf.KeyTime = [TimeSpan]::FromMilliseconds($k[0])
            [void]$a.KeyFrames.Add($kf)
        }
        [Windows.Media.Animation.Storyboard]::SetTarget($a, $target)
        [Windows.Media.Animation.Storyboard]::SetTargetProperty($a, (New-Object Windows.PropertyPath($path)))
        $sb.Children.Add($a)
    }
    $wrap = $ui.SplashWrap
    Add-Key $wrap 'Opacity' @(@(0, 0), @(300, 0), @(2100, 1), @(4300, 1), @(4800, 0))
    Add-Key $wrap '(UIElement.Effect).(BlurEffect.Radius)' @(@(0, 40), @(300, 40), @(2300, 0))
    Add-Key $wrap '(UIElement.RenderTransform).(ScaleTransform.ScaleX)' @(@(0, 1.15), @(300, 1.15), @(2400, 1.0))
    Add-Key $wrap '(UIElement.RenderTransform).(ScaleTransform.ScaleY)' @(@(0, 1.15), @(300, 1.15), @(2400, 1.0))
    Add-Key $ui.SplashName '(UIElement.Effect).(DropShadowEffect.BlurRadius)' @(@(0, 0), @(900, 0), @(2600, 60), @(3400, 34))
    Add-Key $ui.SplashSub 'Opacity' @(@(0, 0), @(2700, 0), @(3400, 1), @(4300, 1), @(4800, 0)) 'Linear'
    $sb.Add_Completed({ Start-Intro })
    $intro.sb = $sb
    Start-IntroFrames
    $sb.Begin()
}
$win.Add_PreviewMouseLeftButtonDown({ if ($intro.running) { Finish-Opening; $_.Handled = $true } })
$win.Add_PreviewKeyDown({ if ($intro.running) { Finish-Opening; $_.Handled = $true } })

# ------------------------------------------------------------------ the logo's scene
# The snake in the logo is a quiet button: a click on it (not on a control) throws a splash and a ring over the
# water below it, and seven quick clicks start the scene (its track and beat map from loading\ when present, else a
# steady silent beat). Esc, the X, seven quick clicks again, Play, anything that makes the launcher busy, or the
# track's end stop it and put everything back.
$egg = @{ on = $false; clicks = New-Object Collections.Generic.List[double]; clock = [Diagnostics.Stopwatch]::StartNew()
    player = $null; opened = $false; startAt = 0.0; first = 0.5; period = 0.5; count = 0; length = 0.0; sections = @()
    spins = @(); beatNo = -1; spinNo = 0; hopAt = -9.0; badgers = @(); frames = @(); built = $false; split = $false
    angle = 0.0; vel = 0.0; swell = 0.0; glow = 0.0; hue = 0.0; word = ''; saved = @{}
    scale = $null; turn = $null; lift = $null; group = $null; tint = $null }
# The badger, 18 x 16 pixels, two frames: arms up, arms down. B fur, L belly, W white, S black stripes, E eyes,
# N nose, P paws.
$eggUp = @(
    'PP..BB......BB..PP', 'PP.BWWB....BWWB.PP', 'B..BSSWWWWWWSSB..B', 'B.BWSSSWWWWSSSWB.B',
    'B.BWSSSWWWWSSSWB.B', 'B.BWSESSWWSSESWB.B', 'B.BWWSSSWWSSSWWB.B', '.B.BWWSSWWSSWWB.B.',
    '..B.BWWSWWSWWB.B..', '...B.BWWNNWWB.B...', '....BBBWNNWBBB....', '....BBBBBBBBBB....',
    '....BBBBBBBBBB....', '...BBBBLLLLBBBB...', '..BBBBLLLLLLBBBB..', '..BBBBLLLLLLBBBB..')
$eggDown = @(
    '....BB......BB....', '...BWWB....BWWB...', '...BSSWWWWWWSSB...', '..BWSSSWWWWSSSWB..',
    '..BWSSSWWWWSSSWB..', '..BWSESSWWSSESWB..', '..BWWSSSWWSSSWWB..', '...BWWSSWWSSWWB...',
    '....BWWSWWSWWB....', '.....BWWNNWWB.....', '......BWNNWB......', '.......BBBB.......',
    '..BBBBBBBBBBBBBB..', '.BBBBBBLLLLBBBBBB.', 'PBB.BBLLLLLLBB.BBP', 'PP..BBLLLLLLBB..PP')
# Where the badgers come up: x and water line on the backdrop, and size (smaller toward the horizon), far to near.
$eggSpots = @(@(380, 452, 0.55), @(500, 449, 0.5), @(640, 451, 0.55), @(760, 453, 0.55),
    @(170, 488, 0.75), @(360, 492, 0.75), @(610, 490, 0.75), @(800, 486, 0.75),
    @(110, 548, 1.0), @(470, 556, 1.0), @(860, 545, 1.0))
# The glow's colours, gone through in turn: purple, pink, cyan.
$eggHues = @([Windows.Media.Color]::FromRgb(0xB0, 0x26, 0xFF), [Windows.Media.Color]::FromRgb(0xFF, 0x2E, 0x97),
    [Windows.Media.Color]::FromRgb(0x00, 0xE5, 0xFF))
function Get-EggColor([double]$u) {
    $u = $u % 3; if ($u -lt 0) { $u += 3 }
    $i = [int][Math]::Floor($u); $k = $u - $i
    $a = $eggHues[$i % 3]; $b = $eggHues[($i + 1) % 3]
    [Windows.Media.Color]::FromRgb([byte]($a.R + ($b.R - $a.R) * $k), [byte]($a.G + ($b.G - $a.G) * $k), [byte]($a.B + ($b.B - $a.B) * $k))
}
# The badgers' pictures, their wells (each clipped at its water line, so a badger comes up out of the water), the
# snake's turn, swell and hop, and its tint (a colour in the snake's own shape).
function Build-Egg {
    $egg.built = $true
    $pal = @{ B = 0xFF6B5B95; L = 0xFF4A3B6E; W = 0xFFEEEEF6; S = 0xFF0B0618; E = 0xFF00E5FF; N = 0xFFFF2E97; P = 0xFFB9A8E6 }
    $egg.frames = @()
    foreach ($f in $eggUp, $eggDown) {
        $px = New-Object int[] (18 * 16)
        for ($y = 0; $y -lt 16; $y++) {
            for ($x = 0; $x -lt 18; $x++) { $c = [string]$f[$y][$x]; if ($pal.ContainsKey($c)) { $px[$y * 18 + $x] = [int]$pal[$c] } }
        }
        $bmp = [Windows.Media.Imaging.BitmapSource]::Create(18, 16, 96, 96, [Windows.Media.PixelFormats]::Bgra32, $null, $px, 18 * 4)
        $bmp.Freeze(); $egg.frames += $bmp
    }
    $egg.badgers = @()
    $i = 0
    foreach ($s in $eggSpots) {
        $k = [double]$s[2]; $w = 18 * 3.2 * $k; $h = 16 * 3.2 * $k; $room = $h * 1.8
        $well = New-Object Windows.Controls.Canvas
        $well.Width = $w + 12; $well.Height = $room; $well.ClipToBounds = $true
        Set-At $well ($s[0] - $w / 2 - 6) ($s[1] - $room)
        $img = New-Object Windows.Controls.Image
        $img.Width = $w; $img.Height = $h; $img.Stretch = 'Fill'; $img.Source = $egg.frames[0]
        [Windows.Media.RenderOptions]::SetBitmapScalingMode($img, [Windows.Media.BitmapScalingMode]::NearestNeighbor)
        $img.RenderTransformOrigin = New-Object Windows.Point (0.5, 1)
        $size = New-Object Windows.Media.ScaleTransform; $move = New-Object Windows.Media.TranslateTransform
        $tg = New-Object Windows.Media.TransformGroup; $tg.Children.Add($size); $tg.Children.Add($move); $img.RenderTransform = $tg
        Set-At $img 6 ($room - $h)
        [void]$well.Children.Add($img)
        [void]$ui.FxBadgers.Children.Add($well)
        $depth = ($s[1] - $land.horizon) / (688 - $land.horizon)
        $egg.badgers += @{ img = $img; size = $size; move = $move; x = [double]$s[0]; wy = [double]$s[1]; k = $k; w = $w; h = $h
            flat = 0.12 + 0.3 * $depth; side = $i % 2; delay = 0.2 + 0.12 * ((5 * $i) % 11); e = 0.0; up = $false; at = 0.0; beatAt = -9.0 }
        $i++
    }
    $egg.scale = New-Object Windows.Media.ScaleTransform; $egg.turn = New-Object Windows.Media.RotateTransform
    $egg.lift = New-Object Windows.Media.TranslateTransform
    $egg.group = New-Object Windows.Media.TransformGroup
    $egg.group.Children.Add($egg.scale); $egg.group.Children.Add($egg.turn); $egg.group.Children.Add($egg.lift)
    $egg.tint = New-Object Windows.Media.SolidColorBrush $eggHues[0]
    $ui.SnakeTint.Fill = $egg.tint
    if ($ui.LogoSnake.Source) { $ui.SnakeTint.OpacityMask = New-Object Windows.Media.ImageBrush $ui.LogoSnake.Source }
}
# The beat map: "beats <first> <length> <count>", "<word> <from> <to>" for its named parts, "spin <at>" for the
# snake's big turns.
function Read-EggBeats {
    $file = Join-Path $root 'loading\badger-beats.txt'
    if (-not (Test-Path -LiteralPath $file)) { return $false }
    $egg.count = 0; $egg.sections = @(); $egg.spins = @()
    foreach ($line in Get-Content -LiteralPath $file) {
        $f = @("$line".Trim() -split '\s+')
        if ($f.Count -lt 2 -or $f[0].StartsWith('#')) { continue }
        switch ($f[0]) {
            'beats' { $egg.first = [double]$f[1]; $egg.period = [double]$f[2]; $egg.count = [int]$f[3] }
            'mushroom' { $egg.sections += @{ word = 'MUSHROOM!'; from = [double]$f[1]; to = [double]$f[2] } }
            'snake' { $egg.sections += @{ word = 'SNAAAAKE!'; from = [double]$f[1]; to = [double]$f[2] } }
            'spin' { $egg.spins += [double]$f[1] }
        }
    }
    $egg.count -gt 0 -and $egg.period -gt 0.05
}
# Without the beat map: a steady beat (120 a minute), three rounds of badgers each ending in mushrooms, then a
# snake part.
function Set-EggSteady {
    $egg.first = 0.5; $egg.period = 0.5; $egg.count = 64; $egg.sections = @(); $egg.spins = @()
    foreach ($p in 0, 1, 2) { $a = 0.5 + (16 * $p + 12) * 0.5; $egg.sections += @{ word = 'MUSHROOM!'; from = $a; to = $a + 2.0 } }
    $egg.sections += @{ word = 'SNAAAAKE!'; from = 24.5; to = 32.5 }
    foreach ($k in 48, 52, 56, 60) { $egg.spins += 0.5 + $k * 0.5 }
}
# The scene's time: the player's place in the track once it is open, else the clock since the start.
function Get-EggTime {
    $now = $egg.clock.Elapsed.TotalSeconds
    if ($egg.player) {
        if ($egg.opened) { return $egg.player.Position.TotalSeconds }
        # A track that does not open in 3 s: on without it.
        if ($now - $egg.startAt -lt 3) { return 0.0 }
        try { $egg.player.Close() } catch {}
        $egg.player = $null; $egg.startAt = $now
    }
    $now - $egg.startAt
}
function Start-Egg {
    if ($egg.on -or $intro.running -or $landing.on -or $ride.on -or -not $ui.BtnPrepare.IsEnabled -or $ui.Setup.Visibility -eq 'Visible') { return }
    if (-not $egg.built) { Build-Egg }
    $song = Join-Path $root 'loading\badger.wav'
    $beats = $false
    try { $beats = Read-EggBeats } catch { $beats = $false }
    if (-not $beats) { Set-EggSteady }
    $egg.length = $egg.first + $egg.count * $egg.period + 0.4
    Set-EggFound
    $egg.on = $true; $egg.beatNo = -1; $egg.spinNo = 0; $egg.hopAt = -9.0; $egg.angle = 0.0; $egg.vel = 0.0
    $egg.swell = 0.0; $egg.glow = 0.0; $egg.hue = 0.0; $egg.word = ''
    $egg.player = $null; $egg.opened = $false; $egg.startAt = $egg.clock.Elapsed.TotalSeconds
    if ($beats -and (Test-Path -LiteralPath $song)) {
        try {
            $p = New-Object Windows.Media.MediaPlayer
            $p.Add_MediaOpened({ $egg.opened = $true })
            $p.Add_MediaEnded({ Stop-Egg })
            $p.Add_MediaFailed({ $egg.player = $null; $egg.startAt = $egg.clock.Elapsed.TotalSeconds })
            $p.Volume = 0.2
            $p.Open((New-Object Uri $song))
            $p.Play()
            $egg.player = $p
        } catch { $egg.player = $null }
    }
    $glow = $ui.IntroWrap.Effect
    $egg.saved = @{ byText = $ui.TxtBy.Text; byBrush = $ui.TxtBy.Foreground; color = $glow.Color; opacity = $glow.Opacity; blur = $glow.BlurRadius }
    # The snake apart from its boulder (the boulder stays still), or the whole logo when it has no parts.
    $egg.split = [bool]$land.split
    if ($egg.split) { Set-LogoSplit $true; $ui.SnakeSpin.RenderTransform = $egg.group }
    else { $ui.LogoSoft.RenderTransformOrigin = New-Object Windows.Point (0.5, 0.5); $ui.LogoSoft.RenderTransform = $egg.group }
    $ui.SettingsCard.BeginAnimation($opacityProp, (Get-Tween $ui.SettingsCard.Opacity 0.22 450))
    $ui.FxBadgers.Visibility = 'Visible'
    $now = $egg.clock.Elapsed.TotalSeconds
    foreach ($b in $egg.badgers) { $b.e = 0.0; $b.up = $false; $b.at = $now + $b.delay; $b.beatAt = -9.0; Set-EggBadger $b $now }
    $ui.BtnEggX.Visibility = 'Visible'
    Start-Fx
}
function Stop-Egg {
    if (-not $egg.on) { return }
    $egg.on = $false
    $p = $egg.player; $egg.player = $null
    if ($p) { try { $p.Stop(); $p.Close() } catch {} }
    $ui.BtnEggX.Visibility = 'Collapsed'
    $ui.FxBadgers.Visibility = 'Collapsed'
    foreach ($b in $egg.badgers) { $b.e = 0.0; $b.up = $false }
    $ui.SettingsCard.BeginAnimation($opacityProp, (Get-Tween $ui.SettingsCard.Opacity 1 350))
    $ui.TxtBy.Text = $egg.saved.byText; $ui.TxtBy.Foreground = $egg.saved.byBrush; $ui.TxtBy.Opacity = 1
    $egg.scale.ScaleX = 1; $egg.scale.ScaleY = 1; $egg.turn.Angle = 0; $egg.lift.Y = 0
    $ui.SnakeTint.Opacity = 0
    $glow = $ui.IntroWrap.Effect
    $glow.Color = $egg.saved.color; $glow.Opacity = $egg.saved.opacity; $glow.BlurRadius = $egg.saved.blur
    if ($egg.split -and -not $ride.on) { Set-LogoSplit $false }
}
# A badger's place: under the water, up to its belly, or hopping on a beat (squashed a little as it goes up).
function Set-EggBadger($b, [double]$now) {
    $u = $now - $b.beatAt
    $bump = if ($u -ge 0 -and $u -lt 0.3) { [Math]::Sin([Math]::PI * $u / 0.3) } else { 0.0 }
    $e = Get-Smooth $b.e
    $b.move.Y = (1 - $e) * ($b.h + 2) + $e * $b.h * 0.12 - $b.h * 0.22 * $bump * $e
    $b.size.ScaleY = 1 + 0.08 * $bump; $b.size.ScaleX = 1 - 0.05 * $bump
}
# A beat: the badgers that are up switch arms and hop, each with a ring at its feet, and the snake hops with a ring
# where it meets the water.
function Step-EggBeat([int]$n, [double]$now) {
    foreach ($b in $egg.badgers) {
        if (-not $b.up) { continue }
        $b.beatAt = $now; $b.img.Source = $egg.frames[($n + $b.side) % 2]
        if ($b.e -gt 0.8) { Add-Ring $b.x ($b.wy + 1) ($b.w * 0.42) (16 * $b.k) $b.flat 0.55 0 0.5 }
    }
    $egg.hopAt = $now
    Add-Ring 479 ($land.horizon + 1) 128 34 0.1 1.0 0 0.55
}
function Step-Egg([double]$now, [double]$dt) {
    $t = Get-EggTime
    if (-not $egg.player -and $t -gt $egg.length) { Stop-Egg; return }
    # The beat just reached (one missed by more than 0.12 s is let go).
    if ($t -ge $egg.first) {
        $n = [int][Math]::Floor(($t - $egg.first) / $egg.period)
        if ($n -gt $egg.beatNo -and $n -lt $egg.count) {
            $egg.beatNo = $n
            if ($t - $egg.first - $n * $egg.period -lt 0.12) { Step-EggBeat $n $now }
        }
    }
    # The part playing: its word, or the default one.
    $word = if ($t -ge $egg.first -and $t -lt $egg.first + $egg.count * $egg.period) { 'BADGER!' } else { '' }
    foreach ($s in $egg.sections) { if ($t -ge $s.from -and $t -lt $s.to) { $word = $s.word } }
    $snake = $word -eq 'SNAAAAKE!'
    if ($word -ne $egg.word) {
        $egg.word = $word
        if ($word) {
            $ui.TxtBy.Text = $word
            $ui.TxtBy.Foreground = Get-Brush $(if ($snake) { '#FF2E97' } elseif ($word -eq 'MUSHROOM!') { '#E0AAFF' } else { '#9FF5FF' })
        } else { $ui.TxtBy.Text = $egg.saved.byText; $ui.TxtBy.Foreground = $egg.saved.byBrush }
    }
    $hop = $now - $egg.hopAt
    $bump = if ($hop -ge 0 -and $hop -lt 0.3) { [Math]::Sin([Math]::PI * $hop / 0.3) } else { 0.0 }
    $ui.TxtBy.Opacity = if ($egg.word) { 0.6 + 0.4 * [Math]::Exp(-6 * [Math]::Max(0, $hop)) } else { 1 }
    # The snake's big calls: a harder spin, a swell and a flash.
    while ($egg.spinNo -lt $egg.spins.Count -and $egg.spins[$egg.spinNo] -le $t) {
        if ($t - $egg.spins[$egg.spinNo] -lt 0.2) { $egg.vel += 420; $egg.swell = 1.0; $egg.glow = 1.0 }
        $egg.spinNo++
    }
    # Through a snake part the snake spins; after it, it turns on to upright and stops.
    if ($snake) {
        $egg.vel += (220 - $egg.vel) * [Math]::Min(1.0, $dt * 1.5)
        $egg.angle += $egg.vel * $dt
    } else {
        $goal = [Math]::Ceiling(($egg.angle - 0.01) / 360) * 360
        $egg.vel = [Math]::Min($egg.vel, [Math]::Max(40.0, 3 * ($goal - $egg.angle)))
        $egg.angle = [Math]::Min($goal, $egg.angle + $egg.vel * $dt)
        if ($goal - $egg.angle -le 0.01) { $egg.angle = 0.0; $egg.vel = 0.0 }
    }
    $egg.swell *= [Math]::Exp(-3 * $dt); $egg.glow *= [Math]::Exp(-1.2 * $dt)
    $size = 1 + 0.03 * $bump + 0.18 * $egg.swell
    $egg.scale.ScaleX = $size; $egg.scale.ScaleY = $size
    $egg.turn.Angle = $egg.angle % 360
    $egg.lift.Y = -7 * $bump
    $g = [Math]::Max($egg.glow, $(if ($snake) { 0.55 } else { 0.0 }))
    $egg.hue += $dt * $(if ($snake) { 1.2 } else { 0.25 })
    $c = Get-EggColor $egg.hue
    $glow = $ui.IntroWrap.Effect
    $glow.Color = $c; $glow.Opacity = 0.3 + 0.65 * $g; $glow.BlurRadius = 70 + 50 * $g
    $egg.tint.Color = $c; $ui.SnakeTint.Opacity = 0.5 * $g
    # The badgers: each comes up at its time with a splash, then rises to its belly.
    foreach ($b in $egg.badgers) {
        if (-not $b.up) {
            if ($now -lt $b.at) { continue }
            $b.up = $true
            Add-Splash $b.x ($b.wy + 0.5) ($b.w * 0.35) 6 (130 * $b.k) ($b.w * 0.3) (24 * $b.k) $b.flat 2 1.4
        }
        if ($b.e -lt 1) { $b.e = [Math]::Min(1.0, $b.e + $dt / 0.3) }
        Set-EggBadger $b $now
    }
}
# Whether a click landed on one of the launcher's controls (those keep their clicks to themselves).
function Test-EggControl($el) {
    while ($el) {
        if ($el -is [Windows.Controls.Primitives.ButtonBase] -or $el -is [Windows.Controls.ComboBox] -or $el -is [Windows.Controls.ComboBoxItem] -or
            $el -is [Windows.Controls.Primitives.TextBoxBase] -or $el -is [Windows.Controls.Primitives.ScrollBar] -or $el -is [Windows.Controls.TabItem]) { return $true }
        $el = if ($el -is [Windows.Media.Visual]) { [Windows.Media.VisualTreeHelper]::GetParent($el) } elseif ($el -is [Windows.FrameworkContentElement]) { $el.Parent } else { $null }
    }
    $false
}
# A click on the snake (above the water, inside the logo, not on a control): a splash where it meets the water and
# a ring round it; seven, each within 0.7 s of the last, start or stop the scene. The click goes on as usual.
$win.Add_PreviewMouseLeftButtonDown({
    param($s, $e)
    if ($capture.slot -or $capture.swallowUp -or $intro.running -or $landing.on -or $ride.on) { return }
    $p = $e.GetPosition($ui.Backdrop)
    $dx = $p.X - 479; $dy = $p.Y - 344
    if ($p.Y -gt $land.horizon -or $dx * $dx + $dy * $dy -gt 160 * 160) { return }
    if (Test-EggControl $e.OriginalSource) { return }
    Add-Splash ([Math]::Max(350.0, [Math]::Min(608.0, $p.X))) ($land.horizon + 0.5) 18 6 110 14 30 0.1 1 1.8
    Add-Ring 479 ($land.horizon + 1) 132 28 0.1 2.2 0.05 0.6
    $now = $egg.clock.Elapsed.TotalSeconds
    if ($egg.clicks.Count -and $now - $egg.clicks[$egg.clicks.Count - 1] -gt 0.7) { $egg.clicks.Clear() }
    $egg.clicks.Add($now)
    if ($egg.clicks.Count -ge 7) { $egg.clicks.Clear(); if ($egg.on) { Stop-Egg } else { Start-Egg } }
})
$win.Add_PreviewKeyDown({ param($s, $e) if ($egg.on -and -not $capture.slot -and $e.Key -eq [Windows.Input.Key]::Escape) { Stop-Egg } })
$ui.BtnEggX.Add_Click({ Stop-Egg })

# Everything inside is clipped to the window's rounded corners (a plain clip is rectangular: square corners showed).
function Set-RoundClip { $r = $ui.Root; $r.Clip = New-Object Windows.Media.RectangleGeometry((New-Object Windows.Rect(0, 0, $r.ActualWidth, $r.ActualHeight)), 21, 21) }
$ui.Root.Add_SizeChanged({ Set-RoundClip })
$win.Add_Loaded({
    if ($cutOff) { Open-Again 'The last update was cut off. The version from before it is back.'; return }
    Set-RoundClip
    Load-Picks
    Load-Controls
    Load-GameSettings
    # The launcher shows under the opening: hidden and not clickable until it ends.
    $ui.Main.IsHitTestVisible = $false
    $g = Get-GameDir
    $ui.TxtStatus.Text = if (-not $g) { 'Game not set yet.' } elseif (Test-AskSafeStart) { $lostText } else { "Game: $(Hide-Home $g)" }
    if (-not $builds) { $ui.TxtStatus.Text = 'VIcious Cycle is not built yet (Build.cmd).'; $ui.BtnPlay.IsEnabled = $false }
    Start-Glints
    Start-Splash
    Start-PcChecks
})
# Shown, then the window's own message loop (not ShowDialog: hiding a dialog would end it, and the launcher with it).
$win.Add_Closed({
    $tray.Visible = $false; $tray.Dispose()
    try { Stop-Loading } finally { $win.Dispatcher.InvokeShutdown() }
})
$win.Show()
[Windows.Threading.Dispatcher]::Run()
