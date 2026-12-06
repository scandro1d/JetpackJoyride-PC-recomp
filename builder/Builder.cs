// builder.exe: builds the Jetpack Joyride Deluxe PC port from your own copy of
// the game. It runs the project's scripts in order and shows their output:
//
//   1. scripts\get_toolkit.ps1   clone ps3recomp at the tested commit, apply patches\ps3recomp.patch
//   2. scripts\prepare_game.ps1  extract + decrypt your .pkg files (EBOOT via RPCS3), stage game\ and vfs\
//   3. scripts\lift.ps1          recompile the PS3 code to C++
//   4. scripts\build.ps1         compile JetpackJoyride.exe and put it in the output folder
//                                (default: this folder; elsewhere, game\ and vfs\ are copied along)
//
// C# 5 so the compiler that ships with Windows (.NET Framework 4) builds it:
// see make_builder.ps1. Command line (for unattended runs):
//   builder.exe [/base <pkg>] [/update <pkg>] [/rap <rap>] [/rpcs3 <dir>] [/out <dir>] [/build] [/exit] [/minimized]
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Text;
using System.Threading;
using System.Windows.Forms;

[assembly: System.Reflection.AssemblyTitle("Jetpack Joyride Deluxe PC port builder")]
[assembly: System.Reflection.AssemblyProduct("Jetpack Joyride Deluxe PC port builder")]
[assembly: System.Reflection.AssemblyVersion("1.0.0.0")]

namespace JJBuilder
{
    static class Program
    {
        [STAThread]
        static int Main(string[] args)
        {
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            MainForm f = new MainForm(args);
            Application.Run(f);
            return f.ExitCode;
        }
    }

    class Step
    {
        public string Title, Script, Args;
        public Step(string t, string s, string a) { Title = t; Script = s; Args = a; }
    }

    class MainForm : Form
    {
        public int ExitCode = 0;

        readonly string root;
        readonly string iniPath;
        TextBox tBase, tUpdate, tRap, tRpcs3, tOut, tLog;
        Label lPython, lGit, lVs, lDisk, lStatus;
        Button bBuild, bCancel, bPlay, bFolder, bFind;
        CheckBox cClean;
        ProgressBar progress;
        bool okPython, okGit, okVs;
        int checksPending = 3;

        Process proc;
        volatile bool cancelled;
        bool running;
        StreamWriter logFile;
        readonly object logLock = new object();

        bool argBuild, argExit;

