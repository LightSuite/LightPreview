using System;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Threading;

public static class ViewerProbe {
    [StructLayout(LayoutKind.Sequential)]
    struct Box { public int left, top, right, bottom; }
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out Box box);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr h, int id);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint msg, int key, int arg);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    public static extern int GetWindowText(IntPtr h, System.Text.StringBuilder text, int length);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    static extern IntPtr FindWindowEx(IntPtr h, IntPtr after, string cls, string title);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out int pid);
    [DllImport("user32.dll")] static extern bool RedrawWindow(IntPtr hwnd, IntPtr rect, IntPtr rgn, uint flags);
    [DllImport("user32.dll")]
    static extern IntPtr SendMessageTimeout(IntPtr h, uint msg, IntPtr w, IntPtr l, uint flags, uint ms, out IntPtr result);

    // MainWindowHandle can refer to a transient Windows input indicator.
    public static IntPtr Window(int id) {
        IntPtr h = IntPtr.Zero;
        while ((h = FindWindowEx(IntPtr.Zero, h, "LightPreview.View", null)) != IntPtr.Zero) {
            int pid;
            GetWindowThreadProcessId(h, out pid);
            if (pid == id) return h;
        }
        return IntPtr.Zero;
    }

    public static void Close(Process process, IntPtr h) {
        if (!process.HasExited) {
            if (h == IntPtr.Zero) h = Window(process.Id);
            if (h != IntPtr.Zero) PostMessage(h, 16, 0, 0);
            if (!process.WaitForExit(5000)) throw new Exception("Could not close test viewer");
        }
        if (process.ExitCode != 0) throw new Exception("Viewer exit " + process.ExitCode);
    }

    static bool VideoSurface(IntPtr h) {
        IntPtr child = IntPtr.Zero;
        while ((child = FindWindowEx(h, child, "Static", null)) != IntPtr.Zero)
            if (IsWindowVisible(child)) return true;
        return false;
    }

    public class Result {
        public string File, First, Last;
        public int Resizes, OpenMoves;
        public double Shown = -1, Ready = -1;
        public double PrivateMiB, CpuMs;
    }

    // Observe natural window transitions or flush pending paint for the timing benchmark.
    public static Result Run(string exe, string path, int control, bool measure) {
        var info = new ProcessStartInfo(exe, "\"" + path + "\"") {UseShellExecute=false};
        var r = new Result {File=System.IO.Path.GetFileName(path)};
        bool video = !measure && r.File == "test.mp4";
        int? openLeft = null;
        var clock = Stopwatch.StartNew();
        using (var p = Process.Start(info)) {
            IntPtr h = IntPtr.Zero;
            try {
                while (clock.ElapsedMilliseconds < 6000 && !p.HasExited) {
                    if (h == IntPtr.Zero) h = Window(p.Id);
                    if (h != IntPtr.Zero && IsWindowVisible(h)) {
                        double now = clock.Elapsed.TotalMilliseconds;
                        if (r.Shown < 0) r.Shown = now;
                        if (r.Ready < 0 && IsWindowVisible(GetDlgItem(h, control)) && (!video || VideoSurface(h)))
                            r.Ready = now;
                        if (measure && r.Ready >= 0) {
                            IntPtr result;
                            if (!RedrawWindow(h, IntPtr.Zero, IntPtr.Zero, 0x180) ||
                                SendMessageTimeout(h, 0, IntPtr.Zero, IntPtr.Zero, 2, 5000, out result) == IntPtr.Zero)
                                throw new Exception("Paint timeout");
                            r.Ready = clock.Elapsed.TotalMilliseconds;
                            var title = new System.Text.StringBuilder(512);
                            GetWindowText(h, title, title.Capacity);
                            if (!title.ToString().StartsWith(r.File, StringComparison.OrdinalIgnoreCase))
                                throw new Exception("Unexpected viewer title for " + path);
                            p.Refresh();
                            r.PrivateMiB = p.PrivateMemorySize64 / 1048576.0;
                            r.CpuMs = p.TotalProcessorTime.TotalMilliseconds;
                            return r;
                        }
                        if (!measure) {
                            Box box;
                            if (!GetWindowRect(h, out box)) throw new Exception("Window bounds unavailable");
                            var size = (box.right - box.left) + "x" + (box.bottom - box.top);
                            if (r.First == null) r.First = size;
                            if (r.Last != null && r.Last != size) r.Resizes++;
                            r.Last = size;
                            IntPtr open = GetDlgItem(h, 113);
                            if (IsWindowVisible(open) && GetWindowRect(open, out box)) {
                                if (openLeft.HasValue && openLeft != box.left) r.OpenMoves++;
                                openLeft = box.left;
                            }
                            if (r.Ready >= 0 && now - r.Ready >= 180) return r;
                        }
                    }
                    Thread.Sleep(1);
                }
                throw new Exception("Viewer did not load " + path);
            } finally {
                Close(p, h);
            }
        }
    }
}
