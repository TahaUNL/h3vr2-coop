# What Windows says about the window of a program, for tests\window.mjs: it writes a line to this one's input, and gets a line of JSON back.
#   window <process>              its place, its styles, whether it can be seen, and whether it has the keyboard
#   hit <process> <x> <y>         whether a click at this point of the window would come to it
#   move <process> <x> <y>        puts it there, as if somebody had drawn it
#   restore <process>             what a click on its button in the taskbar does when it is minimised, without the keyboard
#   close <process>               what a click on the X in the taskbar does
#   picture <process> <file>      the window as Windows puts it onto the screen, with what is see-through in it
#   next <process>                the program that this one has started to take its place, or 0
#   his <process> <word>          the numbers of all programs with this word in their command line. Whoever kills them must not go by who has started whom: Windows gives the number of a
#                                 program that is gone to another one, and then somebody else's work would be killed (12-29)
#   libraries <process>           the files of everything that is loaded in it
#   cost <process>                the milliseconds of the processors that it and everything it has started have used
$ErrorActionPreference = 'Stop'
Add-Type -ReferencedAssemblies System.Drawing.Common, System.Drawing.Primitives, System.Windows.Forms, System.Private.Windows.GdiPlus, System.Private.Windows.Core -TypeDefinition @'
using System; using System.Drawing; using System.Drawing.Imaging; using System.Runtime.InteropServices; using System.Text;
public static class W {
  public struct RECT { public int L, T, R, B; }
  public struct POINT { public int X, Y; }
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr FindWindowExW(IntPtr p, IntPtr after, string c, string t);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr a, IntPtr b);
  [DllImport("user32.dll")] public static extern int GetWindowLongW(IntPtr h, int n);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int how);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int w, int t, uint how);
  [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(POINT p);
  [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr h, uint n);
  [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr h, IntPtr dc, uint how);
  [DllImport("user32.dll")] static extern bool SetProcessDpiAwarenessContext(IntPtr c);
  static W() { SetProcessDpiAwarenessContext((IntPtr)(-4)); }
  // Not any window of the process: the window library has others, without a picture.
  public static IntPtr Of(uint pid) {
    IntPtr h = IntPtr.Zero;
    while ((h = FindWindowExW(IntPtr.Zero, h, null, "H3VR2 Co-op")) != IntPtr.Zero) { uint of; GetWindowThreadProcessId(h, out of); if (of == pid) return h; }
    return h;
  }
  public static bool Hit(IntPtr h, int x, int y) {
    RECT r; GetWindowRect(h, out r);
    return GetAncestor(WindowFromPoint(new POINT { X = r.L + x, Y = r.T + y }), 2) == h;
  }
  public static string Picture(IntPtr h, string file) {
    RECT r; GetWindowRect(h, out r);
    using (var b = new Bitmap(r.R - r.L, r.B - r.T, PixelFormat.Format32bppArgb)) {
      bool ok;
      using (var g = Graphics.FromImage(b)) { g.Clear(Color.Transparent); var dc = g.GetHdc(); ok = PrintWindow(h, dc, 2); g.ReleaseHdc(dc); }
      b.Save(file, ImageFormat.Png);
      return ok ? "" : "PrintWindow";
    }
  }
}
'@
function Get-Tree([int[]]$roots) {
    $all = Get-CimInstance Win32_Process -Property ProcessId, ParentProcessId, KernelModeTime, UserModeTime
    $mine = @{}; foreach ($r in $roots) { $mine[$r] = $true }
    do { $n = $mine.Count; foreach ($p in $all) { if ($mine[[int]$p.ParentProcessId]) { $mine[[int]$p.ProcessId] = $true } } } while ($mine.Count -gt $n)
    $all | Where-Object { $mine[[int]$_.ProcessId] }
}
function Get-Cost([int]$root) { (Get-Tree $root | ForEach-Object { ($_.KernelModeTime + $_.UserModeTime) / 10000 } | Measure-Object -Sum).Sum }
while ($null -ne ($line = [Console]::In.ReadLine())) {
    $what, $id, $more = $line -split ' ', 3
    $come = try {
        $h = [W]::Of([uint32]$id)
        switch ($what) {
            'window' {
                $r = [W+RECT]::new(); [void][W]::GetWindowRect($h, [ref]$r); $style = [W]::GetWindowLongW($h, -16); $ex = [W]::GetWindowLongW($h, -20)
                @{ x = $r.L; y = $r.T; width = $r.R - $r.L; height = $r.B - $r.T; visible = [W]::IsWindowVisible($h); minimised = [W]::IsIconic($h); front = [W]::GetForegroundWindow() -eq $h
                    through = ($ex -band 0x20) -ne 0; sizable = ($style -band 0x50000) -ne 0 }
            }
            'hit' { $x, $y = $more -split ' '; [W]::Hit($h, $x, $y) }
            'move' { $x, $y = $more -split ' '; [W]::SetWindowPos($h, 0, $x, $y, 0, 0, 0x15) } # as large as it is, where it is among the others, and without the keyboard
            'restore' { [W]::ShowWindow($h, 4) }
            'close' { [W]::PostMessageW($h, 16, 0, 0) }
            'picture' { [W]::Picture($h, $more) }
            'next' { [int](Get-CimInstance Win32_Process -Filter "ParentProcessId = $id" | Where-Object { $_.CommandLine -match '--take-over' } | Select-Object -First 1).ProcessId }
            'his' { , @(if ($more) { Get-CimInstance Win32_Process -Property ProcessId, CommandLine | Where-Object { "$($_.CommandLine)".Contains($more) } | ForEach-Object { [int]$_.ProcessId } }) }
            'libraries' { , @((Get-Process -Id $id).Modules | ForEach-Object FileName) }
            'cost' { Get-Cost $id }
        }
    } catch { @{ error = "$_" } }
    [Console]::Out.WriteLine((ConvertTo-Json @{ come = $come } -Compress -Depth 4))
}