        public MainForm(string[] args)
        {
            root = AppDomain.CurrentDomain.BaseDirectory.TrimEnd('\\');
            iniPath = Path.Combine(root, "builder.ini");

            Text = "Jetpack Joyride Deluxe PC Port - Builder";
            try { Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch { }
            Font = SystemFonts.MessageBoxFont;
            AutoScaleMode = AutoScaleMode.Font;
            ClientSize = new Size(900, 680);
            MinimumSize = new Size(760, 560);
            StartPosition = FormStartPosition.CenterScreen;

            BuildUi();
            LoadIni();
            ParseArgs(args);

            if (!File.Exists(Path.Combine(root, @"scripts\prepare_game.ps1")))
            {
                MessageBox.Show(this, "builder.exe has to stay in the project folder it came in " +
                    "(next to the scripts, tools and project folders).", Text,
                    MessageBoxButtons.OK, MessageBoxIcon.Error);
                bBuild.Enabled = false;
            }
            UpdatePlay();
            Shown += delegate { StartChecks(); };
            FormClosing += OnClosing;
        }

        // ------------------------------------------------------------------ UI
        void BuildUi()
        {
            TableLayoutPanel main = new TableLayoutPanel();
            main.Dock = DockStyle.Fill;
            main.Padding = new Padding(12);
            main.ColumnCount = 1;
            main.RowCount = 6;
            main.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            main.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            main.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            main.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            main.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
            main.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            Controls.Add(main);

            Label intro = new Label();
            intro.AutoSize = true;
            intro.MaximumSize = new Size(860, 0);
            intro.Margin = new Padding(0, 0, 0, 8);
            intro.Text = "Builds the PC port from your own copy of Jetpack Joyride Deluxe (NPUB31615). " +
                "You need the game's .pkg, its 1.02 update .pkg and your .rap license, plus RPCS3 " +
                "with the PS3 firmware installed (used to decrypt the game and for the music decoder). " +
                "Nothing is downloaded except the ps3recomp toolkit and its Python packages.";
            main.Controls.Add(intro, 0, 0);

            // --- inputs
            GroupBox gIn = new GroupBox();
            gIn.Text = "Your files";
            gIn.Dock = DockStyle.Fill;
            gIn.AutoSize = true;
            TableLayoutPanel tin = new TableLayoutPanel();
            tin.Dock = DockStyle.Fill;
            tin.AutoSize = true;
            tin.ColumnCount = 3;
            tin.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            tin.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            tin.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            gIn.Controls.Add(tin);
            tBase = AddFileRow(tin, 0, "Game .pkg:", "PS3 package (*.pkg)|*.pkg|All files (*.*)|*.*", false);
            tUpdate = AddFileRow(tin, 1, "1.02 update .pkg:", "PS3 package (*.pkg)|*.pkg|All files (*.*)|*.*", false);
            tRap = AddFileRow(tin, 2, "License .rap:", "License (*.rap)|*.rap|All files (*.*)|*.*", false);
            tRpcs3 = AddFileRow(tin, 3, "RPCS3 folder:", "Choose your RPCS3 folder (the one with rpcs3.exe)", true);
            bFind = new Button();
            bFind.Text = "Find game files in a folder...";
            bFind.AutoSize = true;
            bFind.Click += delegate { FindInFolder(); };
            tin.Controls.Add(bFind, 1, 4);
            main.Controls.Add(gIn, 0, 1);

            // --- output
            GroupBox gOut = new GroupBox();
            gOut.Text = "Where to build the game";
            gOut.Dock = DockStyle.Fill;
            gOut.AutoSize = true;
            TableLayoutPanel tout = new TableLayoutPanel();
            tout.Dock = DockStyle.Fill;
            tout.AutoSize = true;
            tout.ColumnCount = 4;
            tout.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            tout.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            tout.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            tout.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            gOut.Controls.Add(tout);
            tOut = AddFileRow(tout, 0, "JetpackJoyride.exe in:", "Choose where JetpackJoyride.exe should be built", true);
            tOut.Text = root;
            tOut.TextChanged += delegate { UpdatePlay(); };
            Button bDef = new Button();
            bDef.Text = "Default";
            bDef.AutoSize = true;
            bDef.Click += delegate { tOut.Text = root; };
            tout.Controls.Add(bDef, 3, 0);
            Label outNote = new Label();
            outNote.AutoSize = true;
            outNote.Text = "Default is this folder. Any other folder gets its own copy of the game data (about 120 MB) so it runs on its own.";
            tout.Controls.Add(outNote, 1, 1);
            tout.SetColumnSpan(outNote, 3);
            main.Controls.Add(gOut, 0, 2);

            // --- prerequisites
            GroupBox gReq = new GroupBox();
            gReq.Text = "Needed on this PC";
            gReq.Dock = DockStyle.Fill;
            gReq.AutoSize = true;
            FlowLayoutPanel req = new FlowLayoutPanel();
            req.Dock = DockStyle.Fill;
            req.AutoSize = true;
            req.FlowDirection = FlowDirection.TopDown;
            req.WrapContents = false;
            lPython = ReqLabel(req, "Python 3.10+ (python.org, \"Add to PATH\" ticked): checking...");
            lGit = ReqLabel(req, "Git: checking...");
            lVs = ReqLabel(req, "Visual Studio 2022 or newer (or its Build Tools) with C++ and \"C++ Clang tools for Windows\": checking...");
            lDisk = ReqLabel(req, "Free disk space (about 3 GB): checking...");
            gReq.Controls.Add(req);
            main.Controls.Add(gReq, 0, 3);

            // --- log
            tLog = new TextBox();
            tLog.Multiline = true;
            tLog.ReadOnly = true;
            tLog.ScrollBars = ScrollBars.Both;
            tLog.WordWrap = false;
            tLog.Dock = DockStyle.Fill;
            tLog.Font = new Font("Consolas", 9f);
            tLog.BackColor = Color.FromArgb(24, 24, 24);
            tLog.ForeColor = Color.FromArgb(220, 220, 220);
            tLog.Margin = new Padding(0, 8, 0, 8);
            main.Controls.Add(tLog, 0, 4);

            // --- bottom bar
            TableLayoutPanel bar = new TableLayoutPanel();
            bar.Dock = DockStyle.Fill;
            bar.AutoSize = true;
            bar.ColumnCount = 6;
            bar.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            for (int i = 0; i < 5; i++) bar.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            lStatus = new Label();
            lStatus.AutoSize = true;
            lStatus.Anchor = AnchorStyles.Left;
            lStatus.Text = "Ready.";
            progress = new ProgressBar();
            progress.Width = 160;
            progress.Maximum = 4;
            progress.Anchor = AnchorStyles.Right;
            cClean = new CheckBox();
            cClean.Text = "Delete temporary files when done";
            cClean.AutoSize = true;
            cClean.Checked = true;
            cClean.Anchor = AnchorStyles.Right;
            bBuild = MakeButton("Build");
            bBuild.Click += delegate { StartBuild(); };
            bCancel = MakeButton("Cancel");
            bCancel.Enabled = false;
            bCancel.Click += delegate { CancelBuild(); };
            bPlay = MakeButton("Play");
            bPlay.Click += delegate { Play(); };
            bFolder = MakeButton("Open folder");
            bFolder.Click += delegate { string d = Directory.Exists(OutDir) ? OutDir : root; Process.Start("explorer.exe", "\"" + d + "\""); };
            TableLayoutPanel left = new TableLayoutPanel();
            left.AutoSize = true;
            left.ColumnCount = 1;
            left.Dock = DockStyle.Fill;
            left.Controls.Add(lStatus, 0, 0);
            left.Controls.Add(cClean, 0, 1);
            bar.Controls.Add(left, 0, 0);
            bar.Controls.Add(progress, 1, 0);
            bar.Controls.Add(bBuild, 2, 0);
            bar.Controls.Add(bCancel, 3, 0);
            bar.Controls.Add(bPlay, 4, 0);
            bar.Controls.Add(bFolder, 5, 0);
            main.Controls.Add(bar, 0, 5);
            AcceptButton = bBuild;
        }

        static Button MakeButton(string text)
        {
            Button b = new Button();
            b.Text = text;
            b.AutoSize = true;
            b.MinimumSize = new Size(90, 30);
            b.Anchor = AnchorStyles.Right;
            b.Margin = new Padding(6, 3, 0, 3);
            return b;
        }

        static Label ReqLabel(Control parent, string text)
        {
            Label l = new Label();
            l.AutoSize = true;
            l.Text = text;
            l.Margin = new Padding(3, 2, 3, 2);
            parent.Controls.Add(l);
            return l;
        }

        // filter: the file dialog's filter, or for a folder row the folder dialog's description
        TextBox AddFileRow(TableLayoutPanel t, int row, string label, string filter, bool folder)
        {
            Label l = new Label();
            l.Text = label;
            l.AutoSize = true;
            l.Anchor = AnchorStyles.Left;
            TextBox tb = new TextBox();
            tb.Dock = DockStyle.Fill;
            Button b = new Button();
            b.Text = "Browse...";
            b.AutoSize = true;
            b.Click += delegate
            {
                if (folder)
                {
                    using (FolderBrowserDialog d = new FolderBrowserDialog())
                    {
                        d.Description = filter;
                        if (Directory.Exists(tb.Text)) d.SelectedPath = tb.Text;
                        if (d.ShowDialog(this) == DialogResult.OK) tb.Text = d.SelectedPath;
                    }
                }
                else
                {
                    using (OpenFileDialog d = new OpenFileDialog())
                    {
                        d.Filter = filter;
                        if (File.Exists(tb.Text)) d.FileName = tb.Text;
                        if (d.ShowDialog(this) == DialogResult.OK) tb.Text = d.FileName;
                    }
                }
            };
            t.Controls.Add(l, 0, row);
            t.Controls.Add(tb, 1, row);
            t.Controls.Add(b, 2, row);
            return tb;
        }

        // --------------------------------------------------------- settings
        void LoadIni()
        {
            string rp = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), @"Downloads\RPCS3");
            if (File.Exists(Path.Combine(rp, "rpcs3.exe"))) tRpcs3.Text = rp;
            if (!File.Exists(iniPath)) return;
            foreach (string line in File.ReadAllLines(iniPath))
            {
                int i = line.IndexOf('=');
                if (i <= 0) continue;
                string k = line.Substring(0, i).Trim(), v = line.Substring(i + 1).Trim();
                if (k == "base") tBase.Text = v;
                else if (k == "update") tUpdate.Text = v;
                else if (k == "rap") tRap.Text = v;
                else if (k == "rpcs3") tRpcs3.Text = v;
                else if (k == "clean") cClean.Checked = v != "0";
                else if (k == "out" && v.Length > 0) tOut.Text = v;
            }
        }

