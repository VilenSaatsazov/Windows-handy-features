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
  if (-not $sort) { "[$label] no Sort button"; return }
  try { $sort.GetCurrentPattern([System.Windows.Automation.ExpandCollapsePattern]::Pattern).Expand() } catch { $sort.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke() }
  Start-Sleep 1; "[$label] menu: $(Items)"
  $more = Find $A::RootElement 'More'
  if ($more) { try { $more.GetCurrentPattern([System.Windows.Automation.ExpandCollapsePattern]::Pattern).Expand() } catch { "expand: $_" } ; Start-Sleep 1 }
  $r = Items; "[$label] more: $r"; "[$label] HAS COLUMN: $($r -like '*Name reversed by block*')"
  [System.Windows.Forms.SendKeys]::SendWait('{ESC}{ESC}'); Start-Sleep -m 300
  @($w)[0].Quit(); Start-Sleep 1
}
function NewDir($n) { $d="C:\menu\$n"; New-Item -ItemType Directory -Force $d | Out-Null; 'T_axe_normal','T_cat_baseColor' | % { Set-Content "$d\$_.tga" x }; $d }
function Open($dir) { Start-Process explorer.exe $dir; Start-Sleep 4 }
function Close($dir) { (New-Object -ComObject Shell.Application).Windows() | ? { $_.Document.Folder.Self.Path -eq $dir } | % { $_.Quit() }; Start-Sleep 1 }
function Bags($t) {
  foreach ($root in 'HKCU:\Software\Classes\Local Settings\Software\Microsoft\Windows\Shell\Bags','HKCU:\Software\Microsoft\Windows\Shell\Bags') {
    Get-ChildItem $root -Recurse -ErrorAction SilentlyContinue | ? { $_.GetValueNames() -contains 'ColInfo' } | % {
      "BAG [$t] $($_.Name -replace '^.*Bags') $(($_.GetValue('ColInfo') | % { $_.ToString('X2') }) -join '')" } }
}
Start-Process .\old.exe /S -Wait
$d1 = NewDir 'ticked'; $d2 = NewDir 'other'; $d3 = NewDir 'plain'; $d4 = NewDir 'pictures'
Set-Content "$d4\desktop.ini" "[ViewState]`r`nMode=`r`nVid=`r`nFolderType=Pictures"; attrib +h +s "$d4\desktop.ini"; attrib +s $d4
Open $d1; .\view.exe add $d1 PatternRename.SortColumns.NameReversedByBlock; Close $d1
Open $d4; .\view.exe add $d4 PatternRename.SortColumns.NameReversedByBlock; Close $d4
Open $d2; .\view.exe add $d2 System.DateCreated; Close $d2
Open $d3; Close $d3
Bags 'old'
Start-Process .\new.exe /S -Wait
Menu $d1 'ticked'; Menu $d2 'other'; Menu $d4 'pictures'; Menu $d3 'plain'
Stop-Process -Name explorer -Force; Start-Sleep 4; if (-not (Get-Process explorer -ErrorAction SilentlyContinue)) { Start-Process explorer.exe; Start-Sleep 4 }
Menu $d1 'ticked, restarted'; Menu $d2 'other, restarted'; Menu $d4 'pictures, restarted'; Menu $d3 'plain, restarted'
Open $d1; .\view.exe list $d1; Close $d1
$k = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\FolderTypes'
"lists: " + @(Get-ChildItem $k -Recurse | ? { $_.GetValue('ColumnList') -match 'NameByBlock' }).Count
