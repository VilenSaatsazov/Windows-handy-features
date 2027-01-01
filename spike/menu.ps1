Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes, System.Drawing, System.Windows.Forms
$A = [System.Windows.Automation.AutomationElement]; $T = [System.Windows.Automation.TreeScope]
Add-Type @'
using System; using System.Runtime.InteropServices;
public class W { [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
[DllImport("user32.dll")] public static extern void keybd_event(byte k, byte s, uint f, UIntPtr e);
[DllImport("user32.dll")] public static extern bool MoveWindow(IntPtr h,int x,int y,int w,int t,bool r); }
'@
$col = 'PatternRename.SortColumns.NameReversedByBlock'
function Find($root, $name) { $c = New-Object System.Windows.Automation.PropertyCondition($A::NameProperty, $name); $root.FindFirst($T::Descendants, $c) }
function Items() {
  $c = New-Object System.Windows.Automation.PropertyCondition($A::ControlTypeProperty, [System.Windows.Automation.ControlType]::MenuItem)
  @($A::RootElement.FindAll($T::Descendants, $c) | % { $_.Current.Name }) -join ' | '
}
function Shot($n) {
  $b = New-Object System.Drawing.Bitmap 1024,768; $g = [System.Drawing.Graphics]::FromImage($b); $g.CopyFromScreen(0,0,0,0,$b.Size)
  $m = New-Object IO.MemoryStream; $b.Save($m, [System.Drawing.Imaging.ImageFormat]::Jpeg); $t=[Convert]::ToBase64String($m.ToArray())
  for ($i=0; $i -lt $t.Length; $i+=4000) { "IMG $n " + $t.Substring($i,[Math]::Min(4000,$t.Length-$i)) }
}
function Menu($dir, $label) {
  Start-Process explorer.exe $dir; $h=0
  for ($i=0; $i -lt 60 -and -not $h; $i++) { Start-Sleep -m 200
    $w = (New-Object -ComObject Shell.Application).Windows() | ? { $_.Document.Folder.Self.Path -eq $dir }
    if ($w) { $h = [IntPtr]@($w)[0].HWND } }
  Start-Sleep 2
  [W]::MoveWindow($h,10,10,980,720,$true) | Out-Null; [W]::keybd_event(0xE8,0,0,[UIntPtr]::Zero); [W]::keybd_event(0xE8,0,2,[UIntPtr]::Zero); [W]::SetForegroundWindow($h) | Out-Null; Start-Sleep 1
  $root = $A::FromHandle($h); $sort = Find $root 'Sort'
  if (-not $sort) { "[$label] no Sort button"; Shot $label; return }
  try { $sort.GetCurrentPattern([System.Windows.Automation.ExpandCollapsePattern]::Pattern).Expand() } catch { $sort.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke() }
  Start-Sleep 1; "[$label] menu: $(Items)"
  $more = Find $A::RootElement 'More'
  if ($more) { try { $more.GetCurrentPattern([System.Windows.Automation.ExpandCollapsePattern]::Pattern).Expand() } catch { "expand: $_" } ; Start-Sleep 1 }
  $r = Items; "[$label] more: $r"; "[$label] HAS COLUMN: $($r -like '*Name reversed by block*')"
  Shot $label
  [System.Windows.Forms.SendKeys]::SendWait('{ESC}{ESC}'); Start-Sleep -m 300
  @($w)[0].Quit(); Start-Sleep 1
}
function NewDir($n) { $d="C:\menu\$n"; New-Item -ItemType Directory -Force $d | Out-Null; 'T_axe_normal','T_cat_baseColor' | % { Set-Content "$d\$_.tga" x }; $d }
$lm='HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Explorer\FolderTypes'; $cu='HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\FolderTypes'
"HKCU exists: $(Test-Path $cu)"
Get-ChildItem $lm | % { $k=$_; $n=$k.GetValue('CanonicalName'); if ($n -in 'Generic','Pictures','Documents','Downloads','Videos','Music','NotSpecified') {
  Get-ChildItem "$($k.PSPath)\TopViews" -ea 0 | % { "TYPE $n $($k.PSChildName) view $($_.PSChildName)"; "  cols $($_.GetValue('ColumnList'))"; "  sort $($_.GetValue('SortByList'))" } } }
"types: $((Get-ChildItem $lm).Count)"
Menu (NewDir 'before') 'before'
reg copy HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Explorer\FolderTypes HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\FolderTypes /s /f | Select -Last 1
$n=0; Get-ChildItem $cu -Recurse | ? { $_.GetValue('ColumnList') } | % { $v=$_.GetValue('ColumnList'); Set-ItemProperty $_.PSPath ColumnList ($v.TrimEnd(';') + ";1$col"); $n++ }
"changed $n"
Menu (NewDir 'new1') 'new-without-restart'
Menu 'C:\menu\before' 'visited-without-restart'
Stop-Process -Name explorer -Force; Start-Sleep 4; if (-not (Get-Process explorer -ea 0)) { Start-Process explorer.exe; Start-Sleep 4 }
Menu (NewDir 'new2') 'new-after-restart'
Menu 'C:\menu\before' 'visited-after-restart'