        void SaveIni()
        {
            try
            {
                File.WriteAllLines(iniPath, new string[] {
                    "base=" + tBase.Text.Trim(), "update=" + tUpdate.Text.Trim(),
                    "rap=" + tRap.Text.Trim(), "rpcs3=" + tRpcs3.Text.Trim(),
                    "clean=" + (cClean.Checked ? "1" : "0"),
                    "out=" + (SameDir(OutDir, root) ? "" : OutDir) });
            }
            catch { }
        }

        void ParseArgs(string[] a)
        {
            for (int i = 0; i < a.Length; i++)
            {
                string k = a[i].ToLowerInvariant().TrimStart('/', '-');
                string v = i + 1 < a.Length ? a[i + 1] : "";
                if (k == "base") { tBase.Text = v; i++; }
                else if (k == "update") { tUpdate.Text = v; i++; }
                else if (k == "rap") { tRap.Text = v; i++; }
                else if (k == "rpcs3") { tRpcs3.Text = v; i++; }
                else if (k == "out") { tOut.Text = v; i++; }
                else if (k == "build") argBuild = true;
                else if (k == "exit") argExit = true;
                else if (k == "minimized") WindowState = FormWindowState.Minimized;
                else if (k == "keep") cClean.Checked = false;
            }
        }

