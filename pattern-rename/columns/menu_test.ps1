# Opens the Sort menu of File Explorer and looks for the columns.
#   menu_test.ps1 -When before|installed|removed
param([string]$When)
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes, System.Windows.Forms
$A = [System.Windows.Automation.AutomationElement]; $T = [System.Windows.Automation.TreeScope]
Add-Type @'
using System; using System.Runtime.InteropServices;
public class W { [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
[DllImport("user32.dll")] public static extern void keybd_event(byte k, byte s, uint f, UIntPtr e);
[DllImport("user32.dll")] public static extern bool MoveWindow(IntPtr h,int x,int y,int w,int t,bool r); }
'@
function Find($root, $name) { $c = New-Object System.Windows.Automation.PropertyCondition($A::NameProperty, $name); $root.FindFirst($T::Descendants, $c) }
function Items() {
  $c = New-Object System.Windows.Automation.PropertyCondition($A::ControlTypeProperty, [System.Windows.Automation.ControlType]::MenuItem)
  @($A::RootElement.FindAll($T::Descendants, $c) | % { $_.Current.Name }) -join ' | '
}
function Menu($dir, $label, $expected) {
  Start-Process explorer.exe $dir; $h=0
  for ($i=0; $i -lt 60 -and -not $h; $i++) { Start-Sleep -m 200
    $w = (New-Object -ComObject Shell.Application).Windows() | ? { $_.Document.Folder.Self.Path -eq $dir }
    if ($w) { $h = [IntPtr]@($w)[0].HWND } }
  Start-Sleep 2
  [W]::MoveWindow($h,10,10,980,720,$true) | Out-Null; [W]::keybd_event(0xE8,0,0,[UIntPtr]::Zero); [W]::keybd_event(0xE8,0,2,[UIntPtr]::Zero); [W]::SetForegroundWindow($h) | Out-Null; Start-Sleep 1
  $root = $A::FromHandle($h); $sort = Find $root 'Sort'
  if (-not $sort) { "[$label] no Sort button"; $script:failed = $true; return }
  try { $sort.GetCurrentPattern([System.Windows.Automation.ExpandCollapsePattern]::Pattern).Expand() } catch { $sort.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke() }
  Start-Sleep 1
  $more = Find $A::RootElement 'More'
  if ($more) { try { $more.GetCurrentPattern([System.Windows.Automation.ExpandCollapsePattern]::Pattern).Expand() } catch { "expand: $_" } ; Start-Sleep 1 }
  $r = (Items) -split ' \| '
  foreach ($name in 'Name reversed', 'Name by block', 'Name reversed by block') {
    $ok = ($r -contains $name) -eq $expected
    if (-not $ok) { $script:failed = $true }
    "$(if ($ok) { 'ok  ' } else { 'FAIL' }) [$label] '$name' in the menu: $($r -contains $name)"
  }
  if ($expected) {
    # The items are switches, not plain commands.
    $item = Find $A::RootElement 'Name reversed by block'
    $names = @($item.GetSupportedPatterns() | % { $_.ProgrammaticName })
    "     patterns: $($names -join ' ')"
    if ($names -match '^SelectionItem') { $item.GetCurrentPattern([System.Windows.Automation.SelectionItemPattern]::Pattern).Select() }
    elseif ($names -match '^Toggle') { $item.GetCurrentPattern([System.Windows.Automation.TogglePattern]::Pattern).Toggle() }
    else { $item.SetFocus(); [System.Windows.Forms.SendKeys]::SendWait('{ENTER}') }
    Start-Sleep 1
    $sorted = @($w)[0].Document.SortColumns
    $ok = $sorted -match 'NameReversedByBlock'
    if (-not $ok) { $script:failed = $true }
    "$(if ($ok) { 'ok  ' } else { 'FAIL' }) [$label] sorted by the chosen item: $sorted"
  }
  [System.Windows.Forms.SendKeys]::SendWait('{ESC}{ESC}'); Start-Sleep -m 300
  @($w)[0].Quit(); Start-Sleep 1
}
function NewDir($n) { $d="C:\menu\$n"; New-Item -ItemType Directory -Force $d | Out-Null; 'T_axe_normal','T_cat_baseColor' | % { Set-Content "$d\$_.tga" x }; $d }
$failed = $false
Menu (NewDir 'visited') "visited folder, $When" ($When -eq 'installed')
Menu (NewDir "new-$When") "new folder, $When" ($When -eq 'installed')
if ($When -eq 'removed') {
  $left = Test-Path HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\FolderTypes
  "$(if ($left) { 'FAIL' } else { 'ok  ' }) user folder types left: $left"
  if ($left) { $failed = $true }
}
exit [int]$failed
