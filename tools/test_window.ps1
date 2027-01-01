# [TestWindow]: starts a program on a desktop Windows never shows and works its windows there. A window can only be
# spoken to from its own desktop, so each call goes through a thread that belongs to it.
Add-Type -ReferencedAssemblies System.Drawing.Common, System.Drawing.Primitives, System.Private.Windows.Core, System.Private.Windows.GdiPlus, System.Threading.Thread, System.Diagnostics.Process, Microsoft.Win32.Primitives, System.Runtime.InteropServices, System.Collections -TypeDefinition @"
using System; using System.ComponentModel; using System.Drawing; using System.Runtime.InteropServices; using System.Text; using System.Threading;
public static class TestWindow {
    [StructLayout(LayoutKind.Sequential)] struct Rect { public int l, t, r, b; }
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] struct StartupInfo {
        public int cb; public string reserved, desktop, title; public int x, y, w, h, cw, ch, fill, flags; public short show, n;
        public IntPtr p, input, output, error; }
    [StructLayout(LayoutKind.Sequential)] struct ProcessInfo { public IntPtr process, thread; public int pid, tid; }
    delegate bool Each(IntPtr h, IntPtr l);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern IntPtr CreateDesktopW(string name, IntPtr d, IntPtr m, int flags, uint access, IntPtr sa);
    [DllImport("user32.dll", SetLastError = true)] static extern bool SetThreadDesktop(IntPtr desktop);
    [DllImport("user32.dll")] static extern bool EnumDesktopWindows(IntPtr desktop, Each f, IntPtr l);
    [DllImport("user32.dll")] static extern int GetWindowThreadProcessId(IntPtr h, out int pid);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowTextW(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll")] static extern int GetWindowTextLengthW(IntPtr h);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr h, out Rect r);
    [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr h, IntPtr dc, uint f);
    [DllImport("user32.dll")] static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] static extern IntPtr GetDC(IntPtr h);
    [DllImport("user32.dll")] static extern int ReleaseDC(IntPtr h, IntPtr dc);
    [DllImport("user32.dll")] static extern bool SetProcessDpiAwarenessContext(IntPtr v);
    [DllImport("gdi32.dll")] static extern IntPtr CreateCompatibleDC(IntPtr dc);
    [DllImport("gdi32.dll")] static extern IntPtr CreateCompatibleBitmap(IntPtr dc, int w, int h);
    [DllImport("gdi32.dll")] static extern IntPtr SelectObject(IntPtr dc, IntPtr o);
    [DllImport("gdi32.dll")] static extern bool DeleteObject(IntPtr o);
    [DllImport("gdi32.dll")] static extern bool DeleteDC(IntPtr dc);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern bool CreateProcessW(string app, StringBuilder line, IntPtr a, IntPtr b, bool inherit, int flags, IntPtr env, string folder, ref StartupInfo si, out ProcessInfo pi);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);

    const string Name = "ReClub3Tests";
    static IntPtr desktop;  // null: the one on the screen

    static void There(Action act) {
        Exception failed = null;
        var t = new Thread(() => {
            try {
                if (desktop != IntPtr.Zero && !SetThreadDesktop(desktop)) throw new Win32Exception();
                act();
            } catch (Exception e) { failed = e; }
        });
        t.Start(); t.Join();
        if (failed != null) throw failed;
    }
    public static int Start(string exe, string arguments, string folder, bool visible) {
        SetProcessDpiAwarenessContext((IntPtr)(-4));
        if (!visible) {
            desktop = CreateDesktopW(Name, IntPtr.Zero, IntPtr.Zero, 0, 0x10000000, IntPtr.Zero);
            if (desktop == IntPtr.Zero) throw new Win32Exception();
        }
        var si = new StartupInfo { desktop = visible ? null : Name };
        si.cb = Marshal.SizeOf<StartupInfo>();
        ProcessInfo pi;
        if (!CreateProcessW(exe, new StringBuilder("\"" + exe + "\" " + arguments), IntPtr.Zero, IntPtr.Zero, false, 0, IntPtr.Zero, folder, ref si, out pi)) throw new Win32Exception();
        CloseHandle(pi.process); CloseHandle(pi.thread);
        return pi.pid;
    }
    public static IntPtr Find(int pid) {
        IntPtr found = IntPtr.Zero;
        There(() => EnumDesktopWindows(desktop, (h, l) => {
            int owner; GetWindowThreadProcessId(h, out owner);
            if (owner != pid || !IsWindowVisible(h) || GetWindowTextLengthW(h) == 0) return true;  // drivers have windows too
            found = h; return false;
        }, IntPtr.Zero));
        return found;
    }
    public static string Title(IntPtr h) {
        var s = new StringBuilder(200);
        There(() => GetWindowTextW(h, s, s.Capacity));
        return s.ToString();
    }
    public static void Post(IntPtr h, uint message, int w) { There(() => PostMessageW(h, message, (IntPtr)w, (IntPtr)1)); }
    public static void Picture(IntPtr h, string file) {
        There(() => {
            Rect r;
            if (h == IntPtr.Zero || !GetClientRect(h, out r) || r.r <= 0) return;
            // plain GDI: a Graphics of GDI+ takes one dark colour for untouched and leaves black holes in night skies
            IntPtr screen = GetDC(IntPtr.Zero), dc = CreateCompatibleDC(screen), hb = CreateCompatibleBitmap(screen, r.r, r.b), old = SelectObject(dc, hb);
            PrintWindow(h, dc, 3);
            SelectObject(dc, old);
            using (var b = Image.FromHbitmap(hb)) b.Save(file);
            DeleteObject(hb); DeleteDC(dc); ReleaseDC(IntPtr.Zero, screen);
        });
    }
}
"@