        void FindInFolder()
        {
            using (FolderBrowserDialog d = new FolderBrowserDialog())
            {
                d.Description = "Choose the folder with your game .pkg files and .rap";
                if (d.ShowDialog(this) != DialogResult.OK) return;
                string[] pkgs = Directory.GetFiles(d.SelectedPath, "*.pkg");
                string[] raps = Directory.GetFiles(d.SelectedPath, "*.rap");
                string basePkg = null, upd = null;
                foreach (string p in pkgs)
                {
                    string n = Path.GetFileName(p).ToLowerInvariant();
                    if (n.Contains("update") || n.Contains("102") || n.Contains("patch")) upd = p;
                }
                foreach (string p in pkgs)
                    if (p != upd && (basePkg == null || new FileInfo(p).Length > new FileInfo(basePkg).Length)) basePkg = p;
                if (upd == null && pkgs.Length == 2)   // no name hint: the update is the smaller one
                    upd = pkgs[0] == basePkg ? pkgs[1] : pkgs[0];
                if (basePkg != null) tBase.Text = basePkg;
                if (upd != null) tUpdate.Text = upd;
                if (raps.Length > 0) tRap.Text = raps[0];
                if (basePkg == null || upd == null || raps.Length == 0)
                    MessageBox.Show(this, "Found " + pkgs.Length + " .pkg and " + raps.Length +
                        " .rap file(s) there. Fill in anything missing with Browse.", Text);
            }
        }

        // ------------------------------------------------------ prerequisites
        static string RunCapture(string file, string args, int timeoutMs)
        {
            try
            {
                ProcessStartInfo si = new ProcessStartInfo(file, args);
                si.UseShellExecute = false;
                si.RedirectStandardOutput = true;
                si.RedirectStandardError = true;
                si.CreateNoWindow = true;
                using (Process p = Process.Start(si))
                {
                    string o = p.StandardOutput.ReadToEnd();
                    p.StandardError.ReadToEnd();
                    if (!p.WaitForExit(timeoutMs)) { try { p.Kill(); } catch { } return null; }
                    return p.ExitCode == 0 ? o.Trim() : null;
                }
            }
            catch { return null; }
        }

        void SetReq(Label l, bool ok, string text)
        {
            if (IsDisposed) return;
            BeginInvoke((MethodInvoker)delegate
            {
                l.Text = (ok ? "OK  " : "MISSING  ") + text;
                l.ForeColor = ok ? Color.FromArgb(0, 120, 0) : Color.FromArgb(190, 0, 0);
                if (--checksPending == 0 && argBuild) { argBuild = false; StartBuild(); }
            });
        }

