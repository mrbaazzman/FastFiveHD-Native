using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
using System.Text;
using System.Threading;
using System.Windows.Forms;

[assembly: AssemblyTitle("Fast Five: The Movie HD Setup")]
[assembly: AssemblyDescription("Clean PC setup utility for Fast Five: The Movie HD Native")]
[assembly: AssemblyCompany("Fast Five Native")]
[assembly: AssemblyProduct("Fast Five: The Movie HD Native")]
[assembly: AssemblyCopyright("MIT Open Source Runtime")]
[assembly: AssemblyVersion("1.0.9.0")]
[assembly: AssemblyFileVersion("1.0.9.0")]

namespace FastFiveInstaller
{
    [ComImport]
    [Guid("00021401-0000-0000-C000-000000000046")]
    internal class ShellLink
    {
    }

    [ComImport]
    [InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    [Guid("000214F9-0000-0000-C000-000000000046")]
    internal interface IShellLinkW
    {
        void GetPath([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder pszFile, int cchMaxPath, IntPtr pfd, int fFlags);
        void GetIDList(out IntPtr ppidl);
        void SetIDList(IntPtr pidl);
        void GetDescription([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder pszName, int cchMaxName);
        void SetDescription([MarshalAs(UnmanagedType.LPWStr)] string pszName);
        void GetWorkingDirectory([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder pszDir, int cchMaxPath);
        void SetWorkingDirectory([MarshalAs(UnmanagedType.LPWStr)] string pszDir);
        void GetArguments([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder pszArgs, int cchMaxPath);
        void SetArguments([MarshalAs(UnmanagedType.LPWStr)] string pszArgs);
        void GetHotkey(out short pwHotkey);
        void SetHotkey(short wHotkey);
        void GetShowCmd(out int piShowCmd);
        void SetShowCmd(int iShowCmd);
        void GetIconLocation([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder pszIconPath, int cchIconPath, out int piIcon);
        void SetIconLocation([MarshalAs(UnmanagedType.LPWStr)] string pszIconPath, int iIcon);
        void SetRelativePath([MarshalAs(UnmanagedType.LPWStr)] string pszPathRel, int dwReserved);
        void Resolve(IntPtr hwnd, int fFlags);
        void SetPath([MarshalAs(UnmanagedType.LPWStr)] string pszFile);
    }

    internal sealed class InstallJob
    {
        public string ApkPath;
        public string DataDir;
        public string DestDir;
        public bool CreateDesktopShortcut;
    }

    internal sealed class NativeMemoryStream : Stream
    {
        private readonly IntPtr ptr;
        private readonly long length;
        private long pos;

        public NativeMemoryStream(IntPtr ptr, long length)
        {
            this.ptr = ptr;
            this.length = length;
            this.pos = 0;
        }

        public override bool CanRead { get { return true; } }
        public override bool CanSeek { get { return true; } }
        public override bool CanWrite { get { return false; } }
        public override long Length { get { return length; } }
        public override long Position
        {
            get { return pos; }
            set { Seek(value, SeekOrigin.Begin); }
        }

        public override void Flush() { }
        public override void SetLength(long value) { throw new NotSupportedException(); }
        public override void Write(byte[] buffer, int offset, int count) { throw new NotSupportedException(); }

        public override long Seek(long offset, SeekOrigin origin)
        {
            long next;
            if (origin == SeekOrigin.Begin) next = offset;
            else if (origin == SeekOrigin.Current) next = pos + offset;
            else next = length + offset;
            if (next < 0 || next > length)
                throw new ArgumentOutOfRangeException("offset");
            pos = next;
            return pos;
        }

        public override int Read(byte[] buffer, int offset, int count)
        {
            if (pos >= length || count <= 0) return 0;
            long avail = length - pos;
            int n = count < avail ? count : (int)avail;
            Marshal.Copy(new IntPtr(ptr.ToInt64() + pos), buffer, offset, n);
            pos += n;
            return n;
        }
    }

    internal static class InstallerEngine
    {
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
        private static extern IntPtr FindResourceW(IntPtr hModule, IntPtr lpName, IntPtr lpType);

        [DllImport("kernel32.dll")]
        private static extern IntPtr LoadResource(IntPtr hModule, IntPtr hResInfo);

        [DllImport("kernel32.dll")]
        private static extern IntPtr LockResource(IntPtr hResData);

        [DllImport("kernel32.dll")]
        private static extern uint SizeofResource(IntPtr hModule, IntPtr hResInfo);

        private const string DataFolderName = "GloftF5HP";
        private const string PayloadPrefix = "FastFive.Payload.";
        private const string PayloadZipResource = "FastFive.Payload.zip";

        private static Stream OpenRsrcArchiveStream()
        {
            IntPtr hMod = Marshal.GetHINSTANCE(typeof(Program).Module);
            if (hMod == IntPtr.Zero) return null;
            IntPtr hInfo = FindResourceW(hMod, new IntPtr(101), new IntPtr(10));
            if (hInfo == IntPtr.Zero) return null;
            uint sz = SizeofResource(hMod, hInfo);
            if (sz == 0) return null;
            IntPtr hData = LoadResource(hMod, hInfo);
            if (hData == IntPtr.Zero) return null;
            IntPtr p = LockResource(hData);
            if (p == IntPtr.Zero) return null;
            return new NativeMemoryStream(p, sz);
        }

        public static bool HasEmbeddedArchive(Assembly asm)
        {
            return asm.GetManifestResourceInfo(PayloadZipResource) != null;
        }

        public static bool HasEmbeddedPayload(Assembly asm)
        {
            string[] items = { "FastFive.exe", "guest.bin", "libEGL.dll", "libGLESv2.dll", "d3dcompiler_47.dll" };
            foreach (string item in items)
            {
                if (asm.GetManifestResourceInfo(PayloadPrefix + item) == null)
                    return false;
            }
            return true;
        }

        public static string NormalizeInstallPath(string raw)
        {
            if (string.IsNullOrEmpty(raw))
                return string.Empty;

            string s = raw.Trim().Replace('/', '\\');
            while (s.Contains("\\\\"))
                s = s.Replace("\\\\", "\\");
            s = s.TrimEnd('\\');
            if (s.Length == 0)
                return string.Empty;

            string tail = Path.GetFileName(s);
            if (string.Equals(tail, "FastFive", StringComparison.OrdinalIgnoreCase))
                return s;

            return s + "\\FastFive";
        }

        public static string ResolveDataDir(string raw)
        {
            if (string.IsNullOrEmpty(raw))
                return null;
            string s = raw.Trim().TrimEnd('\\', '/');
            if (!Directory.Exists(s))
                return null;
            if (File.Exists(Path.Combine(s, "res", "oconf.bar")) ||
                File.Exists(Path.Combine(s, "res", "DefaultEffects.bdae")))
            {
                return s;
            }
            string nested = Path.Combine(s, DataFolderName);
            if (Directory.Exists(nested) &&
                (File.Exists(Path.Combine(nested, "res", "oconf.bar")) ||
                 File.Exists(Path.Combine(nested, "res", "DefaultEffects.bdae"))))
            {
                return nested;
            }
            return null;
        }

        public static string FindPayloadDir(out string exeFileName)
        {
            exeFileName = null;
            string exeDir = AppDomain.CurrentDomain.BaseDirectory.TrimEnd('\\');
            string parentDir = Path.GetDirectoryName(exeDir);
            List<string> cands = new List<string>();
            cands.Add(Path.Combine(exeDir, "payload"));
            cands.Add(exeDir);
            if (!string.IsNullOrEmpty(parentDir))
                cands.Add(Path.Combine(parentDir, "build"));
            cands.Add(Path.GetFullPath("build"));

            string[] required = { "guest.bin", "libEGL.dll", "libGLESv2.dll", "d3dcompiler_47.dll" };
            foreach (string dir in cands)
            {
                if (!Directory.Exists(dir))
                    continue;
                bool ok = true;
                foreach (string req in required)
                {
                    if (!File.Exists(Path.Combine(dir, req)))
                    {
                        ok = false;
                        break;
                    }
                }
                if (!ok) continue;

                if (File.Exists(Path.Combine(dir, "FastFive.exe")))
                {
                    exeFileName = "FastFive.exe";
                    return dir;
                }
                if (File.Exists(Path.Combine(dir, "fastfive_win.exe")))
                {
                    exeFileName = "fastfive_win.exe";
                    return dir;
                }
            }
            return null;
        }

        private static void CopyStreamWithProgress(Stream srcStream, long totalBytes, string dst,
                                                   int basePct, int spanPct, string label,
                                                   ManualResetEventSlim cancelFlag,
                                                   Action<int, string> report)
        {
            byte[] buf = new byte[4 * 1024 * 1024];
            long total = totalBytes > 0 ? totalBytes : 1;
            long copied = 0;

            using (FileStream fsOut = new FileStream(dst, FileMode.Create, FileAccess.Write, FileShare.None))
            {
                int n;
                DateTime lastReport = DateTime.UtcNow;
                while ((n = srcStream.Read(buf, 0, buf.Length)) > 0)
                {
                    if (cancelFlag != null && cancelFlag.IsSet)
                        throw new OperationCanceledException();
                    fsOut.Write(buf, 0, n);
                    copied += n;
                    DateTime now = DateTime.UtcNow;
                    if (report != null && (copied == total || (now - lastReport).TotalMilliseconds >= 75))
                    {
                        lastReport = now;
                        int pct = basePct + (int)((copied * spanPct) / total);
                        report(pct, string.Format("{0} ({1:0.0} / {2:0.0} MB)...",
                               label, copied / (1024.0 * 1024.0), total / (1024.0 * 1024.0)));
                    }
                }
            }
        }

        private static void CopyFileStreaming(string src, string dst, int basePct, int spanPct,
                                              string label, ManualResetEventSlim cancelFlag,
                                              Action<int, string> report)
        {
            FileInfo fi = new FileInfo(src);
            using (FileStream fsIn = new FileStream(src, FileMode.Open, FileAccess.Read, FileShare.Read))
            {
                CopyStreamWithProgress(fsIn, fi.Length, dst, basePct, spanPct, label, cancelFlag, report);
            }
        }

        private static void CopyPayloadItem(Assembly asm, bool embedded, string fallbackDir,
                                            string resName, string diskName, string dst,
                                            int basePct, int spanPct, string label,
                                            ManualResetEventSlim cancelFlag,
                                            Action<int, string> report)
        {
            if (embedded)
            {
                using (Stream rs = asm.GetManifestResourceStream(PayloadPrefix + resName))
                {
                    if (rs == null)
                        throw new FileNotFoundException("Missing embedded payload resource: " + resName);
                    long len = rs.CanSeek ? rs.Length : 1L;
                    CopyStreamWithProgress(rs, len, dst, basePct, spanPct, label, cancelFlag, report);
                }
            }
            else
            {
                CopyFileStreaming(Path.Combine(fallbackDir, diskName), dst, basePct, spanPct, label, cancelFlag, report);
            }
        }

        private static void CopyArchiveEntry(ZipArchive archive, string entryName, string dst,
                                             int basePct, int spanPct, string label,
                                             ManualResetEventSlim cancelFlag,
                                             Action<int, string> report)
        {
            ZipArchiveEntry entry = archive.GetEntry(entryName);
            if (entry == null)
                throw new FileNotFoundException("Missing entry in embedded payload archive: " + entryName);
            using (Stream zs = entry.Open())
            {
                CopyStreamWithProgress(zs, entry.Length, dst, basePct, spanPct, label, cancelFlag, report);
            }
        }

        private static void ExtractPayloadFromArchive(Stream archiveStream, string finalDir,
                                                      string installedExe, string[] auxFiles,
                                                      ManualResetEventSlim cancelFlag,
                                                      Action<int, string> report)
        {
            using (ZipArchive payloadZip = new ZipArchive(archiveStream, ZipArchiveMode.Read))
            {
                CopyArchiveEntry(payloadZip, "FastFive.exe", installedExe,
                                 50, 120, "Installing FastFive.exe", cancelFlag, report);
                for (int i = 0; i < auxFiles.Length; i++)
                {
                    CopyArchiveEntry(payloadZip, auxFiles[i],
                                     Path.Combine(finalDir, auxFiles[i]),
                                     170 + i * 15, 15, "Installing " + auxFiles[i], cancelFlag, report);
                }
            }
        }

        private static void CopyDirectoryWithProgress(string srcRoot, string dstRoot,
                                                      int basePct, int spanPct,
                                                      ManualResetEventSlim cancelFlag,
                                                      Action<int, string> report)
        {
            string[] files = Directory.GetFiles(srcRoot, "*", SearchOption.AllDirectories);
            long totalBytes = 0;
            FileInfo[] infos = new FileInfo[files.Length];
            for (int i = 0; i < files.Length; i++)
            {
                infos[i] = new FileInfo(files[i]);
                totalBytes += infos[i].Length;
            }
            if (totalBytes <= 0) totalBytes = 1;

            string normSrc = Path.GetFullPath(srcRoot).TrimEnd('\\', '/') + Path.DirectorySeparatorChar;
            long copied = 0;
            byte[] buf = new byte[1024 * 1024];
            DateTime lastReport = DateTime.UtcNow;

            for (int i = 0; i < files.Length; i++)
            {
                if (cancelFlag != null && cancelFlag.IsSet)
                    throw new OperationCanceledException();

                string full = Path.GetFullPath(files[i]);
                string rel = full.Substring(normSrc.Length);
                string dst = Path.Combine(dstRoot, rel);
                Directory.CreateDirectory(Path.GetDirectoryName(dst));

                using (FileStream fsIn = new FileStream(full, FileMode.Open, FileAccess.Read, FileShare.Read))
                using (FileStream fsOut = new FileStream(dst, FileMode.Create, FileAccess.Write, FileShare.None))
                {
                    int n;
                    while ((n = fsIn.Read(buf, 0, buf.Length)) > 0)
                    {
                        if (cancelFlag != null && cancelFlag.IsSet)
                            throw new OperationCanceledException();
                        fsOut.Write(buf, 0, n);
                        copied += n;
                    }
                }

                DateTime now = DateTime.UtcNow;
                if (report != null && (i + 1 == files.Length || (now - lastReport).TotalMilliseconds >= 75))
                {
                    lastReport = now;
                    int pct = basePct + (int)((copied * spanPct) / totalBytes);
                    report(pct, string.Format("Copying GloftF5HP data ({0}/{1} files, {2:0.0} / {3:0.0} MB)...",
                           i + 1, files.Length, copied / (1024.0 * 1024.0), totalBytes / (1024.0 * 1024.0)));
                }
            }
        }

        private static void CreateShortcut(string lnkPath, string targetExe, string args,
                                           string workDir, string description)
        {
            IShellLinkW link = (IShellLinkW)new ShellLink();
            link.SetPath(targetExe);
            if (!string.IsNullOrEmpty(args))
                link.SetArguments(args);
            if (!string.IsNullOrEmpty(workDir))
                link.SetWorkingDirectory(workDir);
            if (!string.IsNullOrEmpty(description))
                link.SetDescription(description);
            link.SetIconLocation(targetExe, 0);

            IPersistFile pf = (IPersistFile)link;
            pf.Save(lnkPath, true);
        }

        public static string RunInstall(InstallJob job, ManualResetEventSlim cancelFlag,
                                        Action<int, string> report)
        {
            if (report != null) report(10, "Validating APK archive...");
            if (string.IsNullOrEmpty(job.ApkPath) || !File.Exists(job.ApkPath))
                throw new FileNotFoundException("Selected APK file was not found.");

            using (ZipArchive apk = ZipFile.OpenRead(job.ApkPath))
            {
                if (apk.GetEntry("res/raw/igli.bin") == null ||
                    apk.GetEntry("lib/armeabi-v7a/libFast5.so") == null)
                {
                    throw new InvalidDataException("Selected APK does not match Fast Five: The Movie HD v1.0.9 (missing res/raw/igli.bin or lib/armeabi-v7a/libFast5.so).");
                }
            }

            if (report != null) report(30, "Validating GloftF5HP game data folder...");
            string resolvedData = ResolveDataDir(job.DataDir);
            if (resolvedData == null)
                throw new DirectoryNotFoundException("Selected folder does not contain Fast Five HD data (expected res\\oconf.bar inside GloftF5HP).");

            Assembly asm = Assembly.GetExecutingAssembly();
            Stream rsrcStream = OpenRsrcArchiveStream();
            bool useRsrcZip = rsrcStream != null;
            bool useZip = !useRsrcZip && HasEmbeddedArchive(asm);
            bool useEmbedded = !useRsrcZip && !useZip && HasEmbeddedPayload(asm);
            string exeName = "FastFive.exe";
            string payloadDir = null;
            if (!useRsrcZip && !useZip && !useEmbedded)
            {
                payloadDir = FindPayloadDir(out exeName);
                if (payloadDir == null)
                    throw new DirectoryNotFoundException("Could not find embedded payload or build runtime files (FastFive.exe, guest.bin, ANGLE DLLs).");
            }

            string finalDir = NormalizeInstallPath(job.DestDir);
            if (string.IsNullOrEmpty(finalDir))
                throw new ArgumentException("Please specify a valid destination directory.");

            string dataDestDir = Path.Combine(finalDir, DataFolderName);
            string udDir = Path.Combine(finalDir, "userdata");
            Directory.CreateDirectory(finalDir);
            Directory.CreateDirectory(dataDestDir);
            Directory.CreateDirectory(udDir);
            Directory.CreateDirectory(Path.Combine(udDir, "res"));

            string installedExe = Path.Combine(finalDir, "FastFive.exe");
            string[] auxFiles = { "guest.bin", "libEGL.dll", "libGLESv2.dll", "d3dcompiler_47.dll" };
            if (useRsrcZip)
            {
                using (rsrcStream)
                {
                    ExtractPayloadFromArchive(rsrcStream, finalDir, installedExe, auxFiles, cancelFlag, report);
                }
            }
            else if (useZip)
            {
                using (Stream zipStream = asm.GetManifestResourceStream(PayloadZipResource))
                {
                    if (zipStream == null)
                        throw new FileNotFoundException("Missing embedded payload archive resource.");
                    ExtractPayloadFromArchive(zipStream, finalDir, installedExe, auxFiles, cancelFlag, report);
                }
            }
            else
            {
                CopyPayloadItem(asm, useEmbedded, payloadDir, "FastFive.exe", exeName, installedExe,
                                50, 120, "Copying FastFive.exe", cancelFlag, report);
                for (int i = 0; i < auxFiles.Length; i++)
                {
                    CopyPayloadItem(asm, useEmbedded, payloadDir, auxFiles[i], auxFiles[i],
                                    Path.Combine(finalDir, auxFiles[i]),
                                    170 + i * 15, 15, "Copying " + auxFiles[i], cancelFlag, report);
                }
            }

            if (report != null) report(230, "Extracting APK raw resources...");
            using (ZipArchive apk = ZipFile.OpenRead(job.ApkPath))
            {
                List<ZipArchiveEntry> entries = new List<ZipArchiveEntry>();
                foreach (ZipArchiveEntry e in apk.Entries)
                {
                    if (string.IsNullOrEmpty(e.Name) || e.FullName.EndsWith("/"))
                        continue;
                    if (e.FullName.StartsWith("assets/", StringComparison.Ordinal) ||
                        e.FullName.StartsWith("res/raw/", StringComparison.Ordinal))
                    {
                        entries.Add(e);
                    }
                }
                if (entries.Count == 0)
                    throw new InvalidDataException("No res/raw/ entries found inside selected APK.");

                string fullRoot = Path.GetFullPath(finalDir) + Path.DirectorySeparatorChar;
                for (int i = 0; i < entries.Count; i++)
                {
                    if (cancelFlag != null && cancelFlag.IsSet)
                        throw new OperationCanceledException();
                    ZipArchiveEntry entry = entries[i];
                    string rel = entry.FullName.Replace('/', Path.DirectorySeparatorChar);
                    string outPath = Path.GetFullPath(Path.Combine(finalDir, rel));
                    if (!outPath.StartsWith(fullRoot, StringComparison.OrdinalIgnoreCase))
                        throw new InvalidDataException("Blocked unsafe path in APK: " + entry.FullName);
                    Directory.CreateDirectory(Path.GetDirectoryName(outPath));
                    entry.ExtractToFile(outPath, true);
                    if (report != null)
                    {
                        int pct = 230 + ((i + 1) * 100) / entries.Count;
                        report(pct, string.Format("Extracting APK ({0}/{1}): {2}", i + 1, entries.Count, entry.FullName));
                    }
                }
            }

            CopyDirectoryWithProgress(resolvedData, dataDestDir, 330, 640, cancelFlag, report);

            if (report != null) report(980, "Creating shortcuts...");
            string dbgShortcut = Path.Combine(finalDir, "Fast Five - Debug Logs.lnk");
            CreateShortcut(dbgShortcut, installedExe, "--debug-log", finalDir,
                           "Run Fast Five: The Movie HD and save fastfive_debug.log in this folder for bug reports");

            if (job.CreateDesktopShortcut)
            {
                string desktop = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
                if (!string.IsNullOrEmpty(desktop))
                {
                    CreateShortcut(Path.Combine(desktop, "Fast Five HD.lnk"), installedExe, null,
                                   finalDir, "Play Fast Five: The Movie HD");
                }
            }

            if (report != null) report(1000, "Installation complete!");
            return finalDir;
        }
    }

    internal sealed class InstallerForm : Form
    {
        private TextBox txtApk;
        private TextBox txtData;
        private TextBox txtDest;
        private Button btnApk;
        private Button btnData;
        private Button btnDest;
        private Label lblPreview;
        private CheckBox chkDesktop;
        private ProgressBar progressBar;
        private Label lblStatus;
        private Button btnInstall;
        private Button btnCopyPath;
        private Button btnClose;

        private bool updatingDest;
        private bool installing;
        private string completedDir;
        private ManualResetEventSlim cancelFlag = new ManualResetEventSlim(false);

        public InstallerForm()
        {
            Text = "Fast Five: The Movie HD - Installer";
            ClientSize = new Size(620, 386);
            FormBorderStyle = FormBorderStyle.FixedDialog;
            MaximizeBox = false;
            StartPosition = FormStartPosition.CenterScreen;
            Font = new Font("Segoe UI", 9F, FontStyle.Regular, GraphicsUnit.Point);
            AutoScaleMode = AutoScaleMode.Dpi;
            try { Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch { }

            Label lblTitle = new Label();
            lblTitle.Text = "Fast Five: The Movie HD - Native PC Setup";
            lblTitle.Font = new Font("Segoe UI", 13F, FontStyle.Bold, GraphicsUnit.Point);
            lblTitle.Location = new Point(20, 14);
            lblTitle.Size = new Size(560, 28);
            Controls.Add(lblTitle);

            Label lblSub = new Label();
            lblSub.Text = "Select your Android APK, GloftF5HP game data folder, and target install folder.";
            lblSub.Location = new Point(20, 44);
            lblSub.Size = new Size(560, 20);
            Controls.Add(lblSub);

            txtApk = AddRow("APK File (.apk):", 80, "", out btnApk);
            txtData = AddRow("Data (GloftF5HP):", 132, "", out btnData);
            txtDest = AddRow("Install Folder:", 184, "C:\\Games\\FastFive", out btnDest);

            lblPreview = new Label();
            lblPreview.Text = "Final path: C:\\Games\\FastFive";
            lblPreview.Location = new Point(142, 212);
            lblPreview.Size = new Size(458, 20);
            lblPreview.AutoEllipsis = true;
            Controls.Add(lblPreview);

            chkDesktop = new CheckBox();
            chkDesktop.Text = "Create Desktop shortcut";
            chkDesktop.Checked = true;
            chkDesktop.Location = new Point(142, 240);
            chkDesktop.Size = new Size(240, 22);
            Controls.Add(chkDesktop);

            progressBar = new ProgressBar();
            progressBar.Location = new Point(20, 276);
            progressBar.Size = new Size(580, 22);
            progressBar.Minimum = 0;
            progressBar.Maximum = 1000;
            Controls.Add(progressBar);

            lblStatus = new Label();
            lblStatus.Text = "Ready. \"Fast Five - Debug Logs.lnk\" will be placed inside the game folder.";
            lblStatus.Location = new Point(20, 304);
            lblStatus.Size = new Size(580, 20);
            lblStatus.AutoEllipsis = true;
            Controls.Add(lblStatus);

            btnCopyPath = new Button();
            btnCopyPath.Text = "Copy Path";
            btnCopyPath.Location = new Point(20, 338);
            btnCopyPath.Size = new Size(106, 30);
            btnCopyPath.Visible = false;
            btnCopyPath.Click += OnCopyPathClick;
            Controls.Add(btnCopyPath);

            btnInstall = new Button();
            btnInstall.Text = "Install";
            btnInstall.Location = new Point(410, 338);
            btnInstall.Size = new Size(92, 30);
            btnInstall.Click += OnInstallClick;
            AcceptButton = btnInstall;
            Controls.Add(btnInstall);

            btnClose = new Button();
            btnClose.Text = "Close";
            btnClose.Location = new Point(508, 338);
            btnClose.Size = new Size(92, 30);
            btnClose.Click += OnCloseClick;
            Controls.Add(btnClose);

            btnApk.Click += delegate { BrowseApk(); };
            btnData.Click += delegate { BrowseDataFolder(); };
            btnDest.Click += delegate { BrowseDestFolder(); };
            txtDest.TextChanged += delegate { if (!updatingDest) UpdateDestPreview(); };
            FormClosing += OnFormClosing;
        }

        private TextBox AddRow(string labelText, int y, string defaultVal, out Button btn)
        {
            Label lbl = new Label();
            lbl.Text = labelText;
            lbl.Location = new Point(20, y + 3);
            lbl.Size = new Size(120, 20);
            Controls.Add(lbl);

            TextBox tb = new TextBox();
            tb.Text = defaultVal;
            tb.Location = new Point(142, y);
            tb.Size = new Size(360, 23);
            Controls.Add(tb);

            btn = new Button();
            btn.Text = "Browse...";
            btn.Location = new Point(510, y - 1);
            btn.Size = new Size(90, 25);
            Controls.Add(btn);
            return tb;
        }

        private void BrowseApk()
        {
            using (OpenFileDialog dlg = new OpenFileDialog())
            {
                dlg.Title = "Select Fast Five HD APK File";
                dlg.Filter = "Android APK (*.apk)|*.apk|All Files (*.*)|*.*";
                if (dlg.ShowDialog(this) == DialogResult.OK)
                {
                    txtApk.Text = dlg.FileName;
                    AutoFillDataNeighbor(Path.GetDirectoryName(dlg.FileName));
                }
            }
        }

        private void AutoFillDataNeighbor(string apkDir)
        {
            if (string.IsNullOrEmpty(apkDir) || !string.IsNullOrWhiteSpace(txtData.Text))
                return;
            string resolved = InstallerEngine.ResolveDataDir(apkDir);
            if (!string.IsNullOrEmpty(resolved))
                txtData.Text = resolved;
        }

        private void BrowseDataFolder()
        {
            using (FolderBrowserDialog dlg = new FolderBrowserDialog())
            {
                dlg.Description = "Select the GloftF5HP Game Data Folder";
                dlg.ShowNewFolderButton = false;
                string cur = txtData.Text.Trim();
                if (!string.IsNullOrEmpty(cur) && Directory.Exists(cur))
                    dlg.SelectedPath = cur;
                if (dlg.ShowDialog(this) == DialogResult.OK)
                    txtData.Text = dlg.SelectedPath;
            }
        }

        private void BrowseDestFolder()
        {
            using (FolderBrowserDialog dlg = new FolderBrowserDialog())
            {
                dlg.Description = "Select Install Base Folder (FastFive will be added)";
                dlg.ShowNewFolderButton = true;
                string cur = txtDest.Text.Trim();
                if (!string.IsNullOrEmpty(cur) && Directory.Exists(cur))
                    dlg.SelectedPath = cur;
                if (dlg.ShowDialog(this) == DialogResult.OK)
                {
                    updatingDest = true;
                    txtDest.Text = InstallerEngine.NormalizeInstallPath(dlg.SelectedPath);
                    updatingDest = false;
                    UpdateDestPreview();
                }
            }
        }

        private void UpdateDestPreview()
        {
            string norm = InstallerEngine.NormalizeInstallPath(txtDest.Text);
            lblPreview.Text = string.IsNullOrEmpty(norm)
                ? "Final path: (select a folder)"
                : "Final path: " + norm;
        }

        private void SetBusy(bool busy)
        {
            installing = busy;
            Control[] inputs = { txtApk, btnApk, txtData, btnData, txtDest, btnDest, chkDesktop, btnInstall };
            foreach (Control c in inputs)
                c.Enabled = !busy;
            btnClose.Text = busy ? "Cancel" : "Close";
        }

        private void OnInstallClick(object sender, EventArgs e)
        {
            if (installing) return;
            if (string.IsNullOrWhiteSpace(txtApk.Text) ||
                string.IsNullOrWhiteSpace(txtData.Text) ||
                string.IsNullOrWhiteSpace(txtDest.Text))
            {
                MessageBox.Show(this, "Please select the APK, GloftF5HP data folder, and installation folder.",
                                "Fast Five HD Installer", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }

            string normalized = InstallerEngine.NormalizeInstallPath(txtDest.Text);
            updatingDest = true;
            txtDest.Text = normalized;
            updatingDest = false;
            UpdateDestPreview();

            InstallJob job = new InstallJob();
            job.ApkPath = txtApk.Text.Trim();
            job.DataDir = txtData.Text.Trim();
            job.DestDir = normalized;
            job.CreateDesktopShortcut = chkDesktop.Checked;

            cancelFlag.Reset();
            btnCopyPath.Visible = false;
            progressBar.Value = 0;
            SetBusy(true);

            Thread t = new Thread(delegate()
            {
                string resultDir = null;
                Exception error = null;
                try
                {
                    resultDir = InstallerEngine.RunInstall(job, cancelFlag, delegate(int pct, string text)
                    {
                        if (IsDisposed) return;
                        try
                        {
                            BeginInvoke((MethodInvoker)delegate
                            {
                                if (pct >= 0 && pct <= 1000) progressBar.Value = pct;
                                lblStatus.Text = text ?? "";
                            });
                        }
                        catch { }
                    });
                }
                catch (Exception ex)
                {
                    error = ex;
                }

                if (IsDisposed) return;
                try
                {
                    BeginInvoke((MethodInvoker)delegate
                    {
                        SetBusy(false);
                        if (error == null && !string.IsNullOrEmpty(resultDir))
                        {
                            completedDir = resultDir;
                            btnCopyPath.Visible = true;
                            progressBar.Value = 1000;
                            lblStatus.Text = "Installation complete!";
                            MessageBox.Show(this,
                                string.Format("Fast Five: The Movie HD installed cleanly to:\n{0}\n\nTo report issues, run \"Fast Five - Debug Logs\" inside the game folder to save fastfive_debug.log.", resultDir),
                                "Installation Complete", MessageBoxButtons.OK, MessageBoxIcon.Information);
                        }
                        else if (error is OperationCanceledException)
                        {
                            progressBar.Value = 0;
                            lblStatus.Text = "Installation cancelled.";
                        }
                        else
                        {
                            progressBar.Value = 0;
                            lblStatus.Text = "Installation failed.";
                            MessageBox.Show(this, error != null ? error.Message : "Unknown error",
                                            "Fast Five HD Setup Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
                        }
                    });
                }
                catch { }
            });
            t.IsBackground = true;
            t.SetApartmentState(ApartmentState.STA);
            t.Start();
        }

        private void OnCopyPathClick(object sender, EventArgs e)
        {
            if (!string.IsNullOrEmpty(completedDir))
            {
                Clipboard.SetText(completedDir);
                lblStatus.Text = "Copied path: " + completedDir;
            }
        }

        private void OnCloseClick(object sender, EventArgs e)
        {
            if (installing)
            {
                cancelFlag.Set();
                lblStatus.Text = "Cancelling...";
            }
            else
            {
                Close();
            }
        }

        private void OnFormClosing(object sender, FormClosingEventArgs e)
        {
            if (installing)
            {
                cancelFlag.Set();
                e.Cancel = true;
            }
        }
    }

    internal static class Program
    {
        private static string NextArg(string[] args, ref int i)
        {
            return (i + 1 < args.Length) ? args[++i] : "";
        }

        [STAThread]
        private static int Main(string[] args)
        {
            bool silent = false, desktopShortcut = false;
            string apk = null, data = null, dir = null;

            for (int i = 0; i < args.Length; i++)
            {
                switch (args[i])
                {
                    case "--silent": silent = true; break;
                    case "--shortcut": desktopShortcut = true; break;
                    case "--apk": apk = NextArg(args, ref i); break;
                    case "--data": data = NextArg(args, ref i); break;
                    case "--dir": dir = NextArg(args, ref i); break;
                }
            }

            if (silent)
            {
                InstallJob job = new InstallJob();
                job.ApkPath = apk;
                job.DataDir = data;
                job.DestDir = dir;
                job.CreateDesktopShortcut = desktopShortcut;
                try
                {
                    string outDir = InstallerEngine.RunInstall(job, null, null);
                    Console.WriteLine("INSTALLED: " + outDir);
                    return 0;
                }
                catch (Exception ex)
                {
                    Console.Error.WriteLine("INSTALL FAILED: " + ex.Message);
                    return 1;
                }
            }

            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new InstallerForm());
            return 0;
        }
    }
}