        void StartChecks()
        {
            try
            {
                DriveInfo di = new DriveInfo(Path.GetPathRoot(root));
                double gb = di.AvailableFreeSpace / 1073741824.0;
                lDisk.Text = (gb >= 3 ? "OK  " : "LOW  ") + string.Format("Free disk space: {0:0.0} GB (needs about 3 GB)", gb);
                lDisk.ForeColor = gb >= 3 ? Color.FromArgb(0, 120, 0) : Color.FromArgb(190, 120, 0);
            }
            catch { lDisk.Text = "Free disk space: unknown (needs about 3 GB)"; }

            ThreadPool.QueueUserWorkItem(delegate
            {
                string v = RunCapture("python", "-c \"import sys;print('%d.%d' % sys.version_info[:2])\"", 20000);
                okPython = false;
                if (v != null)
                {
                    string[] p = v.Split('.');
                    int maj, min;
                    okPython = p.Length == 2 && int.TryParse(p[0], out maj) && int.TryParse(p[1], out min) &&
                               (maj > 3 || (maj == 3 && min >= 10));
                }
                SetReq(lPython, okPython, v == null
                    ? "Python 3.10+ not found. Install it from python.org with \"Add python.exe to PATH\" ticked."
                    : "Python " + v + (okPython ? "" : " is too old: install 3.10 or newer."));
            });
            ThreadPool.QueueUserWorkItem(delegate
            {
                string v = RunCapture("git", "--version", 20000);
                okGit = v != null;
                SetReq(lGit, okGit, okGit ? v : "Git not found. Install it from git-scm.com.");
            });
            ThreadPool.QueueUserWorkItem(delegate
            {
                string vswhere = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86),
                    @"Microsoft Visual Studio\Installer\vswhere.exe");
                string vs = File.Exists(vswhere) ? RunCapture(vswhere,
                    "-latest -products * -requires Microsoft.VisualStudio.Component.VC.Llvm.Clang -property installationPath", 30000) : null;
                okVs = !string.IsNullOrEmpty(vs);
                SetReq(lVs, okVs, okVs ? "Visual Studio with C++ Clang tools: " + vs.Split('\n')[0].Trim()
                    : "Visual Studio 2022 or newer with \"Desktop development with C++\" and \"C++ Clang tools for Windows\" not found " +
                      "(the free Community edition or Build Tools work; add both in the Visual Studio Installer).");
            });
        }

        // -------------------------------------------------------------- build
        string CheckInputs()
        {
            if (!okPython || !okGit || !okVs)
                return "Install what is marked MISSING under \"Needed on this PC\" first, then restart builder.exe.";
            if (!File.Exists(tBase.Text.Trim())) return "Choose the game's .pkg file.";
            if (!File.Exists(tUpdate.Text.Trim())) return "Choose the 1.02 update .pkg file.";
            if (!File.Exists(tRap.Text.Trim())) return "Choose your .rap license file.";
            if (Path.GetFullPath(tBase.Text.Trim()) == Path.GetFullPath(tUpdate.Text.Trim()))
                return "The game .pkg and the update .pkg are the same file.";
            string rp = tRpcs3.Text.Trim();
            if (!File.Exists(Path.Combine(rp, "rpcs3.exe"))) return "Choose your RPCS3 folder (the one with rpcs3.exe).";
            if (!File.Exists(Path.Combine(rp, @"dev_flash\sys\external\flashATRAC.pic")))
                return "RPCS3 has no PS3 firmware installed. In RPCS3 use File > Install Firmware, then try again.";
            if (root.IndexOf('\'') >= 0 || root.IndexOf('`') >= 0)
                return "Move the project to a folder whose path has no ' or ` characters.";
            string od = tOut.Text.Trim();
            if (od.Length == 0) return "Choose where to build JetpackJoyride.exe (Default puts it in this folder).";
            try { if (!Path.IsPathRooted(od)) return "Give the output folder as a full path, e.g. C:\\Games\\JetpackJoyride."; Path.GetFullPath(od); }
            catch { return "The output folder is not a valid path."; }
            if (od.IndexOf('"') >= 0) return "The output folder path cannot contain \" characters.";
            // A folder that already has something else in it: ask (a previous build there is fine).
            if (!SameDir(OutDir, root) && Directory.Exists(OutDir) &&
                Directory.GetFileSystemEntries(OutDir).Length > 0 &&
                !File.Exists(Path.Combine(OutDir, "JetpackJoyride.exe")))
            {
                if (!argExit && MessageBox.Show(this, OutDir + " is not empty. Build the game into it anyway?", Text,
                        MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes)
                    return "Choose an empty folder (or a new one) for the game.";
            }
            return null;
        }

        static string Q(string s)
        {
            s = s.Trim().TrimEnd('\\');
            if (s.EndsWith(":")) s += "\\.";   // a drive root: "D:\" would escape the closing quote
            return "\"" + s + "\"";
        }

        static bool SameDir(string a, string b)
        {
            try { return string.Equals(Path.GetFullPath(a).TrimEnd('\\'), Path.GetFullPath(b).TrimEnd('\\'), StringComparison.OrdinalIgnoreCase); }
            catch { return false; }
        }

        string OutDir
        {
            get
            {
                string s = tOut.Text.Trim();
                try { return s.Length > 0 && Path.IsPathRooted(s) ? Path.GetFullPath(s) : root; } catch { return root; }
            }
        }

        void StartBuild()
        {
            if (running) return;
            string err = CheckInputs();
            if (err != null)
            {
                if (argExit) { ExitCode = 2; AppendLog("Cannot start: " + err); Close(); return; }
                MessageBox.Show(this, err, Text, MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }
            SaveIni();
            List<Step> steps = new List<Step>();
            steps.Add(new Step("Getting the ps3recomp toolkit", @"scripts\get_toolkit.ps1", ""));
            steps.Add(new Step("Extracting and decrypting your game files", @"scripts\prepare_game.ps1",
                "-BasePkg " + Q(tBase.Text) + " -UpdatePkg " + Q(tUpdate.Text) + " -Rap " + Q(tRap.Text) +
                " -Rpcs3 " + Q(tRpcs3.Text)));
            steps.Add(new Step("Recompiling the game code (a few minutes)", @"scripts\lift.ps1", ""));
            steps.Add(new Step("Compiling JetpackJoyride.exe (this is the long one)", @"scripts\build.ps1", "-OutDir " + Q(OutDir)));
            bool clean = cClean.Checked;

            running = true;
            cancelled = false;
            SetBusy(true);
            tLog.Clear();
            try { logFile = new StreamWriter(Path.Combine(root, "builder.log"), false, new UTF8Encoding(false)); logFile.AutoFlush = true; }
            catch { logFile = null; }
            progress.Value = 0;

            Thread t = new Thread(delegate () { RunSteps(steps, clean); });
            t.IsBackground = true;
            t.Start();
        }

        void RunSteps(List<Step> steps, bool clean)
        {
            DateTime t0 = DateTime.Now;
            bool ok = true;
            for (int i = 0; i < steps.Count && ok; i++)
            {
                Step s = steps[i];
                int n = i;
                UI(delegate { lStatus.Text = string.Format("Step {0} of {1}: {2}...", n + 1, steps.Count, s.Title); progress.Value = n; });
                AppendLog("");
                AppendLog("==== Step " + (i + 1) + " of " + steps.Count + ": " + s.Title + " ====");
                int code = RunScript(s.Script, s.Args);
                if (cancelled) { ok = false; break; }
                if (code != 0) { ok = false; AppendLog("!!!! " + s.Title + " failed (exit code " + code + ")."); }
            }
            if (ok && clean)
            {
                AppendLog("Removing temporary files (work\\)...");
                try { Directory.Delete(Path.Combine(root, "work"), true); } catch (Exception e) { AppendLog("  could not remove work\\: " + e.Message); }
            }
            TimeSpan dt = DateTime.Now - t0;
            string exe = ExePath;
            string done = cancelled ? "Cancelled."
                : ok ? string.Format("Done in {0} min. Click Play, or run {1}.", (int)dt.TotalMinutes, exe)
                     : "Build failed. The log above (also saved as builder.log) says where.";
            AppendLog("");
            AppendLog(done);
            ExitCode = ok ? 0 : (cancelled ? 3 : 1);
            UI(delegate
            {
                running = false;
                lStatus.Text = done;
                progress.Value = ok ? progress.Maximum : progress.Value;
                SetBusy(false);
                UpdatePlay();
                lock (logLock) { if (logFile != null) { logFile.Dispose(); logFile = null; } }
                if (argExit) Close();
                else if (ok) MessageBox.Show(this, "The PC port is built. Click Play to start it.", Text, MessageBoxButtons.OK, MessageBoxIcon.Information);
                else if (!cancelled) MessageBox.Show(this, done, Text, MessageBoxButtons.OK, MessageBoxIcon.Error);
            });
        }

        int RunScript(string script, string args)
        {
            ProcessStartInfo si = new ProcessStartInfo("powershell.exe",
                "-NoProfile -ExecutionPolicy Bypass -File \"" + Path.Combine(root, script) + "\" " + args);
            si.WorkingDirectory = root;
            si.UseShellExecute = false;
            si.RedirectStandardOutput = true;
            si.RedirectStandardError = true;
            si.CreateNoWindow = true;
            si.StandardOutputEncoding = Encoding.UTF8;
            si.StandardErrorEncoding = Encoding.UTF8;
            si.EnvironmentVariables["PYTHONUNBUFFERED"] = "1";
            si.EnvironmentVariables["PYTHONIOENCODING"] = "utf-8";
            si.EnvironmentVariables["GIT_TERMINAL_PROMPT"] = "0";
            try
            {
                using (Process p = new Process())
                {
                    p.StartInfo = si;
                    p.OutputDataReceived += delegate (object o, DataReceivedEventArgs e) { if (e.Data != null) AppendLog(e.Data); };
                    p.ErrorDataReceived += delegate (object o, DataReceivedEventArgs e) { if (e.Data != null) AppendLog(e.Data); };
                    p.Start();
                    proc = p;
                    p.BeginOutputReadLine();
                    p.BeginErrorReadLine();
                    p.WaitForExit();
                    proc = null;
                    return p.ExitCode;
                }
            }
            catch (Exception e)
            {
                AppendLog("Could not start PowerShell: " + e.Message);
                return -1;
            }
        }

        void CancelBuild()
        {
            if (!running) return;
            if (MessageBox.Show(this, "Stop the build? You can start it again later.", Text,
                    MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return;
            cancelled = true;
            KillTree();
        }

        void KillTree()
        {
            Process p = proc;
            if (p == null) return;
            try
            {
                Process k = Process.Start(new ProcessStartInfo("taskkill", "/T /F /PID " + p.Id) { CreateNoWindow = true, UseShellExecute = false });
                k.WaitForExit(10000);
            }
            catch { }
        }

        void OnClosing(object sender, FormClosingEventArgs e)
        {
            if (!running) { SaveIni(); return; }
            if (!argExit && MessageBox.Show(this, "A build is running. Stop it and close?", Text,
                    MessageBoxButtons.YesNo, MessageBoxIcon.Warning) != DialogResult.Yes) { e.Cancel = true; return; }
            cancelled = true;
            KillTree();
        }

        void SetBusy(bool busy)
        {
            bBuild.Enabled = !busy;
            bCancel.Enabled = busy;
            bFind.Enabled = !busy;
            tBase.ReadOnly = tUpdate.ReadOnly = tRap.ReadOnly = tRpcs3.ReadOnly = tOut.ReadOnly = busy;
            cClean.Enabled = !busy;
            if (busy) bPlay.Enabled = false;
        }

        string ExePath { get { return Path.Combine(OutDir, "JetpackJoyride.exe"); } }

        void UpdatePlay()
        {
            bPlay.Enabled = !running && File.Exists(ExePath) && File.Exists(Path.Combine(OutDir, @"game\EBOOT.ELF"));
        }

        void Play()
        {
            UpdatePlay();
            if (!bPlay.Enabled) return;
            ProcessStartInfo si = new ProcessStartInfo(ExePath);
            si.WorkingDirectory = OutDir;
            si.UseShellExecute = false;
            try { Process.Start(si); }
            catch (Exception e) { MessageBox.Show(this, "Could not start the game: " + e.Message, Text); }
        }

        // ---------------------------------------------------------------- log
        readonly StringBuilder pending = new StringBuilder();
        bool flushQueued;

        void AppendLog(string line)
        {
            lock (logLock)
            {
                if (logFile != null) { try { logFile.WriteLine(line); } catch { } }
                pending.Append(line).Append("\r\n");
                if (flushQueued || !IsHandleCreated) return;
                flushQueued = true;
            }
            try { BeginInvoke((MethodInvoker)FlushLog); } catch { }
        }

        void FlushLog()
        {
            string s;
            lock (logLock) { s = pending.ToString(); pending.Length = 0; flushQueued = false; }
            if (s.Length == 0) return;
            if (tLog.TextLength > 2000000) tLog.Text = tLog.Text.Substring(tLog.TextLength - 1000000);
            tLog.AppendText(s);
        }

        void UI(MethodInvoker m)
        {
            try { if (!IsDisposed) BeginInvoke(m); } catch { }
        }
    }
}
