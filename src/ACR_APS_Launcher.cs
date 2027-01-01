// ============================================================================
// ACR_APS_Launcher.cs — Standalone 1-Click Installer, Hotfix Manager & Launcher
// Mod: AC: Advanced Puppeteering System (ACR_APS v6.16 — Phase 2)
//
// Features:
//   - Modern custom-drawn dark Animus UI (4 pages: Install & Launch,
//     Hotfixes (.acrhf), 31-key Player Settings, Controls & Guide)
//   - Zero external DLL dependencies (.NET Framework 4.x WinForms + pure C# LZO2A)
//   - Zero process-injection APIs (Defender-clean pure file installer)
//   - Full Phase-2 12-FID DataPC.forge direct patcher:
//       [30] Game Fix (966 subfiles), [29] Arno Loco (108 subfiles, always),
//       [29] Optional Camera 9403 v8.5 (+44 subfiles), 10x Ezio/Altair Outfits (6 shared)
//   - Modular .acrhf Hotfix Engine (ACRHF01 + ACRPKP02 multi-FID delta):
//       * ASI-only hotfixes apply in <0.5s touching 0 bytes of DataPC.forge
//       * Forge-delta hotfixes rebuild cleanly from pristine vanilla backup (0 bloat)
//       * Drag-and-drop .acrhf support + 1-click Rollback Last Hotfix
//   - Automatic legacy ACR_UnityParkour.asi cleanup (prevents double-load)
//   - Full headless CLI (--info, --self-test, --apply-hotfix, --rollback-hotfix,
//     --self-test-uninstall, --capture-ui) for automated E2E verification
// ============================================================================
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Drawing.Text;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Windows.Forms;
using Microsoft.Win32;

[assembly: AssemblyTitle("AC: Advanced Puppeteering System Launcher")]
[assembly: AssemblyDescription("1-Click Installer, Hotfix Manager & Settings for AC: Advanced Puppeteering System (ACR_APS)")]
[assembly: AssemblyCompany("skrapp39")]
[assembly: AssemblyProduct("AC: Advanced Puppeteering System")]
[assembly: AssemblyCopyright("Copyright (C) 2026 skrapp39 (GNU GPLv3)")]
[assembly: AssemblyVersion("6.16.0.0")]
[assembly: AssemblyFileVersion("6.16.0.0")]

namespace AcrApsLauncher
{
    internal static class Program
    {
        [DllImport("user32.dll")]
        private static extern bool SetProcessDPIAware();

        [STAThread]
        private static int Main(string[] args)
        {
            if (args != null && args.Length > 0)
            {
                string cmd = args[0].ToLowerInvariant();
                if (cmd == "--self-test" || cmd == "--self-test-uninstall" || cmd == "--info" ||
                    cmd == "--apply-hotfix" || cmd == "--rollback-hotfix")
                {
                    return RunHeadlessCli(args);
                }
                if (cmd == "--capture-ui" && args.Length >= 2)
                {
                    try { SetProcessDPIAware(); } catch { }
                    Application.EnableVisualStyles();
                    Application.SetCompatibleTextRenderingDefault(false);
                    return CaptureUiPreview(args[1]);
                }
            }

            try { SetProcessDPIAware(); } catch { }
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);

            string initialDir = null;
            string initialHotfix = null;
            if (args != null)
            {
                for (int i = 0; i < args.Length; i++)
                {
                    if (string.Equals(args[i], "--game-dir", StringComparison.OrdinalIgnoreCase) && i + 1 < args.Length)
                    {
                        initialDir = args[++i];
                    }
                    else if (args[i].EndsWith(".acrhf", StringComparison.OrdinalIgnoreCase) && File.Exists(args[i]))
                    {
                        initialHotfix = args[i];
                    }
                }
            }

            Application.Run(new LauncherForm(initialDir, initialHotfix));
            return 0;
        }

        private static int CaptureUiPreview(string outDir)
        {
            try
            {
                Directory.CreateDirectory(outDir);
                using (LauncherForm form = new LauncherForm(null, null))
                {
                    form.StartPosition = FormStartPosition.Manual;
                    form.Location = new Point(-32000, -32000);
                    form.ShowInTaskbar = false;
                    form.Show();
                    for (int page = 0; page < 4; page++)
                    {
                        form.SelectPage(page);
                        form.PerformLayout();
                        Application.DoEvents();
                        using (Bitmap bmp = new Bitmap(form.Width, form.Height))
                        {
                            form.DrawClientToBitmap(bmp);
                            bmp.Save(Path.Combine(outDir, "ui_page_" + page + ".png"), ImageFormat.Png);
                        }
                    }
                    form.Close();
                }
                return 0;
            }
            catch (Exception ex)
            {
                try { File.WriteAllText(Path.Combine(outDir, "capture_err.txt"), ex.ToString()); } catch { }
                return 1;
            }
        }

        private static int RunHeadlessCli(string[] args)
        {
            try { Console.OutputEncoding = new UTF8Encoding(false); } catch { }
            string cmd = args[0].ToLowerInvariant();
            string logPath = null;
            List<string> posArgs = new List<string>();
            bool installCamera = true;
            bool preserveIni = false;

            for (int i = 1; i < args.Length; i++)
            {
                string a = args[i];
                if (string.Equals(a, "--no-camera", StringComparison.OrdinalIgnoreCase))
                {
                    installCamera = false;
                }
                else if (string.Equals(a, "--preserve-ini", StringComparison.OrdinalIgnoreCase))
                {
                    preserveIni = true;
                }
                else if (string.Equals(a, "--log", StringComparison.OrdinalIgnoreCase) && i + 1 < args.Length)
                {
                    logPath = args[++i];
                }
                else if (!a.StartsWith("--", StringComparison.Ordinal))
                {
                    posArgs.Add(a);
                }
            }

            List<string> lines = new List<string>();
            Action<string> emit = delegate(string msg)
            {
                lines.Add(msg);
                try { Console.WriteLine(msg); } catch { }
            };

            int exitCode = 0;
            try
            {
                PayloadBundle bundle = PayloadBundle.LoadFromEmbeddedResource();
                if (cmd == "--info")
                {
                    emit("MOD_NAME=" + bundle.ModName);
                    emit("VERSION=" + bundle.Version);
                    emit("TAG=" + bundle.BuildTag);
                    emit("PATCH30_COUNT=" + bundle.Patch30Count);
                    emit("PATCH29_LOCO_COUNT=" + bundle.Patch29LocoCount);
                    emit("PATCH29_CAM_COUNT=" + bundle.Patch29CamCount);
                    emit("PATCH_EZIO_COUNT=" + bundle.PatchEzioCount);
                    emit("SHA256_ASI=" + bundle.ExpectedSha256("asi"));
                    emit("SHA256_INI=" + bundle.ExpectedSha256("ini"));
                    emit("SHA256_DINPUT8=" + bundle.ExpectedSha256("dinput8"));
                    emit("SHA256_PATCH30=" + bundle.ExpectedSha256("patch30"));
                    emit("SHA256_PATCH29_LOCO=" + bundle.ExpectedSha256("patch29_loco"));
                    emit("SHA256_PATCH29_CAM=" + bundle.ExpectedSha256("patch29_cam"));
                    emit("SHA256_PATCH_EZIO=" + bundle.ExpectedSha256("patch_ezio"));
                }
                else if (cmd == "--self-test")
                {
                    if (posArgs.Count < 1) throw new ArgumentException("Missing <gameDir> for --self-test");
                    ModInstaller.Install(bundle, posArgs[0], installCamera, preserveIni, delegate(int pct, string status)
                    {
                        emit(string.Format(CultureInfo.InvariantCulture, "[{0,3}%] {1}", pct, status));
                    });
                    emit("SELF_TEST_INSTALL_PASS");
                }
                else if (cmd == "--apply-hotfix")
                {
                    if (posArgs.Count < 2) throw new ArgumentException("Usage: --apply-hotfix <gameDir> <file.acrhf>");
                    HotfixApplyResult res = HotfixEngine.ApplyHotfix(posArgs[0], posArgs[1], delegate(int pct, string status)
                    {
                        emit(string.Format(CultureInfo.InvariantCulture, "[{0,3}%] {1}", pct, status));
                    });
                    emit("HOTFIX_APPLIED_ID=" + res.HotfixId);
                    emit("HOTFIX_ACTIVE_VERSION=" + res.ActiveVersion);
                    emit("HOTFIX_FORGE_TOUCHED=" + (res.ForgeRebuilt ? "1" : "0"));
                    emit("SELF_TEST_HOTFIX_APPLY_PASS");
                }
                else if (cmd == "--rollback-hotfix")
                {
                    if (posArgs.Count < 1) throw new ArgumentException("Usage: --rollback-hotfix <gameDir>");
                    HotfixRollbackResult res = HotfixEngine.RollbackLastHotfix(posArgs[0], delegate(int pct, string status)
                    {
                        emit(string.Format(CultureInfo.InvariantCulture, "[{0,3}%] {1}", pct, status));
                    });
                    emit("HOTFIX_ROLLED_BACK_ID=" + res.PoppedHotfixId);
                    emit("HOTFIX_ACTIVE_VERSION=" + res.ActiveVersion);
                    emit("HOTFIX_FORGE_TOUCHED=" + (res.ForgeRebuilt ? "1" : "0"));
                    emit("SELF_TEST_HOTFIX_ROLLBACK_PASS");
                }
                else if (cmd == "--self-test-uninstall")
                {
                    if (posArgs.Count < 1) throw new ArgumentException("Missing <gameDir> for --self-test-uninstall");
                    ModInstaller.Uninstall(posArgs[0], delegate(int pct, string status)
                    {
                        emit(string.Format(CultureInfo.InvariantCulture, "[{0,3}%] {1}", pct, status));
                    });
                    emit("SELF_TEST_UNINSTALL_PASS");
                }
            }
            catch (Exception ex)
            {
                emit("ERROR: " + ex.Message);
                emit(ex.StackTrace ?? "");
                exitCode = 1;
            }

            if (!string.IsNullOrEmpty(logPath))
            {
                try { File.WriteAllLines(logPath, lines.ToArray(), Encoding.UTF8); } catch { }
            }
            return exitCode;
        }
    }

    // ========================================================================
    // Embedded Payload Loader & Integrity Verifier (Phase 2 — 12 FIDs)
    // ========================================================================
    internal sealed class PayloadBundle
    {
        public string ModName { get; private set; }
        public string Version { get; private set; }
        public string BuildTag { get; private set; }
        public int Patch30Count { get; private set; }
        public int Patch29LocoCount { get; private set; }
        public int Patch29CamCount { get; private set; }
        public int PatchEzioCount { get; private set; }
        public byte[] AsiBytes { get; private set; }
        public byte[] IniBytes { get; private set; }
        public byte[] Dinput8Bytes { get; private set; }
        public byte[] Patch30Bytes { get; private set; }
        public byte[] Patch29LocoBytes { get; private set; }
        public byte[] Patch29CamBytes { get; private set; }
        public byte[] PatchEzioBytes { get; private set; }
        private readonly Dictionary<string, string> _manifest;

        private PayloadBundle(Dictionary<string, string> manifest)
        {
            _manifest = manifest;
        }

        public string ExpectedSha256(string key)
        {
            string val;
            return _manifest.TryGetValue("Sha256_" + key, out val) ? val : "";
        }

        public static PayloadBundle LoadFromEmbeddedResource()
        {
            Assembly asm = Assembly.GetExecutingAssembly();
            Stream resStream = null;
            string exeDir = Path.GetDirectoryName(asm.Location) ?? AppDomain.CurrentDomain.BaseDirectory;
            string sidecarPath = Path.Combine(exeDir, "ACR_APS_Data.zip");
            if (File.Exists(sidecarPath))
            {
                resStream = new FileStream(sidecarPath, FileMode.Open, FileAccess.Read, FileShare.Read);
            }
            else
            {
                resStream = asm.GetManifestResourceStream("ACR_PAYLOAD.zip");
            }
            if (resStream == null)
            {
                throw new InvalidOperationException(
                    "Mod data package (ACR_APS_Data.zip) was not found next to ACR_APS_Launcher.exe.\n\n" +
                    "Please extract ALL files from AC_Advanced_Puppeteering_System.zip into a folder first, then run ACR_APS_Launcher.exe.");
            }

            using (resStream)
            using (ZipArchive zip = new ZipArchive(resStream, ZipArchiveMode.Read))
            {
                byte[] manifestBytes = ReadZipEntry(zip, "manifest.txt");
                Dictionary<string, string> manifest = IniHelper.ParseFlatKeyValue(Encoding.UTF8.GetString(manifestBytes));

                PayloadBundle b = new PayloadBundle(manifest);
                b.ModName = GetVal(manifest, "ModName", "AC: Advanced Puppeteering System");
                b.Version = GetVal(manifest, "Version", "6.16");
                b.BuildTag = GetVal(manifest, "BuildTag", "RELEASE");
                b.Patch30Count = ParseInt(GetVal(manifest, "Count_patch30", "966"), 966);
                b.Patch29LocoCount = ParseInt(GetVal(manifest, "Count_patch29_loco", "108"), 108);
                b.Patch29CamCount = ParseInt(GetVal(manifest, "Count_patch29_cam", "44"), 44);
                b.PatchEzioCount = ParseInt(GetVal(manifest, "Count_patch_ezio", "6"), 6);

                b.AsiBytes = ReadZipEntry(zip, "ACR_APS.asi");
                b.IniBytes = ReadZipEntry(zip, "ACR_APS.ini");
                b.Dinput8Bytes = ReadZipEntry(zip, "dinput8.dll");
                b.Patch30Bytes = ReadZipEntry(zip, "patch_30.bin");
                b.Patch29LocoBytes = ReadZipEntry(zip, "patch_29_loco.bin");
                b.Patch29CamBytes = ReadZipEntry(zip, "patch_29_cam.bin");
                b.PatchEzioBytes = ReadZipEntry(zip, "patch_ezio_6.bin");

                CryptoUtil.VerifySha256("ACR_APS.asi", b.AsiBytes, b.ExpectedSha256("asi"));
                CryptoUtil.VerifySha256("ACR_APS.ini", b.IniBytes, b.ExpectedSha256("ini"));
                CryptoUtil.VerifySha256("dinput8.dll", b.Dinput8Bytes, b.ExpectedSha256("dinput8"));
                CryptoUtil.VerifySha256("patch_30.bin", b.Patch30Bytes, b.ExpectedSha256("patch30"));
                CryptoUtil.VerifySha256("patch_29_loco.bin", b.Patch29LocoBytes, b.ExpectedSha256("patch29_loco"));
                CryptoUtil.VerifySha256("patch_29_cam.bin", b.Patch29CamBytes, b.ExpectedSha256("patch29_cam"));
                CryptoUtil.VerifySha256("patch_ezio_6.bin", b.PatchEzioBytes, b.ExpectedSha256("patch_ezio"));
                return b;
            }
        }

        public static byte[] ReadZipEntry(ZipArchive zip, string name)
        {
            ZipArchiveEntry e = zip.GetEntry(name);
            if (e == null)
            {
                throw new InvalidDataException("Missing archive item: " + name);
            }
            using (Stream s = e.Open())
            using (MemoryStream ms = new MemoryStream())
            {
                s.CopyTo(ms);
                return ms.ToArray();
            }
        }

        private static string GetVal(Dictionary<string, string> d, string key, string fallback)
        {
            string v;
            return d.TryGetValue(key, out v) && !string.IsNullOrEmpty(v) ? v : fallback;
        }

        private static int ParseInt(string s, int fallback)
        {
            int v;
            return int.TryParse(s, NumberStyles.Integer, CultureInfo.InvariantCulture, out v) ? v : fallback;
        }
    }

    internal static class CryptoUtil
    {
        public static string Sha256Hex(byte[] data)
        {
            using (SHA256 sha = SHA256.Create())
            {
                return BytesToHex(sha.ComputeHash(data));
            }
        }

        public static string Sha256FileHex(string path)
        {
            using (SHA256 sha = SHA256.Create())
            using (FileStream fs = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read, 1024 * 1024))
            {
                return BytesToHex(sha.ComputeHash(fs));
            }
        }

        public static void VerifySha256(string label, byte[] data, string expectedHex)
        {
            if (string.IsNullOrEmpty(expectedHex)) return;
            string actual = Sha256Hex(data);
            if (!string.Equals(actual, expectedHex, StringComparison.OrdinalIgnoreCase))
            {
                throw new InvalidDataException(string.Format(CultureInfo.InvariantCulture,
                    "Integrity check failed for {0} (expected {1}, got {2}).", label, expectedHex, actual));
            }
        }

        private static string BytesToHex(byte[] bytes)
        {
            StringBuilder sb = new StringBuilder(bytes.Length * 2);
            for (int i = 0; i < bytes.Length; i++)
            {
                sb.Append(bytes[i].ToString("X2", CultureInfo.InvariantCulture));
            }
            return sb.ToString();
        }
    }

    // ========================================================================
    // ACR Install Detector & PE v1.03 Verifier
    // ========================================================================
    internal sealed class AppliedHotfixInfo
    {
        public int Sequence;
        public string FilePath;
        public string HotfixId;
        public string TargetVersion;
        public string Kind;
        public string Summary;
        public bool HasForgeDelta;
        public bool HasAsi;
        public bool HasIniTemplate;
    }

    internal sealed class GameInspectResult
    {
        public string GameDir;
        public bool DirExists;
        public bool HasAcrspExe;
        public bool AcrspSignatureValid;
        public string AcrspMessage;
        public bool HasDataPcForge;
        public bool ForgeHeaderValid;
        public bool HasVanillaBackup;
        public bool HasDinput8;
        public bool HasModAsi;
        public bool HasModIni;
        public bool HasLegacyUnityAsi;
        public bool HasBaseCache;
        public bool HasModernFixes;
        public bool GameRunning;
        public bool IsSteamInstall;
        public string BaseVersion;
        public string ActiveVersion;
        public string InstalledTag;
        public bool InstalledCameraPack;
        public bool InstalledDinput8ByUs;
        public List<AppliedHotfixInfo> AppliedHotfixes = new List<AppliedHotfixInfo>();
    }

    internal static class AcrDetector
    {
        public const uint ACRSP_SIG_RVA = 0xBBC866u;
        public const uint ACRSP_SIG_EXPECTED = 0xFF602516u;

        public static string StateFilePath
        {
            get
            {
                string dir = Path.Combine(
                    Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                    "ACR_APS");
                return Path.Combine(dir, "launcher_state.txt");
            }
        }

        public static void SaveLastGameDir(string dir)
        {
            try
            {
                if (string.IsNullOrEmpty(dir)) return;
                string p = StateFilePath;
                Directory.CreateDirectory(Path.GetDirectoryName(p));
                File.WriteAllText(p, dir.Trim(), Encoding.UTF8);
            }
            catch { }
        }

        public static string LoadLastGameDir()
        {
            try
            {
                string p = StateFilePath;
                if (File.Exists(p))
                {
                    string d = File.ReadAllText(p, Encoding.UTF8).Trim();
                    if (Directory.Exists(d)) return d;
                }
            }
            catch { }
            return null;
        }

        public static string AutoDetectGameDir()
        {
            List<string> candidates = new List<string>();
            string last = LoadLastGameDir();
            if (!string.IsNullOrEmpty(last)) candidates.Add(last);

            List<string> steamRoots = new List<string>();
            AddRegString(steamRoots, Registry.CurrentUser, @"Software\Valve\Steam", "SteamPath");
            AddRegString(steamRoots, Registry.LocalMachine, @"SOFTWARE\WOW6432Node\Valve\Steam", "InstallPath");
            AddRegString(steamRoots, Registry.LocalMachine, @"SOFTWARE\Valve\Steam", "InstallPath");

            foreach (string root in steamRoots)
            {
                string normRoot = root.Replace('/', '\\');
                candidates.Add(Path.Combine(normRoot, @"steamapps\common\Assassin's Creed Revelations"));
                string vdf = Path.Combine(normRoot, @"steamapps\libraryfolders.vdf");
                if (File.Exists(vdf))
                {
                    try
                    {
                        string content = File.ReadAllText(vdf, Encoding.UTF8);
                        MatchCollection matches = Regex.Matches(content, "\"path\"\\s+\"([^\"]+)\"", RegexOptions.IgnoreCase);
                        for (int i = 0; i < matches.Count; i++)
                        {
                            string libPath = matches[i].Groups[1].Value.Replace("\\\\", "\\").Replace('/', '\\');
                            candidates.Add(Path.Combine(libPath, @"steamapps\common\Assassin's Creed Revelations"));
                        }
                    }
                    catch { }
                }
            }

            AddRegString(candidates, Registry.LocalMachine, @"SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\Steam App 201870", "InstallLocation");
            AddRegString(candidates, Registry.LocalMachine, @"SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\Steam App 201870", "InstallLocation");
            AddRegString(candidates, Registry.LocalMachine, @"SOFTWARE\WOW6432Node\Ubisoft\Assassin's Creed Revelations", "InstallDir");
            AddRegString(candidates, Registry.LocalMachine, @"SOFTWARE\WOW6432Node\Ubisoft\Launcher\Installs\40", "InstallDir");

            string[] relPaths = new[]
            {
                @"Program Files (x86)\Steam\steamapps\common\Assassin's Creed Revelations",
                @"Program Files\Steam\steamapps\common\Assassin's Creed Revelations",
                @"SteamLibrary\steamapps\common\Assassin's Creed Revelations",
                @"Steam\steamapps\common\Assassin's Creed Revelations",
                @"Games\Steam\steamapps\common\Assassin's Creed Revelations",
                @"Games\Assassin's Creed Revelations",
                @"Program Files (x86)\Ubisoft\Ubisoft Game Launcher\games\Assassin's Creed Revelations",
                @"Ubisoft\Assassin's Creed Revelations"
            };
            try
            {
                DriveInfo[] drives = DriveInfo.GetDrives();
                for (int d = 0; d < drives.Length; d++)
                {
                    if (drives[d].DriveType != DriveType.Fixed) continue;
                    string root = drives[d].Name;
                    for (int r = 0; r < relPaths.Length; r++)
                    {
                        candidates.Add(Path.Combine(root, relPaths[r]));
                    }
                }
            }
            catch { }

            HashSet<string> seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            string fallbackDir = null;
            for (int i = 0; i < candidates.Count; i++)
            {
                string raw = candidates[i];
                if (string.IsNullOrEmpty(raw)) continue;
                string dir = raw.Trim().Trim('"').TrimEnd('\\', '/');
                if (dir.Length == 0 || !seen.Add(dir)) continue;
                if (!Directory.Exists(dir)) continue;
                if (File.Exists(Path.Combine(dir, "ACRSP.exe")) && File.Exists(Path.Combine(dir, "DataPC.forge")))
                {
                    string sigMsg;
                    if (VerifyAcrspSignature(Path.Combine(dir, "ACRSP.exe"), out sigMsg))
                    {
                        return dir;
                    }
                    if (fallbackDir == null) fallbackDir = dir;
                }
            }
            return fallbackDir ?? "";
        }

        private static void AddRegString(List<string> target, RegistryKey hive, string subKey, string valueName)
        {
            try
            {
                using (RegistryKey k = hive.OpenSubKey(subKey))
                {
                    if (k != null)
                    {
                        object v = k.GetValue(valueName);
                        if (v is string && !string.IsNullOrEmpty((string)v))
                        {
                            target.Add((string)v);
                        }
                    }
                }
            }
            catch { }
        }

        public static bool IsGameRunning()
        {
            try
            {
                Process[] procs = Process.GetProcessesByName("ACRSP");
                return procs != null && procs.Length > 0;
            }
            catch
            {
                return false;
            }
        }

        public static bool VerifyAcrspSignature(string exePath, out string message)
        {
            message = "";
            if (!File.Exists(exePath))
            {
                message = "ACRSP.exe not found";
                return false;
            }
            try
            {
                using (FileStream fs = new FileStream(exePath, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
                using (BinaryReader br = new BinaryReader(fs))
                {
                    if (fs.Length < 0x100)
                    {
                        message = "ACRSP.exe is truncated";
                        return false;
                    }
                    if (br.ReadUInt16() != 0x5A4D)
                    {
                        message = "ACRSP.exe is not a valid PE executable";
                        return false;
                    }
                    fs.Seek(0x3C, SeekOrigin.Begin);
                    uint eLfanew = br.ReadUInt32();
                    if (eLfanew + 0x18 > fs.Length)
                    {
                        message = "Corrupt PE header";
                        return false;
                    }
                    fs.Seek(eLfanew, SeekOrigin.Begin);
                    if (br.ReadUInt32() != 0x00004550u)
                    {
                        message = "Missing PE signature";
                        return false;
                    }
                    ushort machine = br.ReadUInt16();
                    if (machine != 0x014C)
                    {
                        message = "ACRSP.exe is not x86 (0x014C)";
                        return false;
                    }
                    ushort numSections = br.ReadUInt16();
                    fs.Seek(12, SeekOrigin.Current);
                    ushort optHdrSize = br.ReadUInt16();
                    fs.Seek(2, SeekOrigin.Current);
                    long secTableOff = eLfanew + 24 + optHdrSize;

                    long rawOff = -1;
                    for (int i = 0; i < numSections; i++)
                    {
                        fs.Seek(secTableOff + i * 40L, SeekOrigin.Begin);
                        fs.Seek(8, SeekOrigin.Current);
                        uint virtSize = br.ReadUInt32();
                        uint virtAddr = br.ReadUInt32();
                        uint rawSize = br.ReadUInt32();
                        uint rawPtr = br.ReadUInt32();
                        uint span = Math.Max(virtSize, rawSize);
                        if (ACRSP_SIG_RVA >= virtAddr && ACRSP_SIG_RVA + 4u <= virtAddr + span)
                        {
                            rawOff = (long)rawPtr + (long)(ACRSP_SIG_RVA - virtAddr);
                            break;
                        }
                    }

                    if (rawOff < 0 || rawOff + 4 > fs.Length)
                    {
                        message = "Unsupported ACRSP.exe layout (expected v1.03)";
                        return false;
                    }
                    fs.Seek(rawOff, SeekOrigin.Begin);
                    uint sig = br.ReadUInt32();
                    if (sig != ACRSP_SIG_EXPECTED)
                    {
                        message = string.Format(CultureInfo.InvariantCulture,
                            "Unsupported ACRSP.exe version (sig 0x{0:X8})", sig);
                        return false;
                    }
                    message = "ACRSP.exe v1.03 Verified";
                    return true;
                }
            }
            catch (Exception ex)
            {
                message = "Could not inspect ACRSP.exe: " + ex.Message;
                return false;
            }
        }

        public static GameInspectResult Inspect(string gameDir)
        {
            GameInspectResult r = new GameInspectResult();
            r.GameDir = (gameDir ?? "").Trim();
            r.GameRunning = IsGameRunning();
            r.DirExists = !string.IsNullOrEmpty(r.GameDir) && Directory.Exists(r.GameDir);
            if (!r.DirExists)
            {
                r.AcrspMessage = "Select ACR folder";
                return r;
            }

            string exePath = Path.Combine(r.GameDir, "ACRSP.exe");
            r.HasAcrspExe = File.Exists(exePath);
            r.AcrspSignatureValid = VerifyAcrspSignature(exePath, out r.AcrspMessage);

            string forgePath = Path.Combine(r.GameDir, "DataPC.forge");
            r.HasDataPcForge = File.Exists(forgePath);
            if (r.HasDataPcForge)
            {
                r.ForgeHeaderValid = ForgePatcher.IsValidScimitarV25(forgePath);
            }

            r.HasVanillaBackup = File.Exists(Path.Combine(r.GameDir, ForgePatcher.BACKUP_FILENAME));
            r.HasDinput8 = File.Exists(Path.Combine(r.GameDir, "dinput8.dll"));

            string scriptsDir = Path.Combine(r.GameDir, "scripts");
            r.HasModAsi = File.Exists(Path.Combine(scriptsDir, ModInstaller.ASI_FILENAME));
            r.HasModIni = File.Exists(Path.Combine(scriptsDir, ModInstaller.INI_FILENAME));
            r.HasLegacyUnityAsi = File.Exists(Path.Combine(scriptsDir, "ACR_UnityParkour.asi"));
            r.HasBaseCache = HotfixEngine.HasValidBaseCache(r.GameDir);
            r.HasModernFixes = File.Exists(Path.Combine(scriptsDir, "ModernFixes.asi"));
            r.IsSteamInstall = r.GameDir.IndexOf("steamapps", StringComparison.OrdinalIgnoreCase) >= 0
                || File.Exists(Path.Combine(r.GameDir, "steam_api.dll"));

            string manifestPath = Path.Combine(scriptsDir, ModInstaller.INSTALL_MANIFEST_NAME);
            if (File.Exists(manifestPath))
            {
                try
                {
                    Dictionary<string, string> m = IniHelper.ParseFlatKeyValue(File.ReadAllText(manifestPath, Encoding.UTF8));
                    string v;
                    if (m.TryGetValue("BaseVersion", out v)) r.BaseVersion = v;
                    else if (m.TryGetValue("Version", out v)) r.BaseVersion = v;
                    if (m.TryGetValue("ActiveVersion", out v)) r.ActiveVersion = v;
                    else r.ActiveVersion = r.BaseVersion;
                    if (m.TryGetValue("BuildTag", out v)) r.InstalledTag = v;
                    if (m.TryGetValue("CameraPack", out v)) r.InstalledCameraPack = (v == "1");
                    if (m.TryGetValue("InstalledDinput8", out v)) r.InstalledDinput8ByUs = (v == "1");
                }
                catch { }
            }

            r.AppliedHotfixes = HotfixEngine.ListAppliedHotfixes(r.GameDir);
            return r;
        }
    }

    // ========================================================================
    // Pure-C# Scimitar v25 DataPC.forge Patcher + Exact LZO2A Decompressor
    // Supports all 12 Phase-2 FIDs & ACRPKP01 / ACRPKP02 multi-FID deltas
    // ========================================================================
    internal sealed class PatchItem
    {
        public uint Oid;
        public ushort Flags;
        public byte[] ChunkBytes;
    }

    internal static class ForgePatcher
    {
        public const string BACKUP_FILENAME = "DataPC.forge.parkour_backup";
        public const uint FID_GAME_BOOTSTRAP = 0x00000800u;
        public const uint FID_GAME_FIX = 0x00000837u;
        public const uint FID_SHARED_EZIO_OUTFITS = 0xFFFFFFFFu;
        private const int RAW_HDR_SIZE = 0x1B8;
        private const int ALIGN_BYTES = 0x8000;
        private const int MAX_CHUNK_SIZE = 0x8000;

        public static readonly uint[] EZIO_OUTFIT_FIDS = new uint[]
        {
            0x76588C8Fu, // _CC_U_EzioAuditore_Ottoman
            0x76588C99u, // _CC_U_EzioAuditore_Ultimate
            0x60663838u, // _CC_U_EzioAuditore_Ultimate_U4
            0x1B78E9A1u, // _CC_U_EzioBrutusArmor_Outfit
            0xC5DC86C1u, // _CC_U_Ezio_Minstrell
            0xC978DB89u, // _CC_U_Ezio_Janissary
            0xCF7391C4u, // _CC_U_Ezio_Traveler
            0xCF739794u, // _CC_U_EzioAuditoreUltimate_Yussuf
            0x583D3823u, // _CC_U_Altair_ULC
            0x6091EEFDu  // _CC_U_Altair_Old_ULC
        };

        private static readonly byte[] ANVIL_MAGIC = new byte[] { 0x33, 0xAA, 0xFB, 0x57, 0x99, 0xFA, 0x04, 0x10 };
        private static readonly byte[] PATCH_MAGIC_V1 = Encoding.ASCII.GetBytes("ACRPKP01");
        private static readonly byte[] PATCH_MAGIC_V2 = Encoding.ASCII.GetBytes("ACRPKP02");

        private sealed class ForgeSlot
        {
            public long IdxEntryPos;
            public long NtEntryPos;
            public ulong DataOffset;
            public uint Fid;
            public uint DataSize;
        }

        public static bool IsValidScimitarV25(string path)
        {
            try
            {
                using (FileStream fs = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
                {
                    if (fs.Length < 0x500) return false;
                    byte[] h = new byte[16];
                    if (fs.Read(h, 0, 16) != 16) return false;
                    string magic = Encoding.ASCII.GetString(h, 0, 9);
                    if (magic != "scimitar\0") return false;
                    uint ver = BitConverter.ToUInt32(h, 9);
                    return ver == 25u;
                }
            }
            catch
            {
                return false;
            }
        }

        public static uint Adler32Zero(byte[] data, int offset, int length)
        {
            const uint MOD_ADLER = 65521u;
            uint s1 = 0u;
            uint s2 = 0u;
            int idx = offset;
            int end = offset + length;
            while (idx < end)
            {
                int blockEnd = idx + 5552;
                if (blockEnd > end) blockEnd = end;
                while (idx < blockEnd)
                {
                    s1 += data[idx++];
                    s2 += s1;
                }
                s1 %= MOD_ADLER;
                s2 %= MOD_ADLER;
            }
            return (s2 << 16) | s1;
        }

        public static byte[] Lzo2aDecompress(byte[] src, int srcOff, int srcLen, int expectedLen)
        {
            byte[] dst = new byte[expectedLen];
            int ip = srcOff;
            int ipEnd = srcOff + srcLen;
            int op = 0;
            uint b = 0u;
            int k = 0;

            while (ip < ipEnd)
            {
                if (k < 1)
                {
                    b |= (uint)src[ip++] << k;
                    k += 8;
                }
                uint bit = b & 1u;
                b >>= 1;
                k--;
                if (bit == 0u)
                {
                    if (op >= expectedLen || ip >= ipEnd)
                        throw new InvalidDataException("LZO2A literal out of bounds");
                    dst[op++] = src[ip++];
                    continue;
                }

                if (k < 1)
                {
                    b |= (uint)src[ip++] << k;
                    k += 8;
                }
                bit = b & 1u;
                b >>= 1;
                k--;

                if (bit == 0u)
                {
                    while (k < 2)
                    {
                        b |= (uint)src[ip++] << k;
                        k += 8;
                    }
                    int mLen = (int)(b & 3u) + 2;
                    b >>= 2;
                    k -= 2;
                    if (ip >= ipEnd) throw new InvalidDataException("LZO2A M1 offset EOF");
                    int mPos = op - src[ip++] - 1;
                    if (mPos < 0 || op + mLen > expectedLen)
                        throw new InvalidDataException("LZO2A M1 match out of bounds");
                    for (int i = 0; i < mLen; i++)
                    {
                        dst[op++] = dst[mPos++];
                    }
                }
                else
                {
                    if (ip + 2 > ipEnd) throw new InvalidDataException("LZO2A M2 header EOF");
                    int b0 = src[ip++];
                    int b1 = src[ip++];
                    int mOff = (b0 & 0x1F) | (b1 << 5);
                    int mLen = b0 >> 5;
                    if (mLen == 0)
                    {
                        mLen = 9;
                        while (ip < ipEnd && src[ip] == 0)
                        {
                            mLen += 255;
                            ip++;
                        }
                        if (ip >= ipEnd) throw new InvalidDataException("LZO2A M3 extlen EOF");
                        mLen += src[ip++];
                    }
                    else
                    {
                        if (mOff == 0) break;
                        mLen += 2;
                    }
                    int mPos = op - mOff;
                    if (mPos < 0 || op + mLen > expectedLen)
                        throw new InvalidDataException("LZO2A long match out of bounds");
                    for (int i = 0; i < mLen; i++)
                    {
                        dst[op++] = dst[mPos++];
                    }
                }
            }

            if (op != expectedLen)
            {
                throw new InvalidDataException(string.Format(CultureInfo.InvariantCulture,
                    "LZO2A decoded length mismatch: got {0}, expected {1}", op, expectedLen));
            }
            return dst;
        }

        private static byte[] DecompressAnvilBlock(byte[] buf, int startPos, out int endPos)
        {
            if (startPos + 17 > buf.Length || !BytesEqualAt(buf, startPos, ANVIL_MAGIC))
                throw new InvalidDataException("Invalid Anvil block magic at offset 0x" + startPos.ToString("X", CultureInfo.InvariantCulture));

            ushort nChunks = BitConverter.ToUInt16(buf, startPos + 15);
            int tblOff = startPos + 17;
            int cur = tblOff + nChunks * 4;
            if (cur > buf.Length)
                throw new InvalidDataException("Anvil chunk table truncated");

            int totalUncomp = 0;
            ushort[] uLens = new ushort[nChunks];
            ushort[] cLens = new ushort[nChunks];
            for (int i = 0; i < nChunks; i++)
            {
                uLens[i] = BitConverter.ToUInt16(buf, tblOff + i * 4);
                cLens[i] = BitConverter.ToUInt16(buf, tblOff + i * 4 + 2);
                totalUncomp += uLens[i];
            }

            byte[] output = new byte[totalUncomp];
            int outPos = 0;
            for (int i = 0; i < nChunks; i++)
            {
                int u = uLens[i];
                int cs = cLens[i];
                if (cur + 4 + cs > buf.Length)
                    throw new InvalidDataException("Anvil chunk data truncated at chunk " + i);

                uint storedAdler = BitConverter.ToUInt32(buf, cur);
                uint actualAdler = Adler32Zero(buf, cur + 4, cs);
                if (storedAdler != actualAdler)
                {
                    throw new InvalidDataException(string.Format(CultureInfo.InvariantCulture,
                        "Anvil chunk {0} Adler32 mismatch (stored 0x{1:X8}, actual 0x{2:X8})",
                        i, storedAdler, actualAdler));
                }

                if (cs == u)
                {
                    Buffer.BlockCopy(buf, cur + 4, output, outPos, u);
                }
                else
                {
                    byte[] dec = Lzo2aDecompress(buf, cur + 4, cs, u);
                    Buffer.BlockCopy(dec, 0, output, outPos, u);
                }
                outPos += u;
                cur += 4 + cs;
            }

            endPos = cur;
            return output;
        }

        private static byte[] PackAnvilUncompressedBlock(byte[] plain)
        {
            int nChunks = (plain.Length + MAX_CHUNK_SIZE - 1) / MAX_CHUNK_SIZE;
            if (nChunks == 0) nChunks = 1;
            int totalSize = 17 + nChunks * 4 + nChunks * 4 + plain.Length;
            byte[] block = new byte[totalSize];

            Buffer.BlockCopy(ANVIL_MAGIC, 0, block, 0, 8);
            WriteU16(block, 8, 1);
            block[10] = 2;
            WriteU16(block, 11, 0x8000);
            WriteU16(block, 13, 0x8000);
            WriteU16(block, 15, (ushort)nChunks);

            int tblPos = 17;
            int dataPos = 17 + nChunks * 4;
            int srcPos = 0;
            for (int i = 0; i < nChunks; i++)
            {
                int chunkLen = Math.Min(MAX_CHUNK_SIZE, plain.Length - srcPos);
                WriteU16(block, tblPos, (ushort)chunkLen);
                WriteU16(block, tblPos + 2, (ushort)chunkLen);
                tblPos += 4;

                uint adler = Adler32Zero(plain, srcPos, chunkLen);
                WriteU32(block, dataPos, adler);
                Buffer.BlockCopy(plain, srcPos, block, dataPos + 4, chunkLen);
                dataPos += 4 + chunkLen;
                srcPos += chunkLen;
            }
            return block;
        }

        public static Dictionary<uint, PatchItem> ParsePatchTableV1(byte[] patchBytes, uint expectedFid)
        {
            if (patchBytes == null || patchBytes.Length < 16 || !BytesEqualAt(patchBytes, 0, PATCH_MAGIC_V1))
                throw new InvalidDataException("Invalid ACRPKP01 binary patch table header");

            uint fid = BitConverter.ToUInt32(patchBytes, 8);
            if (fid != expectedFid)
            {
                throw new InvalidDataException(string.Format(CultureInfo.InvariantCulture,
                    "Patch table FID mismatch: expected 0x{0:X8}, got 0x{1:X8}", expectedFid, fid));
            }
            uint count = BitConverter.ToUInt32(patchBytes, 12);
            int pos = 16;
            Dictionary<uint, PatchItem> map = new Dictionary<uint, PatchItem>((int)count);
            for (uint i = 0; i < count; i++)
            {
                if (pos + 10 > patchBytes.Length)
                    throw new InvalidDataException("Truncated patch table at item " + i);
                uint oid = BitConverter.ToUInt32(patchBytes, pos);
                ushort flags = BitConverter.ToUInt16(patchBytes, pos + 4);
                uint len = BitConverter.ToUInt32(patchBytes, pos + 6);
                pos += 10;
                if (pos + (int)len > patchBytes.Length)
                    throw new InvalidDataException("Truncated patch payload at oid " + oid);
                byte[] chunk = new byte[len];
                Buffer.BlockCopy(patchBytes, pos, chunk, 0, (int)len);
                pos += (int)len;
                PatchItem item = new PatchItem();
                item.Oid = oid;
                item.Flags = flags;
                item.ChunkBytes = chunk;
                map[oid] = item;
            }
            if (pos != patchBytes.Length)
                throw new InvalidDataException("Unexpected trailing bytes in ACRPKP01 patch table");
            return map;
        }

        public static void ApplyPatchDeltaV2(byte[] deltaBytes, Dictionary<uint, Dictionary<uint, PatchItem>> fidMaps)
        {
            if (deltaBytes == null || deltaBytes.Length < 12 || !BytesEqualAt(deltaBytes, 0, PATCH_MAGIC_V2))
                throw new InvalidDataException("Invalid ACRPKP02 hotfix forge delta header");

            uint groupCount = BitConverter.ToUInt32(deltaBytes, 8);
            int pos = 12;
            for (uint g = 0; g < groupCount; g++)
            {
                if (pos + 4 > deltaBytes.Length)
                    throw new InvalidDataException("Truncated ACRPKP02 group header");
                uint fidCount = BitConverter.ToUInt32(deltaBytes, pos);
                pos += 4;
                if (fidCount == 0 || pos + (int)(fidCount * 4u) + 4 > deltaBytes.Length)
                    throw new InvalidDataException("Invalid ACRPKP02 FID list");

                uint[] fids = new uint[fidCount];
                for (uint f = 0; f < fidCount; f++)
                {
                    fids[f] = BitConverter.ToUInt32(deltaBytes, pos);
                    pos += 4;
                }
                uint itemCount = BitConverter.ToUInt32(deltaBytes, pos);
                pos += 4;

                for (uint i = 0; i < itemCount; i++)
                {
                    if (pos + 11 > deltaBytes.Length)
                        throw new InvalidDataException("Truncated ACRPKP02 delta item");
                    uint oid = BitConverter.ToUInt32(deltaBytes, pos);
                    ushort flags = BitConverter.ToUInt16(deltaBytes, pos + 4);
                    byte op = deltaBytes[pos + 6];
                    uint len = BitConverter.ToUInt32(deltaBytes, pos + 7);
                    pos += 11;
                    if (pos + (int)len > deltaBytes.Length)
                        throw new InvalidDataException("Truncated ACRPKP02 item payload at oid 0x" + oid.ToString("X8", CultureInfo.InvariantCulture));

                    byte[] chunk = null;
                    if (op == 0)
                    {
                        chunk = new byte[len];
                        Buffer.BlockCopy(deltaBytes, pos, chunk, 0, (int)len);
                    }
                    else if (op == 1)
                    {
                        if (len != 0) throw new InvalidDataException("REVERT_TO_VANILLA delta item must have chunkLen=0");
                    }
                    else
                    {
                        throw new InvalidDataException("Unknown ACRPKP02 delta op: " + op);
                    }
                    pos += (int)len;

                    for (uint f = 0; f < fidCount; f++)
                    {
                        uint targetFid = fids[f];
                        Dictionary<uint, PatchItem> map;
                        if (!fidMaps.TryGetValue(targetFid, out map))
                        {
                            map = new Dictionary<uint, PatchItem>();
                            fidMaps[targetFid] = map;
                        }
                        if (op == 0)
                        {
                            PatchItem item = new PatchItem();
                            item.Oid = oid;
                            item.Flags = flags;
                            item.ChunkBytes = chunk;
                            map[oid] = item;
                        }
                        else
                        {
                            map.Remove(oid);
                        }
                    }
                }
            }
            if (pos != deltaBytes.Length)
                throw new InvalidDataException("Unexpected trailing bytes in ACRPKP02 forge delta");
        }

        public static Dictionary<uint, Dictionary<uint, PatchItem>> BuildBaseFidMaps(
            byte[] patch30Bytes,
            byte[] patch29LocoBytes,
            byte[] patch29CamBytes,
            byte[] patchEzioBytes,
            bool includeCameraPack)
        {
            Dictionary<uint, Dictionary<uint, PatchItem>> maps = new Dictionary<uint, Dictionary<uint, PatchItem>>();

            maps[FID_GAME_FIX] = ParsePatchTableV1(patch30Bytes, FID_GAME_FIX);

            Dictionary<uint, PatchItem> map29 = ParsePatchTableV1(patch29LocoBytes, FID_GAME_BOOTSTRAP);
            if (includeCameraPack && patch29CamBytes != null)
            {
                Dictionary<uint, PatchItem> camMap = ParsePatchTableV1(patch29CamBytes, FID_GAME_BOOTSTRAP);
                foreach (KeyValuePair<uint, PatchItem> kv in camMap)
                {
                    map29[kv.Key] = kv.Value;
                }
            }
            maps[FID_GAME_BOOTSTRAP] = map29;

            Dictionary<uint, PatchItem> ezioShared = ParsePatchTableV1(patchEzioBytes, FID_SHARED_EZIO_OUTFITS);
            for (int i = 0; i < EZIO_OUTFIT_FIDS.Length; i++)
            {
                Dictionary<uint, PatchItem> copy = new Dictionary<uint, PatchItem>(ezioShared.Count);
                foreach (KeyValuePair<uint, PatchItem> kv in ezioShared)
                {
                    copy[kv.Key] = kv.Value;
                }
                maps[EZIO_OUTFIT_FIDS[i]] = copy;
            }
            return maps;
        }

        private static ForgeSlot FindForgeSlot(FileStream fs, uint targetFid)
        {
            BinaryReader br = new BinaryReader(fs, Encoding.ASCII, true);
            fs.Seek(0, SeekOrigin.Begin);
            byte[] magic = br.ReadBytes(9);
            if (magic.Length != 9 || Encoding.ASCII.GetString(magic) != "scimitar\0")
                throw new InvalidDataException("DataPC.forge is not a valid Scimitar archive");
            uint ver = br.ReadUInt32();
            if (ver != 25u)
                throw new InvalidDataException("Unsupported Scimitar archive version: " + ver);
            ulong off1 = br.ReadUInt64();
            fs.Seek((long)off1 + 0x20L, SeekOrigin.Begin);
            ulong blkOff = br.ReadUInt64();

            while (blkOff != 0xFFFFFFFFFFFFFFFFul && blkOff > 0 && (long)blkOff < fs.Length)
            {
                fs.Seek((long)blkOff, SeekOrigin.Begin);
                uint cnt = br.ReadUInt32();
                br.ReadUInt32();
                ulong idxOff = br.ReadUInt64();
                ulong nextBlk = br.ReadUInt64();
                br.ReadUInt32();
                br.ReadUInt32();
                ulong ntOff = br.ReadUInt64();

                fs.Seek((long)idxOff, SeekOrigin.Begin);
                byte[] idxBytes = ReadExact(fs, (int)(cnt * 16u));
                for (uint i = 0; i < cnt; i++)
                {
                    int offB = (int)(i * 16u);
                    ulong eOff = BitConverter.ToUInt64(idxBytes, offB);
                    uint eFid = BitConverter.ToUInt32(idxBytes, offB + 8);
                    uint eSz = BitConverter.ToUInt32(idxBytes, offB + 12);
                    if (eFid == targetFid && eSz > 0)
                    {
                        ForgeSlot slot = new ForgeSlot();
                        slot.IdxEntryPos = (long)idxOff + offB;
                        slot.NtEntryPos = (long)ntOff + (long)i * 0xBCL;
                        slot.DataOffset = eOff;
                        slot.Fid = eFid;
                        slot.DataSize = eSz;
                        return slot;
                    }
                }
                blkOff = nextBlk;
            }
            throw new InvalidDataException("Could not find entry FID 0x" + targetFid.ToString("X8", CultureInfo.InvariantCulture) + " in DataPC.forge");
        }

        private static int PatchForgeEntry(
            FileStream fs,
            uint targetFid,
            Dictionary<uint, PatchItem> patchMap,
            string label,
            Action<string> log)
        {
            if (patchMap == null || patchMap.Count == 0) return 0;

            ForgeSlot slot = FindForgeSlot(fs, targetFid);

            fs.Seek((long)slot.DataOffset, SeekOrigin.Begin);
            byte[] rawHdr = ReadExact(fs, RAW_HDR_SIZE);
            if (Encoding.ASCII.GetString(rawHdr, 0, 8) != "FILEDATA")
                throw new InvalidDataException("Unexpected RawDataHeader magic for " + label);

            byte[] oldBody = ReadExact(fs, (int)slot.DataSize);
            if (oldBody.Length < 20)
                throw new InvalidDataException("Truncated entry body for " + label);

            byte[] pre4 = new byte[4];
            Buffer.BlockCopy(oldBody, 0, pre4, 0, 4);

            int end1;
            byte[] idxBuf = DecompressAnvilBlock(oldBody, 4, out end1);
            int end2;
            byte[] payBuf = DecompressAnvilBlock(oldBody, end1, out end2);

            ushort nSub = BitConverter.ToUInt16(idxBuf, 0);
            int tailStart = 2 + nSub * 10;
            if (tailStart > idxBuf.Length)
                throw new InvalidDataException("Corrupt subfile index table in " + label);
            byte[] idxTail = new byte[idxBuf.Length - tailStart];
            Buffer.BlockCopy(idxBuf, tailStart, idxTail, 0, idxTail.Length);

            byte[] newIdxBuf = new byte[idxBuf.Length];
            WriteU16(newIdxBuf, 0, nSub);
            Buffer.BlockCopy(idxTail, 0, newIdxBuf, tailStart, idxTail.Length);

            long newPayLen = 0;
            int oldPos = 0;
            int matchedCount = 0;
            uint[] oids = new uint[nSub];
            uint[] oldSizes = new uint[nSub];
            ushort[] oldFlags = new ushort[nSub];
            for (int i = 0; i < nSub; i++)
            {
                int recOff = 2 + i * 10;
                uint oid = BitConverter.ToUInt32(idxBuf, recOff);
                uint esz = BitConverter.ToUInt32(idxBuf, recOff + 4);
                ushort fl = BitConverter.ToUInt16(idxBuf, recOff + 8);
                oids[i] = oid;
                oldSizes[i] = esz;
                oldFlags[i] = fl;
                PatchItem rep;
                if (patchMap.TryGetValue(oid, out rep))
                {
                    newPayLen += rep.ChunkBytes.Length;
                    matchedCount++;
                }
                else
                {
                    newPayLen += esz;
                }
                oldPos += (int)esz;
            }
            if (oldPos != payBuf.Length)
                throw new InvalidDataException("Payload length mismatch while reading " + label);
            if (matchedCount != patchMap.Count)
            {
                throw new InvalidDataException(string.Format(CultureInfo.InvariantCulture,
                    "{0}: matched {1}/{2} patch subfiles -- DataPC.forge may be incompatible.",
                    label, matchedCount, patchMap.Count));
            }

            byte[] newPayBuf = new byte[newPayLen];
            oldPos = 0;
            int newPos = 0;
            for (int i = 0; i < nSub; i++)
            {
                int recOff = 2 + i * 10;
                uint oid = oids[i];
                uint esz = oldSizes[i];
                PatchItem rep;
                if (patchMap.TryGetValue(oid, out rep))
                {
                    Buffer.BlockCopy(rep.ChunkBytes, 0, newPayBuf, newPos, rep.ChunkBytes.Length);
                    WriteU32(newIdxBuf, recOff, oid);
                    WriteU32(newIdxBuf, recOff + 4, (uint)rep.ChunkBytes.Length);
                    WriteU16(newIdxBuf, recOff + 8, rep.Flags);
                    newPos += rep.ChunkBytes.Length;
                }
                else
                {
                    Buffer.BlockCopy(payBuf, oldPos, newPayBuf, newPos, (int)esz);
                    WriteU32(newIdxBuf, recOff, oid);
                    WriteU32(newIdxBuf, recOff + 4, esz);
                    WriteU16(newIdxBuf, recOff + 8, oldFlags[i]);
                    newPos += (int)esz;
                }
                oldPos += (int)esz;
            }

            byte[] blk1 = PackAnvilUncompressedBlock(newIdxBuf);
            byte[] blk2 = PackAnvilUncompressedBlock(newPayBuf);
            uint newBodySize = (uint)(4 + blk1.Length + blk2.Length);

            WriteU32(rawHdr, 0x18B, newBodySize);

            fs.Seek(0, SeekOrigin.End);
            long rem = fs.Position % ALIGN_BYTES;
            if (rem != 0)
            {
                byte[] pad = new byte[ALIGN_BYTES - rem];
                fs.Write(pad, 0, pad.Length);
            }
            ulong newOff = (ulong)fs.Position;
            fs.Write(rawHdr, 0, rawHdr.Length);
            fs.Write(pre4, 0, 4);
            fs.Write(blk1, 0, blk1.Length);
            fs.Write(blk2, 0, blk2.Length);

            long endRem = fs.Position % ALIGN_BYTES;
            if (endRem != 0)
            {
                byte[] pad = new byte[ALIGN_BYTES - endRem];
                fs.Write(pad, 0, pad.Length);
            }

            byte[] idxRec = new byte[16];
            WriteU64(idxRec, 0, newOff);
            WriteU32(idxRec, 8, targetFid);
            WriteU32(idxRec, 12, newBodySize);
            fs.Seek(slot.IdxEntryPos, SeekOrigin.Begin);
            fs.Write(idxRec, 0, 16);

            byte[] ntSz = new byte[4];
            WriteU32(ntSz, 0, newBodySize);
            fs.Seek(slot.NtEntryPos, SeekOrigin.Begin);
            fs.Write(ntSz, 0, 4);

            if (log != null)
            {
                log(string.Format(CultureInfo.InvariantCulture,
                    "Patched {0} (FID 0x{1:X4}): {2}/{3} subfiles -> {4:N0} B @ 0x{5:X}",
                    label, targetFid, matchedCount, nSub, newBodySize, newOff));
            }
            return matchedCount;
        }

        public static string PatchDataPcForgeMulti(
            string gameDir,
            Dictionary<uint, Dictionary<uint, PatchItem>> fidMaps,
            Action<int, string> progress)
        {
            string forgePath = Path.Combine(gameDir, "DataPC.forge");
            string backupPath = Path.Combine(gameDir, BACKUP_FILENAME);
            string backupTmp = backupPath + ".tmp";
            string workTmp = forgePath + ".aps_tmp";

            if (!File.Exists(forgePath))
                throw new FileNotFoundException("DataPC.forge not found in game folder.", forgePath);

            if (!File.Exists(backupPath))
            {
                if (!IsValidScimitarV25(forgePath))
                    throw new InvalidDataException("DataPC.forge is not a valid Scimitar v25 archive.");

                progress(15, "Creating pristine backup DataPC.forge.parkour_backup...");
                CopyFileWithProgress(forgePath, backupTmp, 15, 36, "Backing up vanilla DataPC.forge", progress);
                File.Move(backupTmp, backupPath);
            }
            else
            {
                if (!IsValidScimitarV25(backupPath))
                    throw new InvalidDataException("Existing DataPC.forge.parkour_backup is corrupt. Please verify game files in Steam.");
                progress(36, "Using pristine vanilla backup DataPC.forge.parkour_backup...");
            }

            List<uint> orderedFids = new List<uint>();
            if (fidMaps.ContainsKey(FID_GAME_FIX) && fidMaps[FID_GAME_FIX].Count > 0) orderedFids.Add(FID_GAME_FIX);
            if (fidMaps.ContainsKey(FID_GAME_BOOTSTRAP) && fidMaps[FID_GAME_BOOTSTRAP].Count > 0) orderedFids.Add(FID_GAME_BOOTSTRAP);
            for (int i = 0; i < EZIO_OUTFIT_FIDS.Length; i++)
            {
                uint ef = EZIO_OUTFIT_FIDS[i];
                if (fidMaps.ContainsKey(ef) && fidMaps[ef].Count > 0) orderedFids.Add(ef);
            }
            foreach (KeyValuePair<uint, Dictionary<uint, PatchItem>> kv in fidMaps)
            {
                if (kv.Value.Count > 0 && !orderedFids.Contains(kv.Key))
                    orderedFids.Add(kv.Key);
            }

            string backupSha = "";
            try
            {
                if (File.Exists(workTmp)) File.Delete(workTmp);
                CopyFileWithProgress(backupPath, workTmp, 38, 60, "Staging clean DataPC.forge workspace", progress);

                using (FileStream fs = new FileStream(workTmp, FileMode.Open, FileAccess.ReadWrite, FileShare.None, 1024 * 1024))
                {
                    int total = Math.Max(1, orderedFids.Count);
                    for (int idx = 0; idx < orderedFids.Count; idx++)
                    {
                        uint fid = orderedFids[idx];
                        Dictionary<uint, PatchItem> map = fidMaps[fid];
                        string label = DescribeFid(fid);
                        int pct = 62 + (int)(29.0 * idx / total);
                        bool verbose = (fid == FID_GAME_FIX || fid == FID_GAME_BOOTSTRAP || idx == 2);
                        if (verbose)
                        {
                            progress(pct, string.Format(CultureInfo.InvariantCulture,
                                "Patching {0} ({1} subfiles)...", label, map.Count));
                        }
                        else if (idx == orderedFids.Count - 1)
                        {
                            progress(pct, "Patching remaining Ezio/Altair outfit packages (10/10)...");
                        }
                        PatchForgeEntry(fs, fid, map, label, verbose ? delegate(string msg) { progress(pct + 2, msg); } : (Action<string>)null);
                    }
                    fs.Flush(true);
                }

                progress(93, "Finalizing DataPC.forge (atomic swap)...");
                try
                {
                    File.Replace(workTmp, forgePath, null, true);
                }
                catch
                {
                    if (File.Exists(forgePath)) File.Delete(forgePath);
                    File.Move(workTmp, forgePath);
                }

                progress(96, "Verifying backup checksum...");
                backupSha = CryptoUtil.Sha256FileHex(backupPath);
            }
            catch
            {
                try { if (File.Exists(workTmp)) File.Delete(workTmp); } catch { }
                throw;
            }
            return backupSha;
        }

        private static string DescribeFid(uint fid)
        {
            if (fid == FID_GAME_FIX) return "[30] Game Fix";
            if (fid == FID_GAME_BOOTSTRAP) return "[29] Game Bootstrap";
            for (int i = 0; i < EZIO_OUTFIT_FIDS.Length; i++)
            {
                if (EZIO_OUTFIT_FIDS[i] == fid)
                    return string.Format(CultureInfo.InvariantCulture, "Outfit Package #{0}/10", i + 1);
            }
            return string.Format(CultureInfo.InvariantCulture, "Package 0x{0:X8}", fid);
        }

        public static void RestoreVanillaForge(string gameDir, Action<int, string> progress)
        {
            string forgePath = Path.Combine(gameDir, "DataPC.forge");
            string backupPath = Path.Combine(gameDir, BACKUP_FILENAME);
            string restoreTmp = forgePath + ".restore_tmp";

            if (!File.Exists(backupPath))
            {
                progress(60, "No DataPC.forge.parkour_backup found (skipping forge restore).");
                return;
            }
            if (!IsValidScimitarV25(backupPath))
                throw new InvalidDataException("DataPC.forge.parkour_backup is not a valid Scimitar archive.");

            if (File.Exists(restoreTmp)) File.Delete(restoreTmp);
            CopyFileWithProgress(backupPath, restoreTmp, 15, 70, "Restoring byte-exact vanilla DataPC.forge", progress);

            try
            {
                File.Replace(restoreTmp, forgePath, null, true);
            }
            catch
            {
                if (File.Exists(forgePath)) File.Delete(forgePath);
                File.Move(restoreTmp, forgePath);
            }

            long restoredLen = new FileInfo(forgePath).Length;
            long backupLen = new FileInfo(backupPath).Length;
            if (restoredLen != backupLen)
                throw new IOException("Restored DataPC.forge size does not match backup!");

            File.Delete(backupPath);
            progress(80, string.Format(CultureInfo.InvariantCulture,
                "Restored vanilla DataPC.forge ({0:N0} B) and cleaned up backup.", restoredLen));
        }

        private static void CopyFileWithProgress(
            string src, string dst, int startPct, int endPct, string label, Action<int, string> progress)
        {
            const int BUF_SZ = 4 * 1024 * 1024;
            byte[] buf = new byte[BUF_SZ];
            long total = new FileInfo(src).Length;
            long copied = 0;
            int lastPct = -1;

            using (FileStream fin = new FileStream(src, FileMode.Open, FileAccess.Read, FileShare.Read, BUF_SZ))
            using (FileStream fout = new FileStream(dst, FileMode.Create, FileAccess.Write, FileShare.None, BUF_SZ))
            {
                int n;
                while ((n = fin.Read(buf, 0, buf.Length)) > 0)
                {
                    fout.Write(buf, 0, n);
                    copied += n;
                    int pct = startPct + (int)((endPct - startPct) * (total > 0 ? (double)copied / total : 1.0));
                    if (pct != lastPct)
                    {
                        lastPct = pct;
                        progress(pct, string.Format(CultureInfo.InvariantCulture,
                            "{0} ({1:F0} / {2:F0} MB)...", label, copied / (1024.0 * 1024.0), total / (1024.0 * 1024.0)));
                    }
                }
                fout.Flush(true);
            }
        }

        private static byte[] ReadExact(Stream s, int count)
        {
            byte[] buf = new byte[count];
            int got = 0;
            while (got < count)
            {
                int n = s.Read(buf, got, count - got);
                if (n <= 0) throw new EndOfStreamException("Unexpected EOF while reading DataPC.forge");
                got += n;
            }
            return buf;
        }

        private static bool BytesEqualAt(byte[] buf, int offset, byte[] pattern)
        {
            if (offset < 0 || offset + pattern.Length > buf.Length) return false;
            for (int i = 0; i < pattern.Length; i++)
            {
                if (buf[offset + i] != pattern[i]) return false;
            }
            return true;
        }

        private static void WriteU16(byte[] buf, int off, ushort v)
        {
            buf[off] = (byte)(v & 0xFF);
            buf[off + 1] = (byte)((v >> 8) & 0xFF);
        }

        private static void WriteU32(byte[] buf, int off, uint v)
        {
            buf[off] = (byte)(v & 0xFF);
            buf[off + 1] = (byte)((v >> 8) & 0xFF);
            buf[off + 2] = (byte)((v >> 16) & 0xFF);
            buf[off + 3] = (byte)((v >> 24) & 0xFF);
        }

        private static void WriteU64(byte[] buf, int off, ulong v)
        {
            for (int i = 0; i < 8; i++)
            {
                buf[off + i] = (byte)((v >> (8 * i)) & 0xFF);
            }
        }
    }

    // ========================================================================
    // Modular .acrhf Hotfix Engine (ACRHF01)
    //   - ASI-only hotfixes apply in <0.5s with 0 bytes touched in DataPC.forge
    //   - Forge-delta hotfixes rebuild cleanly from pristine vanilla backup
    //   - 1-click Rollback Last Hotfix pops stack & reverts cleanly
    // ========================================================================
    internal sealed class HotfixPackage
    {
        public string Format;
        public string HotfixId;
        public string TargetVersion;
        public string MinBaseVersion;
        public string Kind;
        public string Summary;
        public bool HasAsi;
        public bool HasIniTemplate;
        public bool HasForgeDelta;
        public byte[] AsiBytes;
        public byte[] IniBytes;
        public byte[] ForgeDeltaBytes;

        public static HotfixPackage LoadAndVerify(string acrhfPath)
        {
            if (!File.Exists(acrhfPath))
                throw new FileNotFoundException("Hotfix package not found.", acrhfPath);

            using (FileStream fs = new FileStream(acrhfPath, FileMode.Open, FileAccess.Read, FileShare.Read))
            using (ZipArchive zip = new ZipArchive(fs, ZipArchiveMode.Read))
            {
                byte[] mfBytes = PayloadBundle.ReadZipEntry(zip, "hotfix.manifest");
                Dictionary<string, string> m = IniHelper.ParseFlatKeyValue(Encoding.UTF8.GetString(mfBytes));

                HotfixPackage p = new HotfixPackage();
                p.Format = GetReq(m, "Format");
                if (!string.Equals(p.Format, "ACRHF01", StringComparison.Ordinal))
                    throw new InvalidDataException("Unsupported hotfix format: " + p.Format + " (expected ACRHF01)");

                p.HotfixId = GetReq(m, "HotfixId");
                if (!Regex.IsMatch(p.HotfixId, @"^[A-Za-z0-9._-]{1,48}$"))
                    throw new InvalidDataException("Invalid HotfixId: " + p.HotfixId);

                p.TargetVersion = GetReq(m, "TargetVersion");
                p.MinBaseVersion = GetVal(m, "MinBaseVersion", "6.16");
                p.Kind = GetVal(m, "Kind", "ASI_ONLY");
                p.Summary = GetVal(m, "Summary", "Hotfix update");
                p.HasAsi = GetVal(m, "HasAsi", "0") == "1";
                p.HasIniTemplate = GetVal(m, "HasIniTemplate", "0") == "1";
                p.HasForgeDelta = GetVal(m, "HasForgeDelta", "0") == "1";

                if (!p.HasAsi && !p.HasIniTemplate && !p.HasForgeDelta)
                    throw new InvalidDataException("Hotfix package contains no payload entries.");

                if (p.HasAsi)
                {
                    p.AsiBytes = PayloadBundle.ReadZipEntry(zip, ModInstaller.ASI_FILENAME);
                    CryptoUtil.VerifySha256(ModInstaller.ASI_FILENAME, p.AsiBytes, GetReq(m, "Sha256_asi"));
                }
                if (p.HasIniTemplate)
                {
                    p.IniBytes = PayloadBundle.ReadZipEntry(zip, ModInstaller.INI_FILENAME);
                    CryptoUtil.VerifySha256(ModInstaller.INI_FILENAME, p.IniBytes, GetReq(m, "Sha256_ini"));
                }
                if (p.HasForgeDelta)
                {
                    p.ForgeDeltaBytes = PayloadBundle.ReadZipEntry(zip, "forge_delta.bin");
                    CryptoUtil.VerifySha256("forge_delta.bin", p.ForgeDeltaBytes, GetReq(m, "Sha256_forge_delta"));
                }
                return p;
            }
        }

        private static string GetReq(Dictionary<string, string> m, string key)
        {
            string v;
            if (!m.TryGetValue(key, out v) || string.IsNullOrEmpty(v))
                throw new InvalidDataException("Hotfix manifest missing required field: " + key);
            return v;
        }

        private static string GetVal(Dictionary<string, string> m, string key, string fallback)
        {
            string v;
            return m.TryGetValue(key, out v) && !string.IsNullOrEmpty(v) ? v : fallback;
        }
    }

    internal sealed class HotfixApplyResult
    {
        public string HotfixId;
        public string ActiveVersion;
        public string Kind;
        public string Summary;
        public bool ForgeRebuilt;
    }

    internal sealed class HotfixRollbackResult
    {
        public string PoppedHotfixId;
        public string ActiveVersion;
        public bool ForgeRebuilt;
    }

    internal static class HotfixEngine
    {
        public const string HOTFIX_ROOT_DIR = "aps_hotfix";

        public static string GetHotfixRoot(string gameDir)
        {
            return Path.Combine(Path.Combine(gameDir, "scripts"), HOTFIX_ROOT_DIR);
        }

        public static string GetBaseCacheDir(string gameDir)
        {
            return Path.Combine(GetHotfixRoot(gameDir), "base");
        }

        public static string GetAppliedDir(string gameDir)
        {
            return Path.Combine(GetHotfixRoot(gameDir), "applied");
        }

        public static bool HasValidBaseCache(string gameDir)
        {
            string bdir = GetBaseCacheDir(gameDir);
            return File.Exists(Path.Combine(bdir, ModInstaller.ASI_FILENAME))
                && File.Exists(Path.Combine(bdir, ModInstaller.INI_FILENAME))
                && File.Exists(Path.Combine(bdir, "patch_30.bin"))
                && File.Exists(Path.Combine(bdir, "patch_29_loco.bin"))
                && File.Exists(Path.Combine(bdir, "patch_29_cam.bin"))
                && File.Exists(Path.Combine(bdir, "patch_ezio_6.bin"));
        }

        public static void WriteBaseCache(string gameDir, PayloadBundle bundle)
        {
            string bdir = GetBaseCacheDir(gameDir);
            string adir = GetAppliedDir(gameDir);
            Directory.CreateDirectory(bdir);
            if (Directory.Exists(adir))
            {
                Directory.Delete(adir, true);
            }
            Directory.CreateDirectory(adir);

            File.WriteAllBytes(Path.Combine(bdir, ModInstaller.ASI_FILENAME), bundle.AsiBytes);
            File.WriteAllBytes(Path.Combine(bdir, ModInstaller.INI_FILENAME), bundle.IniBytes);
            File.WriteAllBytes(Path.Combine(bdir, "patch_30.bin"), bundle.Patch30Bytes);
            File.WriteAllBytes(Path.Combine(bdir, "patch_29_loco.bin"), bundle.Patch29LocoBytes);
            File.WriteAllBytes(Path.Combine(bdir, "patch_29_cam.bin"), bundle.Patch29CamBytes);
            File.WriteAllBytes(Path.Combine(bdir, "patch_ezio_6.bin"), bundle.PatchEzioBytes);
        }

        public static List<AppliedHotfixInfo> ListAppliedHotfixes(string gameDir)
        {
            List<AppliedHotfixInfo> list = new List<AppliedHotfixInfo>();
            string adir = GetAppliedDir(gameDir);
            if (!Directory.Exists(adir)) return list;

            string[] files = Directory.GetFiles(adir, "*.acrhf");
            Array.Sort(files, StringComparer.OrdinalIgnoreCase);
            for (int i = 0; i < files.Length; i++)
            {
                try
                {
                    HotfixPackage p = HotfixPackage.LoadAndVerify(files[i]);
                    AppliedHotfixInfo info = new AppliedHotfixInfo();
                    info.Sequence = i + 1;
                    info.FilePath = files[i];
                    info.HotfixId = p.HotfixId;
                    info.TargetVersion = p.TargetVersion;
                    info.Kind = p.Kind;
                    info.Summary = p.Summary;
                    info.HasForgeDelta = p.HasForgeDelta;
                    info.HasAsi = p.HasAsi;
                    info.HasIniTemplate = p.HasIniTemplate;
                    list.Add(info);
                }
                catch { }
            }
            return list;
        }

        public static string GetEffectiveIniTemplate(string gameDir, PayloadBundle fallbackBundle)
        {
            List<AppliedHotfixInfo> stack = ListAppliedHotfixes(gameDir);
            for (int i = stack.Count - 1; i >= 0; i--)
            {
                if (stack[i].HasIniTemplate)
                {
                    try
                    {
                        HotfixPackage p = HotfixPackage.LoadAndVerify(stack[i].FilePath);
                        if (p.IniBytes != null) return Encoding.UTF8.GetString(p.IniBytes);
                    }
                    catch { }
                }
            }
            string baseIni = Path.Combine(GetBaseCacheDir(gameDir), ModInstaller.INI_FILENAME);
            if (File.Exists(baseIni))
            {
                try { return File.ReadAllText(baseIni, Encoding.UTF8); } catch { }
            }
            return Encoding.UTF8.GetString(fallbackBundle.IniBytes);
        }

        public static int CompareVersion(string a, string b)
        {
            string[] pa = (a ?? "0").Trim().TrimStart('v', 'V').Split('.');
            string[] pb = (b ?? "0").Trim().TrimStart('v', 'V').Split('.');
            int n = Math.Max(pa.Length, pb.Length);
            for (int i = 0; i < n; i++)
            {
                int va = 0, vb = 0;
                if (i < pa.Length) int.TryParse(pa[i], NumberStyles.Integer, CultureInfo.InvariantCulture, out va);
                if (i < pb.Length) int.TryParse(pb[i], NumberStyles.Integer, CultureInfo.InvariantCulture, out vb);
                if (va != vb) return va.CompareTo(vb);
            }
            return 0;
        }

        public static HotfixApplyResult ApplyHotfix(string gameDir, string acrhfPath, Action<int, string> progress)
        {
            if (string.IsNullOrEmpty(gameDir) || !Directory.Exists(gameDir))
                throw new DirectoryNotFoundException("Game directory does not exist: " + gameDir);
            if (AcrDetector.IsGameRunning())
                throw new InvalidOperationException("ACRSP.exe is currently running! Close the game before applying a hotfix.");

            progress(5, "Verifying base installation and hotfix package...");
            string scriptsDir = Path.Combine(gameDir, "scripts");
            string receiptPath = Path.Combine(scriptsDir, ModInstaller.INSTALL_MANIFEST_NAME);
            if (!File.Exists(receiptPath) || !HasValidBaseCache(gameDir))
                throw new InvalidOperationException("Install the base AC: Advanced Puppeteering System mod first before applying hotfixes.");

            Dictionary<string, string> receipt = IniHelper.ParseFlatKeyValue(File.ReadAllText(receiptPath, Encoding.UTF8));
            string baseVer = GetVal(receipt, "BaseVersion", GetVal(receipt, "Version", "6.16"));
            bool cameraPack = GetVal(receipt, "CameraPack", "1") == "1";

            HotfixPackage pkg = HotfixPackage.LoadAndVerify(acrhfPath);
            if (CompareVersion(baseVer, pkg.MinBaseVersion) < 0)
            {
                throw new InvalidOperationException(string.Format(CultureInfo.InvariantCulture,
                    "Hotfix {0} requires Base v{1} or newer (installed Base is v{2}).",
                    pkg.HotfixId, pkg.MinBaseVersion, baseVer));
            }

            List<AppliedHotfixInfo> stack = ListAppliedHotfixes(gameDir);
            string destFile = null;
            for (int i = 0; i < stack.Count; i++)
            {
                if (string.Equals(stack[i].HotfixId, pkg.HotfixId, StringComparison.OrdinalIgnoreCase))
                {
                    if (i == stack.Count - 1)
                    {
                        destFile = stack[i].FilePath;
                    }
                    else
                    {
                        throw new InvalidOperationException(string.Format(CultureInfo.InvariantCulture,
                            "Hotfix {0} is already installed underneath newer hotfixes. Rollback newer hotfixes first.",
                            pkg.HotfixId));
                    }
                }
            }

            string adir = GetAppliedDir(gameDir);
            Directory.CreateDirectory(adir);
            if (destFile == null)
            {
                int nextSeq = stack.Count + 1;
                string safeId = Regex.Replace(pkg.HotfixId, @"[^A-Za-z0-9._-]", "_");
                destFile = Path.Combine(adir, string.Format(CultureInfo.InvariantCulture, "{0:D3}_{1}.acrhf", nextSeq, safeId));
            }

            progress(12, string.Format(CultureInfo.InvariantCulture,
                "Staging hotfix {0} ({1} -> v{2})...", pkg.HotfixId, pkg.Kind, pkg.TargetVersion));
            File.Copy(acrhfPath, destFile, true);

            if (pkg.HasAsi)
            {
                progress(25, "Updating ACR_APS.asi...");
                File.WriteAllBytes(Path.Combine(scriptsDir, ModInstaller.ASI_FILENAME), pkg.AsiBytes);
            }
            if (pkg.HasIniTemplate)
            {
                progress(32, "Merging updated ACR_APS.ini template (preserving custom settings)...");
                string iniPath = Path.Combine(scriptsDir, ModInstaller.INI_FILENAME);
                Dictionary<string, string> existingVals = IniHelper.ReadAllKeys(iniPath);
                string merged = IniHelper.ApplyValuesToTemplate(Encoding.UTF8.GetString(pkg.IniBytes), existingVals);
                IniHelper.WriteCrlfUtf8(iniPath, merged);
            }

            bool forgeRebuilt = false;
            if (pkg.HasForgeDelta)
            {
                progress(35, "Applying Forge delta cleanly onto pristine vanilla backup (0 bloat)...");
                RebuildForgeFromBaseAndStack(gameDir, cameraPack, progress);
                forgeRebuilt = true;
            }
            else
            {
                progress(90, "ASI-only hotfix: DataPC.forge untouched (instant patch!).");
            }

            List<AppliedHotfixInfo> updatedStack = ListAppliedHotfixes(gameDir);
            ModInstaller.UpdateReceiptHotfixState(receiptPath, pkg.TargetVersion, updatedStack);

            progress(100, string.Format(CultureInfo.InvariantCulture,
                "Hotfix {0} applied! Active version is now v{1}.", pkg.HotfixId, pkg.TargetVersion));

            HotfixApplyResult res = new HotfixApplyResult();
            res.HotfixId = pkg.HotfixId;
            res.ActiveVersion = pkg.TargetVersion;
            res.Kind = pkg.Kind;
            res.Summary = pkg.Summary;
            res.ForgeRebuilt = forgeRebuilt;
            return res;
        }

        public static HotfixRollbackResult RollbackLastHotfix(string gameDir, Action<int, string> progress)
        {
            if (string.IsNullOrEmpty(gameDir) || !Directory.Exists(gameDir))
                throw new DirectoryNotFoundException("Game directory does not exist: " + gameDir);
            if (AcrDetector.IsGameRunning())
                throw new InvalidOperationException("ACRSP.exe is currently running! Close the game before rolling back.");

            string scriptsDir = Path.Combine(gameDir, "scripts");
            string receiptPath = Path.Combine(scriptsDir, ModInstaller.INSTALL_MANIFEST_NAME);
            if (!File.Exists(receiptPath) || !HasValidBaseCache(gameDir))
                throw new InvalidOperationException("Base install cache missing; cannot rollback hotfix.");

            List<AppliedHotfixInfo> stack = ListAppliedHotfixes(gameDir);
            if (stack.Count == 0)
                throw new InvalidOperationException("No hotfixes are currently applied.");

            AppliedHotfixInfo top = stack[stack.Count - 1];
            Dictionary<string, string> receipt = IniHelper.ParseFlatKeyValue(File.ReadAllText(receiptPath, Encoding.UTF8));
            string baseVer = GetVal(receipt, "BaseVersion", GetVal(receipt, "Version", "6.16"));
            bool cameraPack = GetVal(receipt, "CameraPack", "1") == "1";

            progress(10, "Rolling back hotfix " + top.HotfixId + "...");
            File.Delete(top.FilePath);

            List<AppliedHotfixInfo> remaining = ListAppliedHotfixes(gameDir);
            string newActiveVer = remaining.Count > 0 ? remaining[remaining.Count - 1].TargetVersion : baseVer;

            // Restore effective ACR_APS.asi from remaining stack or base cache
            byte[] effAsi = null;
            for (int i = remaining.Count - 1; i >= 0; i--)
            {
                if (remaining[i].HasAsi)
                {
                    effAsi = HotfixPackage.LoadAndVerify(remaining[i].FilePath).AsiBytes;
                    break;
                }
            }
            if (effAsi == null)
            {
                effAsi = File.ReadAllBytes(Path.Combine(GetBaseCacheDir(gameDir), ModInstaller.ASI_FILENAME));
            }
            progress(25, "Restoring ACR_APS.asi -> v" + newActiveVer + "...");
            File.WriteAllBytes(Path.Combine(scriptsDir, ModInstaller.ASI_FILENAME), effAsi);

            if (top.HasIniTemplate)
            {
                progress(32, "Restoring previous ACR_APS.ini template (preserving custom settings)...");
                byte[] effIni = null;
                for (int i = remaining.Count - 1; i >= 0; i--)
                {
                    if (remaining[i].HasIniTemplate)
                    {
                        effIni = HotfixPackage.LoadAndVerify(remaining[i].FilePath).IniBytes;
                        break;
                    }
                }
                if (effIni == null)
                {
                    effIni = File.ReadAllBytes(Path.Combine(GetBaseCacheDir(gameDir), ModInstaller.INI_FILENAME));
                }
                string iniPath = Path.Combine(scriptsDir, ModInstaller.INI_FILENAME);
                Dictionary<string, string> existingVals = IniHelper.ReadAllKeys(iniPath);
                string merged = IniHelper.ApplyValuesToTemplate(Encoding.UTF8.GetString(effIni), existingVals);
                IniHelper.WriteCrlfUtf8(iniPath, merged);
            }

            bool forgeRebuilt = false;
            if (top.HasForgeDelta)
            {
                progress(35, "Rebuilding DataPC.forge without rolled-back Forge delta...");
                RebuildForgeFromBaseAndStack(gameDir, cameraPack, progress);
                forgeRebuilt = true;
            }
            else
            {
                progress(90, "Rolled back ASI-only hotfix: DataPC.forge untouched.");
            }

            ModInstaller.UpdateReceiptHotfixState(receiptPath, newActiveVer, remaining);
            progress(100, string.Format(CultureInfo.InvariantCulture,
                "Rolled back {0}. Active version is now v{1}.", top.HotfixId, newActiveVer));

            HotfixRollbackResult res = new HotfixRollbackResult();
            res.PoppedHotfixId = top.HotfixId;
            res.ActiveVersion = newActiveVer;
            res.ForgeRebuilt = forgeRebuilt;
            return res;
        }

        private static void RebuildForgeFromBaseAndStack(string gameDir, bool cameraPack, Action<int, string> progress)
        {
            string bdir = GetBaseCacheDir(gameDir);
            byte[] p30 = File.ReadAllBytes(Path.Combine(bdir, "patch_30.bin"));
            byte[] p29Loco = File.ReadAllBytes(Path.Combine(bdir, "patch_29_loco.bin"));
            byte[] p29Cam = File.ReadAllBytes(Path.Combine(bdir, "patch_29_cam.bin"));
            byte[] pEzio = File.ReadAllBytes(Path.Combine(bdir, "patch_ezio_6.bin"));

            Dictionary<uint, Dictionary<uint, PatchItem>> fidMaps =
                ForgePatcher.BuildBaseFidMaps(p30, p29Loco, p29Cam, pEzio, cameraPack);

            List<AppliedHotfixInfo> stack = ListAppliedHotfixes(gameDir);
            for (int i = 0; i < stack.Count; i++)
            {
                if (!stack[i].HasForgeDelta) continue;
                HotfixPackage p = HotfixPackage.LoadAndVerify(stack[i].FilePath);
                ForgePatcher.ApplyPatchDeltaV2(p.ForgeDeltaBytes, fidMaps);
            }

            ForgePatcher.PatchDataPcForgeMulti(gameDir, fidMaps, progress);
        }

        private static string GetVal(Dictionary<string, string> m, string key, string fallback)
        {
            string v;
            return m.TryGetValue(key, out v) && !string.IsNullOrEmpty(v) ? v : fallback;
        }
    }

    // ========================================================================
    // Full Mod Installer / Uninstaller Orchestrator
    // ========================================================================
    internal static class ModInstaller
    {
        public const string ASI_FILENAME = "ACR_APS.asi";
        public const string INI_FILENAME = "ACR_APS.ini";
        public const string LOG_FILENAME = "ACR_APS.log";
        public const string INSTALL_MANIFEST_NAME = "ACR_APS_Install.txt";

        public static bool CanWriteToDirectory(string dir)
        {
            try
            {
                string probe = Path.Combine(dir, ".acr_aps_write_probe_" + Process.GetCurrentProcess().Id + ".tmp");
                File.WriteAllText(probe, "ok");
                File.Delete(probe);
                return true;
            }
            catch
            {
                return false;
            }
        }

        public static void Install(
            PayloadBundle bundle,
            string gameDir,
            bool installCameraPack,
            bool preserveExistingIni,
            Action<int, string> progress)
        {
            if (string.IsNullOrEmpty(gameDir) || !Directory.Exists(gameDir))
                throw new DirectoryNotFoundException("Game directory does not exist: " + gameDir);

            progress(2, "Validating Assassin's Creed Revelations installation...");
            if (AcrDetector.IsGameRunning())
                throw new InvalidOperationException("ACRSP.exe is currently running! Please close Assassin's Creed Revelations first.");

            string sigMsg;
            if (!AcrDetector.VerifyAcrspSignature(Path.Combine(gameDir, "ACRSP.exe"), out sigMsg))
                throw new InvalidOperationException("Game verification failed: " + sigMsg);

            string forgePath = Path.Combine(gameDir, "DataPC.forge");
            if (!File.Exists(forgePath))
                throw new FileNotFoundException("DataPC.forge not found in " + gameDir);

            long forgeLen = new FileInfo(forgePath).Length;
            bool hasBackup = File.Exists(Path.Combine(gameDir, ForgePatcher.BACKUP_FILENAME));
            long requiredBytes = (hasBackup ? forgeLen : forgeLen * 2L) + (512L * 1024L * 1024L);
            try
            {
                DriveInfo drive = new DriveInfo(Path.GetPathRoot(Path.GetFullPath(gameDir)));
                if (drive.AvailableFreeSpace < requiredBytes)
                {
                    throw new IOException(string.Format(CultureInfo.InvariantCulture,
                        "Not enough free space on drive {0}. Need ~{1:F0} MB, available {2:F0} MB.",
                        drive.Name, requiredBytes / (1024.0 * 1024.0), drive.AvailableFreeSpace / (1024.0 * 1024.0)));
                }
            }
            catch (IOException) { throw; }
            catch { }

            string scriptsDir = Path.Combine(gameDir, "scripts");
            Directory.CreateDirectory(scriptsDir);

            bool installedDinput8ByUs = false;
            string manifestPath = Path.Combine(scriptsDir, INSTALL_MANIFEST_NAME);
            string legacyManifestPath = Path.Combine(scriptsDir, "ACR_UnityParkour_Install.txt");
            string checkManifest = File.Exists(manifestPath) ? manifestPath : (File.Exists(legacyManifestPath) ? legacyManifestPath : null);
            if (checkManifest != null)
            {
                try
                {
                    Dictionary<string, string> prev = IniHelper.ParseFlatKeyValue(File.ReadAllText(checkManifest, Encoding.UTF8));
                    string prevVal;
                    if (prev.TryGetValue("InstalledDinput8", out prevVal) && prevVal == "1")
                        installedDinput8ByUs = true;
                }
                catch { }
            }

            // Upgrade safety: remove any legacy ACR_UnityParkour.* files to guarantee zero double-load!
            string[] legacyFiles = new[]
            {
                "ACR_UnityParkour.asi",
                "ACR_UnityParkour.ini",
                "ACR_UnityParkour.log",
                "ACR_UnityParkour_Install.txt"
            };
            bool removedLegacy = false;
            for (int i = 0; i < legacyFiles.Length; i++)
            {
                string lp = Path.Combine(scriptsDir, legacyFiles[i]);
                if (File.Exists(lp))
                {
                    File.Delete(lp);
                    removedLegacy = true;
                }
            }
            if (removedLegacy)
            {
                progress(4, "Removed legacy ACR_UnityParkour files to prevent ASI double-load.");
            }

            string dinputPath = Path.Combine(gameDir, "dinput8.dll");
            if (!File.Exists(dinputPath))
            {
                progress(6, "Installing Ultimate ASI Loader (dinput8.dll)...");
                File.WriteAllBytes(dinputPath, bundle.Dinput8Bytes);
                installedDinput8ByUs = true;
            }
            else
            {
                progress(6, "Existing dinput8.dll detected -- keeping current ASI loader.");
            }

            progress(9, "Installing " + ASI_FILENAME + " v" + bundle.Version + " [" + bundle.BuildTag + "]...");
            File.WriteAllBytes(Path.Combine(scriptsDir, ASI_FILENAME), bundle.AsiBytes);

            string iniPath = Path.Combine(scriptsDir, INI_FILENAME);
            if (preserveExistingIni && File.Exists(iniPath))
            {
                progress(11, "Updating " + INI_FILENAME + " while preserving your custom player settings...");
                Dictionary<string, string> existingVals = IniHelper.ReadAllKeys(iniPath);
                string merged = IniHelper.ApplyValuesToTemplate(Encoding.UTF8.GetString(bundle.IniBytes), existingVals);
                IniHelper.WriteCrlfUtf8(iniPath, merged);
            }
            else
            {
                progress(11, "Installing default player settings (" + INI_FILENAME + ")...");
                File.WriteAllBytes(iniPath, bundle.IniBytes);
            }

            progress(13, "Caching base patch tables for instant .acrhf hotfixes & rollback...");
            HotfixEngine.WriteBaseCache(gameDir, bundle);

            Dictionary<uint, Dictionary<uint, PatchItem>> fidMaps = ForgePatcher.BuildBaseFidMaps(
                bundle.Patch30Bytes,
                bundle.Patch29LocoBytes,
                bundle.Patch29CamBytes,
                bundle.PatchEzioBytes,
                installCameraPack);

            string backupSha = ForgePatcher.PatchDataPcForgeMulti(gameDir, fidMaps, progress);

            progress(98, "Writing install receipt...");
            StringBuilder mf = new StringBuilder();
            mf.Append("ModName=").Append(bundle.ModName).Append("\r\n");
            mf.Append("BaseVersion=").Append(bundle.Version).Append("\r\n");
            mf.Append("ActiveVersion=").Append(bundle.Version).Append("\r\n");
            mf.Append("BuildTag=").Append(bundle.BuildTag).Append("\r\n");
            mf.Append("CameraPack=").Append(installCameraPack ? "1" : "0").Append("\r\n");
            mf.Append("InstalledDinput8=").Append(installedDinput8ByUs ? "1" : "0").Append("\r\n");
            mf.Append("HotfixStack=").Append("\r\n");
            mf.Append("VanillaBackupSha256=").Append(backupSha).Append("\r\n");
            mf.Append("InstalledAtUtc=").Append(DateTime.UtcNow.ToString("yyyy-MM-ddTHH:mm:ssZ", CultureInfo.InvariantCulture)).Append("\r\n");
            IniHelper.WriteCrlfUtf8(manifestPath, mf.ToString());

            AcrDetector.SaveLastGameDir(gameDir);
            progress(100, "Install complete! AC: Advanced Puppeteering System v" + bundle.Version + " [" + bundle.BuildTag + "] is ready.");
        }

        public static void UpdateReceiptHotfixState(string receiptPath, string activeVersion, List<AppliedHotfixInfo> stack)
        {
            Dictionary<string, string> m = IniHelper.ParseFlatKeyValue(File.ReadAllText(receiptPath, Encoding.UTF8));
            m["ActiveVersion"] = activeVersion;
            List<string> ids = new List<string>();
            for (int i = 0; i < stack.Count; i++) ids.Add(stack[i].HotfixId);
            m["HotfixStack"] = string.Join(",", ids.ToArray());
            m["UpdatedAtUtc"] = DateTime.UtcNow.ToString("yyyy-MM-ddTHH:mm:ssZ", CultureInfo.InvariantCulture);

            StringBuilder sb = new StringBuilder();
            foreach (KeyValuePair<string, string> kv in m)
            {
                sb.Append(kv.Key).Append('=').Append(kv.Value).Append("\r\n");
            }
            IniHelper.WriteCrlfUtf8(receiptPath, sb.ToString());
        }

        public static void Uninstall(string gameDir, Action<int, string> progress)
        {
            if (string.IsNullOrEmpty(gameDir) || !Directory.Exists(gameDir))
                throw new DirectoryNotFoundException("Game directory does not exist: " + gameDir);

            if (AcrDetector.IsGameRunning())
                throw new InvalidOperationException("ACRSP.exe is currently running! Close the game before uninstalling.");

            progress(5, "Starting clean uninstall & vanilla restore...");
            string scriptsDir = Path.Combine(gameDir, "scripts");
            string manifestPath = Path.Combine(scriptsDir, INSTALL_MANIFEST_NAME);
            bool installedDinput8ByUs = false;
            if (File.Exists(manifestPath))
            {
                try
                {
                    Dictionary<string, string> m = IniHelper.ParseFlatKeyValue(File.ReadAllText(manifestPath, Encoding.UTF8));
                    string v;
                    if (m.TryGetValue("InstalledDinput8", out v) && v == "1")
                        installedDinput8ByUs = true;
                }
                catch { }
            }

            ForgePatcher.RestoreVanillaForge(gameDir, progress);

            progress(85, "Removing ACR_APS mod files & hotfix cache from scripts/...");
            string[] modFiles = new[]
            {
                ASI_FILENAME,
                INI_FILENAME,
                LOG_FILENAME,
                INSTALL_MANIFEST_NAME,
                "ACR_UnityParkour.asi",
                "ACR_UnityParkour.ini",
                "ACR_UnityParkour.log",
                "ACR_UnityParkour_Install.txt"
            };
            for (int i = 0; i < modFiles.Length; i++)
            {
                string p = Path.Combine(scriptsDir, modFiles[i]);
                if (File.Exists(p)) File.Delete(p);
            }

            string hfDir = HotfixEngine.GetHotfixRoot(gameDir);
            if (Directory.Exists(hfDir))
            {
                Directory.Delete(hfDir, true);
            }

            bool otherAsiExists = false;
            if (Directory.Exists(scriptsDir))
            {
                string[] remAsi = Directory.GetFiles(scriptsDir, "*.asi");
                otherAsiExists = remAsi != null && remAsi.Length > 0;
            }

            if (installedDinput8ByUs && !otherAsiExists)
            {
                string dinputPath = Path.Combine(gameDir, "dinput8.dll");
                if (File.Exists(dinputPath))
                {
                    progress(92, "Removing dinput8.dll (installed by this launcher, no other ASI mods present)...");
                    File.Delete(dinputPath);
                }
            }
            else if (installedDinput8ByUs && otherAsiExists)
            {
                progress(92, "Keeping dinput8.dll because other .asi mods are still present in scripts/.");
            }

            if (Directory.Exists(scriptsDir))
            {
                try
                {
                    if (Directory.GetFileSystemEntries(scriptsDir).Length == 0)
                        Directory.Delete(scriptsDir);
                }
                catch { }
            }

            progress(100, "Uninstall complete! Assassin's Creed Revelations has been restored to 100% vanilla.");
        }
    }

    // ========================================================================
    // Player INI Helper (CRLF-safe)
    // ========================================================================
    internal static class IniHelper
    {
        public static Dictionary<string, string> ParseFlatKeyValue(string text)
        {
            Dictionary<string, string> dict = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            string[] lines = text.Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries);
            for (int i = 0; i < lines.Length; i++)
            {
                string line = lines[i].Trim();
                if (line.Length == 0 || line[0] == ';' || line[0] == '#' || line[0] == '[') continue;
                int eq = line.IndexOf('=');
                if (eq > 0)
                {
                    string k = line.Substring(0, eq).Trim();
                    string v = line.Substring(eq + 1).Trim();
                    int semi = v.IndexOf(';');
                    if (semi >= 0) v = v.Substring(0, semi).Trim();
                    dict[k] = v;
                }
            }
            return dict;
        }

        public static Dictionary<string, string> ReadAllKeys(string iniPath)
        {
            if (!File.Exists(iniPath))
                return new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            return ParseFlatKeyValue(File.ReadAllText(iniPath, Encoding.UTF8));
        }

        public static string ApplyValuesToTemplate(string templateText, Dictionary<string, string> overrides)
        {
            string[] rawLines = templateText.Replace("\r\n", "\n").Replace("\r", "\n").Split('\n');
            StringBuilder sb = new StringBuilder(templateText.Length + 256);
            for (int i = 0; i < rawLines.Length; i++)
            {
                string line = rawLines[i];
                string trimmed = line.Trim();
                if (trimmed.Length > 0 && trimmed[0] != ';' && trimmed[0] != '#' && trimmed[0] != '[')
                {
                    int eq = line.IndexOf('=');
                    if (eq > 0)
                    {
                        string key = line.Substring(0, eq).Trim();
                        string newVal;
                        if (overrides.TryGetValue(key, out newVal) && !string.IsNullOrEmpty(newVal))
                        {
                            line = key + " = " + newVal;
                        }
                    }
                }
                if (i > 0) sb.Append("\r\n");
                sb.Append(line);
            }
            return sb.ToString();
        }

        public static void WriteCrlfUtf8(string path, string content)
        {
            string norm = content.Replace("\r\n", "\n").Replace("\r", "\n").Replace("\n", "\r\n");
            File.WriteAllBytes(path, new UTF8Encoding(false).GetBytes(norm));
        }
    }

    // ========================================================================
    // Modern Custom-Painted Dark Theme & Controls
    // ========================================================================
    internal static class Theme
    {
        public static readonly Color BgWindow = Color.FromArgb(15, 17, 23);
        public static readonly Color BgSidebar = Color.FromArgb(19, 22, 30);
        public static readonly Color BgCard = Color.FromArgb(26, 30, 41);
        public static readonly Color BgTile = Color.FromArgb(21, 24, 34);
        public static readonly Color BgInput = Color.FromArgb(14, 16, 22);
        public static readonly Color BorderSubtle = Color.FromArgb(42, 49, 66);
        public static readonly Color BorderHover = Color.FromArgb(68, 78, 102);

        public static readonly Color TextPrimary = Color.FromArgb(241, 245, 249);
        public static readonly Color TextSecondary = Color.FromArgb(148, 163, 184);
        public static readonly Color TextMuted = Color.FromArgb(100, 116, 139);

        public static readonly Color Gold = Color.FromArgb(224, 184, 79);
        public static readonly Color GoldLight = Color.FromArgb(242, 211, 117);
        public static readonly Color GoldDim = Color.FromArgb(54, 46, 24);
        public static readonly Color Blue = Color.FromArgb(56, 139, 253);
        public static readonly Color BlueHover = Color.FromArgb(84, 158, 255);
        public static readonly Color Green = Color.FromArgb(52, 211, 153);
        public static readonly Color Amber = Color.FromArgb(251, 191, 36);
        public static readonly Color Red = Color.FromArgb(248, 113, 113);
        public static readonly Color RedBg = Color.FromArgb(52, 24, 30);
        public static readonly Color RedBorder = Color.FromArgb(115, 45, 55);

        [DllImport("uxtheme.dll", CharSet = CharSet.Unicode)]
        private static extern int SetWindowTheme(IntPtr hWnd, string pszSubAppName, string pszSubIdList);

        [DllImport("dwmapi.dll")]
        private static extern int DwmSetWindowAttribute(IntPtr hwnd, int attr, ref int attrValue, int attrSize);

        public static void ApplyDarkScrollTheme(Control c)
        {
            if (c == null) return;
            EventHandler apply = delegate
            {
                try
                {
                    if (c.IsHandleCreated) SetWindowTheme(c.Handle, "DarkMode_Explorer", null);
                }
                catch { }
            };
            c.HandleCreated += apply;
            if (c.IsHandleCreated) apply(c, EventArgs.Empty);
        }

        public static void ApplyModernWindowChrome(IntPtr hwnd)
        {
            try
            {
                int dark = 1;
                DwmSetWindowAttribute(hwnd, 20, ref dark, sizeof(int));
            }
            catch { }
            try
            {
                int round = 2;
                DwmSetWindowAttribute(hwnd, 33, ref round, sizeof(int));
            }
            catch { }
        }

        public static GraphicsPath RoundedRect(Rectangle rect, int radius)
        {
            GraphicsPath path = new GraphicsPath();
            int d = radius * 2;
            if (d > rect.Width) d = rect.Width;
            if (d > rect.Height) d = rect.Height;
            if (d <= 0)
            {
                path.AddRectangle(rect);
                return path;
            }
            path.AddArc(rect.X, rect.Y, d, d, 180, 90);
            path.AddArc(rect.Right - d, rect.Y, d, d, 270, 90);
            path.AddArc(rect.Right - d, rect.Bottom - d, d, d, 0, 90);
            path.AddArc(rect.X, rect.Bottom - d, d, d, 90, 90);
            path.CloseFigure();
            return path;
        }
    }

    internal sealed class RoundedCard : Panel
    {
        public Color FillColor { get; set; }
        public Color BorderColor { get; set; }
        public int CornerRadius { get; set; }

        public RoundedCard()
        {
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw | ControlStyles.SupportsTransparentBackColor, true);
            FillColor = Theme.BgCard;
            BorderColor = Theme.BorderSubtle;
            CornerRadius = 10;
            BackColor = Color.Transparent;
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            Rectangle r = new Rectangle(0, 0, Width - 1, Height - 1);
            using (GraphicsPath path = Theme.RoundedRect(r, CornerRadius))
            using (SolidBrush br = new SolidBrush(FillColor))
            using (Pen pen = new Pen(BorderColor, 1f))
            {
                g.FillPath(br, path);
                g.DrawPath(pen, path);
            }
        }
    }

    internal sealed class ModernButton : Control
    {
        private bool _hover;
        private bool _pressed;

        public Color BaseColor { get; set; }
        public Color HoverColor { get; set; }
        public Color BorderColor { get; set; }
        public int CornerRadius { get; set; }

        public ModernButton()
        {
            BaseColor = Color.FromArgb(40, 46, 62);
            HoverColor = Color.FromArgb(52, 60, 80);
            BorderColor = Color.Transparent;
            ForeColor = Theme.TextPrimary;
            CornerRadius = 8;
            Cursor = Cursors.Hand;
            Font = new Font("Segoe UI Semibold", 9.5f);
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw | ControlStyles.SupportsTransparentBackColor, true);
            BackColor = Color.Transparent;
        }

        protected override void OnMouseEnter(EventArgs e) { _hover = true; Invalidate(); base.OnMouseEnter(e); }
        protected override void OnMouseLeave(EventArgs e) { _hover = false; _pressed = false; Invalidate(); base.OnMouseLeave(e); }
        protected override void OnMouseDown(MouseEventArgs e) { if (e.Button == MouseButtons.Left) { _pressed = true; Invalidate(); } base.OnMouseDown(e); }
        protected override void OnMouseUp(MouseEventArgs e) { _pressed = false; Invalidate(); base.OnMouseUp(e); }
        protected override void OnEnabledChanged(EventArgs e) { Invalidate(); base.OnEnabledChanged(e); }

        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;

            Color bg = !Enabled ? Color.FromArgb(30, 34, 44)
                : (_pressed ? ControlPaint.Dark(BaseColor, 0.08f) : (_hover ? HoverColor : BaseColor));
            Color fg = !Enabled ? Theme.TextMuted : ForeColor;

            Rectangle r = new Rectangle(0, 0, Width - 1, Height - 1);
            using (GraphicsPath path = Theme.RoundedRect(r, CornerRadius))
            using (SolidBrush br = new SolidBrush(bg))
            {
                g.FillPath(br, path);
                if (BorderColor != Color.Transparent)
                {
                    Color bc = !Enabled ? Theme.BorderSubtle : (_hover ? ControlPaint.Light(BorderColor, 0.15f) : BorderColor);
                    using (Pen pen = new Pen(bc, 1f))
                    {
                        g.DrawPath(pen, path);
                    }
                }
            }

            TextRenderer.DrawText(g, Text, Font, new Rectangle(0, 0, Width, Height), fg,
                TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
        }
    }

    internal sealed class SidebarNavButton : Control
    {
        private bool _hover;
        private bool _active;

        public string IconGlyph { get; set; }
        public string Subtitle { get; set; }

        public bool Active
        {
            get { return _active; }
            set { if (_active != value) { _active = value; Invalidate(); } }
        }

        public SidebarNavButton()
        {
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw | ControlStyles.SupportsTransparentBackColor, true);
            IconGlyph = ">";
            Subtitle = "";
            Cursor = Cursors.Hand;
            Font = new Font("Segoe UI Semibold", 9.8f);
            BackColor = Color.Transparent;
        }

        protected override void OnMouseEnter(EventArgs e) { _hover = true; Invalidate(); base.OnMouseEnter(e); }
        protected override void OnMouseLeave(EventArgs e) { _hover = false; Invalidate(); base.OnMouseLeave(e); }

        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;

            Rectangle r = new Rectangle(8, 2, Width - 16, Height - 4);
            if (_active || _hover)
            {
                Color fill = _active ? Color.FromArgb(32, 37, 50) : Color.FromArgb(25, 29, 40);
                using (GraphicsPath p = Theme.RoundedRect(r, 8))
                using (SolidBrush br = new SolidBrush(fill))
                {
                    g.FillPath(br, p);
                }
            }

            if (_active)
            {
                using (GraphicsPath bar = Theme.RoundedRect(new Rectangle(8, 10, 3, Height - 20), 2))
                using (SolidBrush gold = new SolidBrush(Theme.Gold))
                {
                    g.FillPath(gold, bar);
                }
            }

            Color iconCol = _active ? Theme.Gold : (_hover ? Theme.TextPrimary : Theme.TextMuted);
            Color titleCol = _active ? Theme.TextPrimary : (_hover ? Theme.TextPrimary : Theme.TextSecondary);

            using (Font iconFont = new Font("Segoe UI Symbol", 11f, FontStyle.Bold))
            {
                TextRenderer.DrawText(g, IconGlyph, iconFont, new Rectangle(18, 0, 26, Height), iconCol,
                    TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter);
            }

            if (!string.IsNullOrEmpty(Subtitle))
            {
                TextRenderer.DrawText(g, Text, Font, new Rectangle(48, 8, Width - 60, 20), titleCol,
                    TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
                using (Font subFont = new Font("Segoe UI", 7.8f))
                {
                    TextRenderer.DrawText(g, Subtitle, subFont, new Rectangle(48, 26, Width - 60, 16), Theme.TextMuted,
                        TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
                }
            }
            else
            {
                TextRenderer.DrawText(g, Text, Font, new Rectangle(48, 0, Width - 60, Height), titleCol,
                    TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
            }
        }
    }

    internal sealed class ModernToggle : Control
    {
        private bool _checked;
        private bool _hover;

        public event EventHandler CheckedChanged;

        public bool Checked
        {
            get { return _checked; }
            set
            {
                if (_checked != value)
                {
                    _checked = value;
                    Invalidate();
                    if (CheckedChanged != null) CheckedChanged(this, EventArgs.Empty);
                }
            }
        }

        public ModernToggle()
        {
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.SupportsTransparentBackColor, true);
            Size = new Size(40, 22);
            Cursor = Cursors.Hand;
            BackColor = Color.Transparent;
        }

        protected override void OnMouseEnter(EventArgs e) { _hover = true; Invalidate(); base.OnMouseEnter(e); }
        protected override void OnMouseLeave(EventArgs e) { _hover = false; Invalidate(); base.OnMouseLeave(e); }
        protected override void OnClick(EventArgs e) { if (Enabled) Checked = !Checked; base.OnClick(e); }
        protected override void OnEnabledChanged(EventArgs e) { Invalidate(); base.OnEnabledChanged(e); }

        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;

            Rectangle track = new Rectangle(1, 1, Width - 3, Height - 3);
            Color trackColor = !Enabled
                ? Color.FromArgb(34, 38, 50)
                : (_checked ? (_hover ? Theme.GoldLight : Theme.Gold) : (_hover ? Color.FromArgb(62, 70, 92) : Color.FromArgb(48, 55, 74)));

            using (GraphicsPath path = Theme.RoundedRect(track, track.Height / 2))
            using (SolidBrush br = new SolidBrush(trackColor))
            {
                g.FillPath(br, path);
            }

            int knobSize = track.Height - 4;
            int knobX = _checked ? (track.Right - knobSize - 2) : (track.X + 2);
            int knobY = track.Y + 2;
            Color knobColor = !Enabled ? Theme.TextMuted : (_checked ? Color.FromArgb(18, 20, 26) : Theme.TextPrimary);
            using (SolidBrush kb = new SolidBrush(knobColor))
            {
                g.FillEllipse(kb, knobX, knobY, knobSize, knobSize);
            }
        }
    }

    internal sealed class ModernProgressBar : Control
    {
        private int _value;
        public int Value
        {
            get { return _value; }
            set
            {
                int v = Math.Max(0, Math.Min(100, value));
                if (_value != v) { _value = v; Invalidate(); }
            }
        }

        public ModernProgressBar()
        {
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw | ControlStyles.SupportsTransparentBackColor, true);
            Height = 8;
            BackColor = Color.Transparent;
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            Rectangle track = new Rectangle(0, 0, Width - 1, Height - 1);
            using (GraphicsPath p = Theme.RoundedRect(track, Height / 2))
            using (SolidBrush bg = new SolidBrush(Color.FromArgb(32, 37, 50)))
            {
                g.FillPath(bg, p);
            }
            if (_value > 0)
            {
                int fillW = Math.Max(Height, (int)((Width - 1) * (_value / 100.0)));
                Rectangle fillR = new Rectangle(0, 0, Math.Min(Width - 1, fillW), Height - 1);
                using (GraphicsPath fp = Theme.RoundedRect(fillR, Height / 2))
                using (LinearGradientBrush gb = new LinearGradientBrush(fillR, Theme.Gold, Theme.GoldLight, LinearGradientMode.Horizontal))
                {
                    g.FillPath(gb, fp);
                }
            }
        }
    }

    internal sealed class StatusTile : Control
    {
        public string Caption { get; set; }
        public string ValueText { get; set; }
        public Color DotColor { get; set; }

        public StatusTile()
        {
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw | ControlStyles.SupportsTransparentBackColor, true);
            Caption = "";
            ValueText = "";
            DotColor = Theme.TextMuted;
            BackColor = Color.Transparent;
        }

        public void SetStatus(string value, Color color)
        {
            ValueText = value;
            DotColor = color;
            Invalidate();
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.TextRenderingHint = TextRenderingHint.ClearTypeGridFit;

            Rectangle r = new Rectangle(0, 0, Width - 1, Height - 1);
            using (GraphicsPath p = Theme.RoundedRect(r, 8))
            using (SolidBrush bg = new SolidBrush(Theme.BgTile))
            using (Pen border = new Pen(Color.FromArgb(35, 41, 56), 1f))
            {
                g.FillPath(bg, p);
                g.DrawPath(border, p);
            }

            using (SolidBrush dot = new SolidBrush(DotColor))
            {
                g.FillEllipse(dot, 12, 13, 8, 8);
            }
            using (Font capFont = new Font("Segoe UI Semibold", 7.4f))
            {
                TextRenderer.DrawText(g, Caption.ToUpperInvariant(), capFont,
                    new Rectangle(26, 9, Width - 34, 15), Theme.TextMuted,
                    TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
            }
            using (Font valFont = new Font("Segoe UI Semibold", 9.2f))
            {
                TextRenderer.DrawText(g, ValueText, valFont,
                    new Rectangle(12, 26, Width - 22, 20), Theme.TextPrimary,
                    TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
            }
        }
    }

    internal sealed class ModernStepper : Control
    {
        private decimal _value;
        private int _hoverZone;
        private int _pressZone;

        public decimal Minimum { get; set; }
        public decimal Maximum { get; set; }
        public decimal Increment { get; set; }
        public int DecimalPlaces { get; set; }

        public decimal Value
        {
            get { return _value; }
            set
            {
                decimal clamped = value;
                if (clamped < Minimum) clamped = Minimum;
                if (clamped > Maximum) clamped = Maximum;
                clamped = Math.Round(clamped, DecimalPlaces);
                if (_value != clamped)
                {
                    _value = clamped;
                    Invalidate();
                }
            }
        }

        public ModernStepper()
        {
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw | ControlStyles.SupportsTransparentBackColor, true);
            Minimum = 0m;
            Maximum = 100m;
            Increment = 1m;
            DecimalPlaces = 0;
            _value = 0m;
            Size = new Size(116, 26);
            BackColor = Color.Transparent;
            Font = new Font("Consolas", 9.2f, FontStyle.Bold);
            Cursor = Cursors.Hand;
        }

        private int HitZone(Point pt)
        {
            if (pt.X < 28) return -1;
            if (pt.X >= Width - 28) return 1;
            return 0;
        }

        private void Step(int dir)
        {
            Value = _value + (dir * Increment);
        }

        protected override void OnMouseMove(MouseEventArgs e)
        {
            base.OnMouseMove(e);
            int z = HitZone(e.Location);
            if (z != _hoverZone) { _hoverZone = z; Invalidate(); }
        }

        protected override void OnMouseLeave(EventArgs e)
        {
            base.OnMouseLeave(e);
            _hoverZone = 0;
            _pressZone = 0;
            Invalidate();
        }

        protected override void OnMouseDown(MouseEventArgs e)
        {
            base.OnMouseDown(e);
            if (e.Button != MouseButtons.Left) return;
            int z = HitZone(e.Location);
            if (z != 0)
            {
                _pressZone = z;
                Step(z);
                Invalidate();
            }
        }

        protected override void OnMouseUp(MouseEventArgs e)
        {
            base.OnMouseUp(e);
            if (_pressZone != 0) { _pressZone = 0; Invalidate(); }
        }

        protected override void OnMouseWheel(MouseEventArgs e)
        {
            base.OnMouseWheel(e);
            if (e.Delta > 0) Step(1);
            else if (e.Delta < 0) Step(-1);
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            Rectangle outer = new Rectangle(0, 0, Width - 1, Height - 1);
            using (GraphicsPath path = Theme.RoundedRect(outer, 6))
            using (SolidBrush bg = new SolidBrush(Theme.BgInput))
            using (Pen border = new Pen(_hoverZone != 0 ? Theme.BorderHover : Theme.BorderSubtle, 1f))
            {
                g.FillPath(bg, path);

                if (_hoverZone == -1 || _pressZone == -1)
                {
                    g.SetClip(path);
                    Color zc = _pressZone == -1 ? Color.FromArgb(46, 54, 74) : Color.FromArgb(30, 36, 50);
                    using (SolidBrush zb = new SolidBrush(zc)) g.FillRectangle(zb, 0, 0, 28, Height);
                    g.ResetClip();
                }
                if (_hoverZone == 1 || _pressZone == 1)
                {
                    g.SetClip(path);
                    Color zc = _pressZone == 1 ? Color.FromArgb(46, 54, 74) : Color.FromArgb(30, 36, 50);
                    using (SolidBrush zb = new SolidBrush(zc)) g.FillRectangle(zb, Width - 28, 0, 28, Height);
                    g.ResetClip();
                }

                using (Pen div = new Pen(Color.FromArgb(36, 42, 58), 1f))
                {
                    g.DrawLine(div, 28, 4, 28, Height - 5);
                    g.DrawLine(div, Width - 29, 4, Width - 29, Height - 5);
                }

                Color minusCol = (_value <= Minimum) ? Theme.TextMuted : (_hoverZone == -1 ? Theme.Gold : Theme.TextSecondary);
                Color plusCol = (_value >= Maximum) ? Theme.TextMuted : (_hoverZone == 1 ? Theme.Gold : Theme.TextSecondary);
                using (Pen pm = new Pen(minusCol, 1.7f))
                {
                    g.DrawLine(pm, 10, Height / 2, 18, Height / 2);
                }
                using (Pen pp = new Pen(plusCol, 1.7f))
                {
                    int cx = Width - 14;
                    int cy = Height / 2;
                    g.DrawLine(pp, cx - 4, cy, cx + 4, cy);
                    g.DrawLine(pp, cx, cy - 4, cx, cy + 4);
                }

                string txt = DecimalPlaces > 0
                    ? _value.ToString("F" + DecimalPlaces, CultureInfo.InvariantCulture)
                    : ((int)_value).ToString(CultureInfo.InvariantCulture);
                Rectangle valRect = new Rectangle(29, 0, Width - 58, Height);
                TextRenderer.DrawText(g, txt, Font, valRect, Theme.TextPrimary,
                    TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);

                g.DrawPath(border, path);
            }
        }
    }

    internal sealed class AnimusCrestLogo : Control
    {
        public AnimusCrestLogo()
        {
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.SupportsTransparentBackColor, true);
            Size = new Size(34, 34);
            BackColor = Color.Transparent;
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;

            Rectangle bgR = new Rectangle(1, 1, Width - 3, Height - 3);
            using (GraphicsPath bgP = Theme.RoundedRect(bgR, 9))
            using (SolidBrush bg = new SolidBrush(Theme.GoldDim))
            using (Pen border = new Pen(Color.FromArgb(120, Theme.Gold), 1.2f))
            {
                g.FillPath(bg, bgP);
                g.DrawPath(border, bgP);
            }

            float cx = Width / 2f;
            PointF[] outer = new[]
            {
                new PointF(cx, 6f),
                new PointF(Width - 7f, Height - 8f),
                new PointF(cx + 5f, Height - 8f),
                new PointF(cx, 15f),
                new PointF(cx - 5f, Height - 8f),
                new PointF(7f, Height - 8f)
            };
            using (SolidBrush gold = new SolidBrush(Theme.Gold))
            {
                g.FillPolygon(gold, outer);
            }
            using (Pen crossbar = new Pen(Theme.GoldLight, 1.8f))
            {
                g.DrawLine(crossbar, cx - 5.5f, Height - 11.5f, cx + 5.5f, Height - 11.5f);
            }
        }
    }

    // ========================================================================
    // Main Modern Launcher Form (4 Pages + Drag-and-Drop .acrhf)
    // ========================================================================
    internal sealed class LauncherForm : Form
    {
        [DllImport("user32.dll")]
        private static extern bool ReleaseCapture();

        [DllImport("user32.dll")]
        private static extern IntPtr SendMessage(IntPtr hWnd, int msg, int wParam, int lParam);

        private const int WM_NCLBUTTONDOWN = 0xA1;
        private const int HT_CAPTION = 0x2;

        private const int WIN_W = 960;
        private const int WIN_H = 660;
        private const int TITLE_H = 36;
        private const int SIDEBAR_W = 216;
        private const int PAD_X = 24;
        private const int PAD_Y = 18;
        private const int PAGE_W = WIN_W - 2 - SIDEBAR_W - PAD_X * 2;        // 694
        private const int PAGE_H = WIN_H - 2 - TITLE_H - PAD_Y * 2;          // 586

        private PayloadBundle _bundle;
        private bool _busy;
        private string _pendingHotfixFile;

        // Sidebar navigation & pages
        private SidebarNavButton[] _navBtns;
        private Panel[] _pages;
        private Label _lblSideBadge;
        private Label _lblSideDot;

        // Page 0: Install & Launch
        private TextBox _txtGameDir;
        private StatusTile _tileExe;
        private StatusTile _tileMod;
        private StatusTile _tileBackup;
        private StatusTile _tileLoader;
        private Label _lblFpsBanner;
        private ModernToggle _tglCameraPack;
        private ModernToggle _tglPreserveIni;
        private ModernButton _btnInstall;
        private ModernButton _btnLaunch;
        private ModernButton _btnUninstall;
        private ModernButton _btnOpenScripts;
        private ModernButton _btnAutoDetect;
        private ModernButton _btnBrowse;
        private Label _lblProgressText;
        private Label _lblProgressPct;
        private ModernProgressBar _progressBar;
        private TextBox _txtLog;

        // Page 1: Hotfixes (.acrhf)
        private StatusTile _tileHfBase;
        private StatusTile _tileHfActive;
        private StatusTile _tileHfCount;
        private ModernButton _btnApplyHotfix;
        private ModernButton _btnRollbackHotfix;
        private TextBox _txtHotfixStack;
        private Label _lblHfProgressText;
        private Label _lblHfProgressPct;
        private ModernProgressBar _hfProgressBar;

        // Page 2: Player Settings (31 keys)
        private readonly Dictionary<string, Control> _settingControls = new Dictionary<string, Control>(StringComparer.OrdinalIgnoreCase);
        private Label _lblSettingsStatus;

        public LauncherForm(string initialGameDir, string initialHotfixFile)
        {
            SuspendLayout();
            AutoScaleMode = AutoScaleMode.Dpi;
            AutoScaleDimensions = new SizeF(96F, 96F);
            FormBorderStyle = FormBorderStyle.None;
            ClientSize = new Size(WIN_W, WIN_H);
            StartPosition = FormStartPosition.CenterScreen;
            BackColor = Theme.BgWindow;
            ForeColor = Theme.TextPrimary;
            Font = new Font("Segoe UI", 9.5f);
            DoubleBuffered = true;
            AllowDrop = true;
            DragEnter += OnFormDragEnter;
            DragDrop += OnFormDragDrop;

            _pendingHotfixFile = initialHotfixFile;

            try
            {
                _bundle = PayloadBundle.LoadFromEmbeddedResource();
            }
            catch (Exception ex)
            {
                MessageBox.Show(
                    "Failed to load mod data package:\n\n" + ex.Message,
                    "AC: Advanced Puppeteering System -- Setup Error",
                    MessageBoxButtons.OK, MessageBoxIcon.Error);
                throw;
            }

            Text = string.Format(CultureInfo.InvariantCulture,
                "{0} v{1} [{2}]", _bundle.ModName, _bundle.Version, _bundle.BuildTag);
            try { Icon = CreateCrestIcon(); } catch { }

            BuildModernShell();
            SelectPage(0);
            ResumeLayout(true);

            string detected = !string.IsNullOrEmpty(initialGameDir) ? initialGameDir : AcrDetector.AutoDetectGameDir();
            _txtGameDir.Text = detected ?? "";
            RefreshStatusAndSettings();

            Shown += delegate
            {
                _txtGameDir.SelectionLength = 0;
                ActiveControl = _btnInstall;
                if (!string.IsNullOrEmpty(_pendingHotfixFile) && File.Exists(_pendingHotfixFile))
                {
                    string hf = _pendingHotfixFile;
                    _pendingHotfixFile = null;
                    SelectPage(1);
                    PromptAndApplyHotfix(hf);
                }
            };
        }

        private static Icon CreateCrestIcon()
        {
            using (Bitmap bmp = new Bitmap(32, 32))
            using (Graphics g = Graphics.FromImage(bmp))
            {
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.Clear(Color.Transparent);
                using (GraphicsPath bgP = Theme.RoundedRect(new Rectangle(1, 1, 29, 29), 7))
                using (SolidBrush bg = new SolidBrush(Color.FromArgb(24, 22, 16)))
                using (Pen border = new Pen(Theme.Gold, 1.5f))
                {
                    g.FillPath(bg, bgP);
                    g.DrawPath(border, bgP);
                }
                PointF[] tri = new[]
                {
                    new PointF(16f, 5f), new PointF(26f, 25f), new PointF(21f, 25f),
                    new PointF(16f, 14f), new PointF(11f, 25f), new PointF(6f, 25f)
                };
                using (SolidBrush gold = new SolidBrush(Theme.Gold))
                {
                    g.FillPolygon(gold, tri);
                }
                return Icon.FromHandle(bmp.GetHicon());
            }
        }

        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            Theme.ApplyModernWindowChrome(Handle);
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            base.OnPaint(e);
            using (Pen border = new Pen(Theme.BorderSubtle, 1f))
            {
                e.Graphics.DrawRectangle(border, 0, 0, ClientSize.Width - 1, ClientSize.Height - 1);
            }
        }

        private void BeginWindowDrag(object sender, MouseEventArgs e)
        {
            if (e.Button == MouseButtons.Left)
            {
                ReleaseCapture();
                SendMessage(Handle, WM_NCLBUTTONDOWN, HT_CAPTION, 0);
            }
        }

        private void OnFormDragEnter(object sender, DragEventArgs e)
        {
            if (_busy)
            {
                e.Effect = DragDropEffects.None;
                return;
            }
            if (e.Data.GetDataPresent(DataFormats.FileDrop))
            {
                string[] files = e.Data.GetData(DataFormats.FileDrop) as string[];
                if (files != null && files.Length == 1 && files[0].EndsWith(".acrhf", StringComparison.OrdinalIgnoreCase))
                {
                    e.Effect = DragDropEffects.Copy;
                    return;
                }
            }
            e.Effect = DragDropEffects.None;
        }

        private void OnFormDragDrop(object sender, DragEventArgs e)
        {
            if (_busy) return;
            string[] files = e.Data.GetData(DataFormats.FileDrop) as string[];
            if (files != null && files.Length == 1 && files[0].EndsWith(".acrhf", StringComparison.OrdinalIgnoreCase))
            {
                SelectPage(1);
                PromptAndApplyHotfix(files[0]);
            }
        }

        public void SelectPage(int index)
        {
            for (int i = 0; i < _pages.Length; i++)
            {
                _pages[i].Visible = (i == index);
                _navBtns[i].Active = (i == index);
            }
        }

        public void DrawClientToBitmap(Bitmap bmp)
        {
            DrawToBitmap(bmp, new Rectangle(0, 0, Width, Height));
        }

        private static Label MakeLabel(string text, Font font, Color color, int x, int y, bool autoSize)
        {
            Label l = new Label();
            l.UseMnemonic = false;
            l.Text = text;
            l.Font = font;
            l.ForeColor = color;
            l.AutoSize = autoSize;
            l.Location = new Point(x, y);
            return l;
        }

        private void BuildModernShell()
        {
            // ---- Custom Dark Frameless Top Title Bar ----
            Panel titleBar = new Panel();
            titleBar.Location = new Point(1, 1);
            titleBar.Size = new Size(WIN_W - 2, TITLE_H);
            titleBar.BackColor = Color.FromArgb(14, 16, 22);
            titleBar.MouseDown += BeginWindowDrag;
            titleBar.Paint += delegate(object s, PaintEventArgs e)
            {
                using (Pen p = new Pen(Theme.BorderSubtle, 1f))
                {
                    e.Graphics.DrawLine(p, 0, titleBar.Height - 1, titleBar.Width, titleBar.Height - 1);
                }
            };

            Label lblWinTitle = MakeLabel(
                "ASSASSIN'S CREED REVELATIONS  \u2014  AC: ADVANCED PUPPETEERING SYSTEM",
                new Font("Segoe UI Semibold", 8.0f),
                Theme.TextMuted, 16, 10, true);
            lblWinTitle.MouseDown += BeginWindowDrag;
            titleBar.Controls.Add(lblWinTitle);

            ModernButton btnMin = new ModernButton();
            btnMin.Text = "\u2014";
            btnMin.Location = new Point(WIN_W - 86, 4);
            btnMin.Size = new Size(38, 28);
            btnMin.CornerRadius = 6;
            btnMin.BaseColor = Color.FromArgb(14, 16, 22);
            btnMin.HoverColor = Color.FromArgb(34, 40, 54);
            btnMin.ForeColor = Theme.TextSecondary;
            btnMin.Font = new Font("Segoe UI", 9f, FontStyle.Bold);
            btnMin.Click += delegate { WindowState = FormWindowState.Minimized; };

            ModernButton btnClose = new ModernButton();
            btnClose.Text = "\u2715";
            btnClose.Location = new Point(WIN_W - 44, 4);
            btnClose.Size = new Size(38, 28);
            btnClose.CornerRadius = 6;
            btnClose.BaseColor = Color.FromArgb(14, 16, 22);
            btnClose.HoverColor = Color.FromArgb(190, 48, 58);
            btnClose.ForeColor = Theme.TextSecondary;
            btnClose.Font = new Font("Segoe UI", 9f, FontStyle.Bold);
            btnClose.Click += delegate { Close(); };

            titleBar.Controls.Add(btnMin);
            titleBar.Controls.Add(btnClose);
            Controls.Add(titleBar);

            // ---- Left Sidebar ----
            int bodyH = WIN_H - 2 - TITLE_H;
            Panel sidebar = new Panel();
            sidebar.Location = new Point(1, 1 + TITLE_H);
            sidebar.Size = new Size(SIDEBAR_W, bodyH);
            sidebar.BackColor = Theme.BgSidebar;
            sidebar.Paint += delegate(object s, PaintEventArgs e)
            {
                using (Pen p = new Pen(Theme.BorderSubtle, 1f))
                {
                    e.Graphics.DrawLine(p, sidebar.Width - 1, 0, sidebar.Width - 1, sidebar.Height);
                }
            };

            AnimusCrestLogo logo = new AnimusCrestLogo();
            logo.Location = new Point(16, 18);
            sidebar.Controls.Add(logo);

            sidebar.Controls.Add(MakeLabel("ACR : APS", new Font("Segoe UI", 11.0f, FontStyle.Bold), Theme.TextPrimary, 58, 16, true));
            sidebar.Controls.Add(MakeLabel("v" + _bundle.Version + "  \u2022  " + _bundle.BuildTag, new Font("Segoe UI Semibold", 8.2f), Theme.Gold, 59, 37, true));
            sidebar.Controls.Add(MakeLabel("NAVIGATION", new Font("Segoe UI Semibold", 7.4f), Theme.TextMuted, 18, 76, true));

            _navBtns = new SidebarNavButton[4];
            _navBtns[0] = MakeNavBtn("Install & Launch", "Base patch, backup & play", "\u25B6", 98, 0);
            _navBtns[1] = MakeNavBtn("Hotfixes (.acrhf)", "Fast updates & rollback", "\u26A1", 150, 1);
            _navBtns[2] = MakeNavBtn("Player Settings", "31 live INI options", "\u2699", 202, 2);
            _navBtns[3] = MakeNavBtn("Controls & Guide", "5-layer layout & tips", "\u2605", 254, 3);
            sidebar.Controls.AddRange(_navBtns);

            RoundedCard sideFoot = new RoundedCard();
            sideFoot.FillColor = Theme.BgTile;
            sideFoot.BorderColor = Theme.BorderSubtle;
            sideFoot.CornerRadius = 8;
            sideFoot.Size = new Size(SIDEBAR_W - 32, 74);
            sideFoot.Location = new Point(16, bodyH - 90);

            _lblSideDot = MakeLabel("\u25CF", new Font("Segoe UI", 9.5f), Theme.Amber, 10, 10, true);
            _lblSideBadge = MakeLabel("Checking ACR...", new Font("Segoe UI Semibold", 8.6f), Theme.TextPrimary, 26, 11, false);
            _lblSideBadge.Size = new Size(148, 20);
            Label lblSideSub = MakeLabel("60 FPS recommended\nDrop .acrhf here anytime", new Font("Segoe UI", 7.6f), Theme.TextMuted, 12, 34, false);
            lblSideSub.Size = new Size(162, 32);

            sideFoot.Controls.AddRange(new Control[] { _lblSideDot, _lblSideBadge, lblSideSub });
            sidebar.Controls.Add(sideFoot);
            Controls.Add(sidebar);

            // ---- Main Content Area ----
            Panel contentHost = new Panel();
            contentHost.Location = new Point(1 + SIDEBAR_W, 1 + TITLE_H);
            contentHost.Size = new Size(WIN_W - 2 - SIDEBAR_W, bodyH);
            contentHost.BackColor = Theme.BgWindow;
            Controls.Add(contentHost);

            _pages = new Panel[4];
            for (int i = 0; i < 4; i++)
            {
                _pages[i] = new Panel();
                _pages[i].Location = new Point(PAD_X, PAD_Y);
                _pages[i].Size = new Size(PAGE_W, PAGE_H);
                _pages[i].BackColor = Theme.BgWindow;
                _pages[i].Visible = false;
                contentHost.Controls.Add(_pages[i]);
            }

            BuildInstallPage(_pages[0]);
            BuildHotfixPage(_pages[1]);
            BuildSettingsPage(_pages[2]);
            BuildControlsPage(_pages[3]);
        }

        private SidebarNavButton MakeNavBtn(string title, string sub, string glyph, int y, int pageIndex)
        {
            SidebarNavButton btn = new SidebarNavButton();
            btn.Text = title;
            btn.Subtitle = sub;
            btn.IconGlyph = glyph;
            btn.Location = new Point(0, y);
            btn.Size = new Size(SIDEBAR_W - 1, 48);
            btn.Click += delegate { SelectPage(pageIndex); };
            return btn;
        }

        // ---- PAGE 0: INSTALL & LAUNCH ----
        private void BuildInstallPage(Panel page)
        {
            int w = PAGE_W;

            page.Controls.Add(MakeLabel("Install & Launch", new Font("Segoe UI", 16f, FontStyle.Bold), Theme.TextPrimary, 0, 0, true));
            page.Controls.Add(MakeLabel("1-click base installer \u2014 patches all 12 Phase-2 forge packages directly with automatic vanilla backup.", new Font("Segoe UI", 9f), Theme.TextSecondary, 2, 30, true));

            RoundedCard cardGame = new RoundedCard();
            cardGame.Location = new Point(0, 56);
            cardGame.Size = new Size(w, 208);

            cardGame.Controls.Add(MakeLabel("GAME INSTALLATION FOLDER", new Font("Segoe UI Semibold", 7.6f), Theme.TextMuted, 16, 12, true));

            RoundedCard inputWrap = new RoundedCard();
            inputWrap.FillColor = Theme.BgInput;
            inputWrap.BorderColor = Theme.BorderSubtle;
            inputWrap.CornerRadius = 6;
            inputWrap.Location = new Point(16, 30);
            inputWrap.Size = new Size(w - 216, 32);

            _txtGameDir = new TextBox();
            _txtGameDir.BorderStyle = BorderStyle.None;
            _txtGameDir.BackColor = Theme.BgInput;
            _txtGameDir.ForeColor = Theme.TextPrimary;
            _txtGameDir.Font = new Font("Segoe UI", 9.2f);
            _txtGameDir.Location = new Point(10, 7);
            _txtGameDir.Size = new Size(inputWrap.Width - 20, 18);
            _txtGameDir.TextChanged += delegate { if (!_busy) RefreshStatusAndSettings(); };
            inputWrap.Controls.Add(_txtGameDir);

            _btnAutoDetect = new ModernButton();
            _btnAutoDetect.Text = "Auto-Detect";
            _btnAutoDetect.Location = new Point(w - 192, 30);
            _btnAutoDetect.Size = new Size(94, 32);
            _btnAutoDetect.BaseColor = Theme.BgTile;
            _btnAutoDetect.HoverColor = Color.FromArgb(36, 42, 58);
            _btnAutoDetect.BorderColor = Theme.BorderSubtle;
            _btnAutoDetect.Font = new Font("Segoe UI Semibold", 8.5f);
            _btnAutoDetect.Click += delegate
            {
                string d = AcrDetector.AutoDetectGameDir();
                if (!string.IsNullOrEmpty(d))
                {
                    _txtGameDir.Text = d;
                    AppendLog("Auto-detected ACR at: " + d);
                }
                else
                {
                    MessageBox.Show(
                        "Could not automatically locate Assassin's Creed Revelations.\nClick Browse to choose the folder containing ACRSP.exe.",
                        "Auto-Detect", MessageBoxButtons.OK, MessageBoxIcon.Information);
                }
            };

            _btnBrowse = new ModernButton();
            _btnBrowse.Text = "Browse";
            _btnBrowse.Location = new Point(w - 92, 30);
            _btnBrowse.Size = new Size(76, 32);
            _btnBrowse.BaseColor = Theme.BgTile;
            _btnBrowse.HoverColor = Color.FromArgb(36, 42, 58);
            _btnBrowse.BorderColor = Theme.BorderSubtle;
            _btnBrowse.Font = new Font("Segoe UI Semibold", 8.5f);
            _btnBrowse.Click += delegate
            {
                using (FolderBrowserDialog dlg = new FolderBrowserDialog())
                {
                    dlg.Description = "Select your Assassin's Creed Revelations folder (containing ACRSP.exe)";
                    if (Directory.Exists(_txtGameDir.Text)) dlg.SelectedPath = _txtGameDir.Text;
                    if (dlg.ShowDialog(this) == DialogResult.OK) _txtGameDir.Text = dlg.SelectedPath;
                }
            };

            int tileW = (w - 44) / 2;
            _tileExe = new StatusTile { Caption = "Game Executable", Location = new Point(16, 72), Size = new Size(tileW, 52) };
            _tileMod = new StatusTile { Caption = "Installed Mod", Location = new Point(28 + tileW, 72), Size = new Size(tileW, 52) };
            _tileBackup = new StatusTile { Caption = "Vanilla Backup", Location = new Point(16, 130), Size = new Size(tileW, 52) };
            _tileLoader = new StatusTile { Caption = "ASI Loader", Location = new Point(28 + tileW, 130), Size = new Size(tileW, 52) };

            _lblFpsBanner = MakeLabel("", new Font("Segoe UI", 8.2f), Theme.TextSecondary, 16, 187, false);
            _lblFpsBanner.Size = new Size(w - 32, 18);

            cardGame.Controls.AddRange(new Control[]
            {
                inputWrap, _btnAutoDetect, _btnBrowse,
                _tileExe, _tileMod, _tileBackup, _tileLoader, _lblFpsBanner
            });

            RoundedCard cardAct = new RoundedCard();
            cardAct.Location = new Point(0, 276);
            cardAct.Size = new Size(w, 144);

            _tglCameraPack = new ModernToggle { Checked = true, Location = new Point(16, 14) };
            Label lblCam = MakeLabel("Install Camera 9403 Overhaul Pack", new Font("Segoe UI Semibold", 9.4f), Theme.TextPrimary, 66, 11, true);
            lblCam.Cursor = Cursors.Hand;
            Label lblCamSub = MakeLabel("44 custom camera framing & chase rules (optional \u2014 Arno locomotion is always included)", new Font("Segoe UI", 8.2f), Theme.TextSecondary, 66, 29, true);
            lblCam.Click += delegate { if (_tglCameraPack.Enabled) _tglCameraPack.Checked = !_tglCameraPack.Checked; };

            _tglPreserveIni = new ModernToggle { Checked = true, Location = new Point(16, 52) };
            Label lblIni = MakeLabel("Preserve my Player Settings when updating", new Font("Segoe UI Semibold", 9.0f), Theme.TextSecondary, 66, 53, true);
            lblIni.Cursor = Cursors.Hand;
            lblIni.Click += delegate { if (_tglPreserveIni.Enabled) _tglPreserveIni.Checked = !_tglPreserveIni.Checked; };

            _btnInstall = new ModernButton();
            _btnInstall.Text = "Install / Update Base";
            _btnInstall.Location = new Point(16, 90);
            _btnInstall.Size = new Size(206, 40);
            _btnInstall.BaseColor = Theme.Gold;
            _btnInstall.HoverColor = Theme.GoldLight;
            _btnInstall.ForeColor = Color.FromArgb(15, 17, 23);
            _btnInstall.Font = new Font("Segoe UI", 10f, FontStyle.Bold);
            _btnInstall.Click += OnInstallClick;

            _btnLaunch = new ModernButton();
            _btnLaunch.Text = "Launch ACR";
            _btnLaunch.Location = new Point(232, 90);
            _btnLaunch.Size = new Size(144, 40);
            _btnLaunch.BaseColor = Theme.Blue;
            _btnLaunch.HoverColor = Theme.BlueHover;
            _btnLaunch.ForeColor = Color.White;
            _btnLaunch.Font = new Font("Segoe UI", 9.8f, FontStyle.Bold);
            _btnLaunch.Click += OnLaunchClick;

            _btnUninstall = new ModernButton();
            _btnUninstall.Text = "Restore Vanilla";
            _btnUninstall.Location = new Point(386, 90);
            _btnUninstall.Size = new Size(156, 40);
            _btnUninstall.BaseColor = Theme.RedBg;
            _btnUninstall.HoverColor = Color.FromArgb(72, 30, 38);
            _btnUninstall.BorderColor = Theme.RedBorder;
            _btnUninstall.ForeColor = Theme.Red;
            _btnUninstall.Font = new Font("Segoe UI Semibold", 9.2f);
            _btnUninstall.Click += OnUninstallClick;

            _btnOpenScripts = new ModernButton();
            _btnOpenScripts.Text = "Open scripts/";
            _btnOpenScripts.Location = new Point(552, 90);
            _btnOpenScripts.Size = new Size(126, 40);
            _btnOpenScripts.BaseColor = Theme.BgTile;
            _btnOpenScripts.HoverColor = Color.FromArgb(36, 42, 58);
            _btnOpenScripts.BorderColor = Theme.BorderSubtle;
            _btnOpenScripts.ForeColor = Theme.TextSecondary;
            _btnOpenScripts.Font = new Font("Segoe UI Semibold", 8.8f);
            _btnOpenScripts.Click += delegate
            {
                string sDir = Path.Combine(_txtGameDir.Text.Trim(), "scripts");
                string openDir = Directory.Exists(sDir) ? sDir : _txtGameDir.Text.Trim();
                if (Directory.Exists(openDir)) Process.Start("explorer.exe", openDir);
            };

            cardAct.Controls.AddRange(new Control[]
            {
                _tglCameraPack, lblCam, lblCamSub, _tglPreserveIni, lblIni,
                _btnInstall, _btnLaunch, _btnUninstall, _btnOpenScripts
            });

            RoundedCard cardLog = new RoundedCard();
            cardLog.Location = new Point(0, 432);
            cardLog.Size = new Size(w, PAGE_H - 432);

            _lblProgressText = MakeLabel("Ready to install.", new Font("Segoe UI Semibold", 8.5f), Theme.TextSecondary, 16, 10, false);
            _lblProgressText.Size = new Size(w - 90, 18);

            _lblProgressPct = MakeLabel("0%", new Font("Segoe UI Semibold", 8.5f), Theme.Gold, w - 70, 10, false);
            _lblProgressPct.TextAlign = ContentAlignment.MiddleRight;
            _lblProgressPct.Size = new Size(54, 18);

            _progressBar = new ModernProgressBar();
            _progressBar.Location = new Point(16, 32);
            _progressBar.Size = new Size(w - 32, 8);

            RoundedCard logWrap = new RoundedCard();
            logWrap.FillColor = Theme.BgInput;
            logWrap.BorderColor = Color.FromArgb(30, 35, 48);
            logWrap.CornerRadius = 6;
            logWrap.Location = new Point(16, 48);
            logWrap.Size = new Size(w - 32, cardLog.Height - 60);

            _txtLog = new TextBox();
            _txtLog.Location = new Point(8, 6);
            _txtLog.Size = new Size(logWrap.Width - 16, logWrap.Height - 12);
            _txtLog.Multiline = true;
            _txtLog.WordWrap = true;
            _txtLog.ReadOnly = true;
            _txtLog.ScrollBars = ScrollBars.Vertical;
            _txtLog.BackColor = Theme.BgInput;
            _txtLog.ForeColor = Color.FromArgb(182, 194, 212);
            _txtLog.Font = new Font("Consolas", 8.4f);
            _txtLog.BorderStyle = BorderStyle.None;
            Theme.ApplyDarkScrollTheme(_txtLog);
            logWrap.Controls.Add(_txtLog);

            cardLog.Controls.AddRange(new Control[] { _lblProgressText, _lblProgressPct, _progressBar, logWrap });
            page.Controls.AddRange(new Control[] { cardGame, cardAct, cardLog });

            AppendLog(string.Format(CultureInfo.InvariantCulture,
                "Payload verified: {0} v{1} [{2}] | [30] Fix={3} | [29] Loco={4} + Cam={5} | 10x Outfits={6} each.",
                _bundle.ModName, _bundle.Version, _bundle.BuildTag,
                _bundle.Patch30Count, _bundle.Patch29LocoCount, _bundle.Patch29CamCount, _bundle.PatchEzioCount));
        }

        // ---- PAGE 1: MODULAR HOTFIXES (.acrhf) ----
        private void BuildHotfixPage(Panel page)
        {
            int w = PAGE_W;

            page.Controls.Add(MakeLabel("Modular Hotfixes (.acrhf)", new Font("Segoe UI", 16f, FontStyle.Bold), Theme.TextPrimary, 0, 0, true));
            page.Controls.Add(MakeLabel("Apply lightweight updates without re-downloading the base installer \u2014 ASI patches apply in <1 second.", new Font("Segoe UI", 9f), Theme.TextSecondary, 2, 30, true));

            // 3 Summary Tiles
            int tw = (w - 24) / 3;
            _tileHfBase = new StatusTile { Caption = "Base Version", Location = new Point(0, 58), Size = new Size(tw, 54) };
            _tileHfActive = new StatusTile { Caption = "Active Version", Location = new Point(tw + 12, 58), Size = new Size(tw, 54) };
            _tileHfCount = new StatusTile { Caption = "Applied Hotfixes", Location = new Point((tw + 12) * 2, 58), Size = new Size(w - (tw + 12) * 2, 54) };

            // Dropzone & Action Card
            RoundedCard cardDrop = new RoundedCard();
            cardDrop.Location = new Point(0, 124);
            cardDrop.Size = new Size(w, 154);

            cardDrop.Controls.Add(MakeLabel("APPLY OR ROLLBACK HOTFIX", new Font("Segoe UI Semibold", 7.8f), Theme.Gold, 16, 14, true));
            Label lblHint1 = MakeLabel(
                "Drag & drop any ACR_APS_HF*.acrhf package anywhere onto this window, or browse for one below.",
                new Font("Segoe UI Semibold", 9.2f), Theme.TextPrimary, 16, 38, false);
            lblHint1.Size = new Size(w - 32, 22);

            Label lblHint2 = MakeLabel(
                "\u2022 ASI-only hotfixes update ACR_APS.asi instantly (0 bytes touched in DataPC.forge)\r\n" +
                "\u2022 Forge-delta hotfixes rebuild cleanly onto your pristine vanilla backup with zero bloat",
                new Font("Segoe UI", 8.4f), Theme.TextSecondary, 16, 62, false);
            lblHint2.Size = new Size(w - 32, 34);

            _btnApplyHotfix = new ModernButton();
            _btnApplyHotfix.Text = "Apply Hotfix (.acrhf)...";
            _btnApplyHotfix.Location = new Point(16, 102);
            _btnApplyHotfix.Size = new Size(216, 38);
            _btnApplyHotfix.BaseColor = Theme.Gold;
            _btnApplyHotfix.HoverColor = Theme.GoldLight;
            _btnApplyHotfix.ForeColor = Color.FromArgb(15, 17, 23);
            _btnApplyHotfix.Font = new Font("Segoe UI", 9.6f, FontStyle.Bold);
            _btnApplyHotfix.Click += OnBrowseHotfixClick;

            _btnRollbackHotfix = new ModernButton();
            _btnRollbackHotfix.Text = "Rollback Last Hotfix";
            _btnRollbackHotfix.Location = new Point(244, 102);
            _btnRollbackHotfix.Size = new Size(188, 38);
            _btnRollbackHotfix.BaseColor = Theme.RedBg;
            _btnRollbackHotfix.HoverColor = Color.FromArgb(72, 30, 38);
            _btnRollbackHotfix.BorderColor = Theme.RedBorder;
            _btnRollbackHotfix.ForeColor = Theme.Red;
            _btnRollbackHotfix.Font = new Font("Segoe UI Semibold", 9.2f);
            _btnRollbackHotfix.Click += OnRollbackHotfixClick;

            cardDrop.Controls.AddRange(new Control[] { lblHint1, lblHint2, _btnApplyHotfix, _btnRollbackHotfix });

            // Applied Stack Card
            RoundedCard cardStack = new RoundedCard();
            cardStack.Location = new Point(0, 290);
            cardStack.Size = new Size(w, 224);

            cardStack.Controls.Add(MakeLabel("APPLIED HOTFIX STACK (NEWEST LAST)", new Font("Segoe UI Semibold", 7.8f), Theme.Gold, 16, 12, true));

            RoundedCard stackWrap = new RoundedCard();
            stackWrap.FillColor = Theme.BgInput;
            stackWrap.BorderColor = Color.FromArgb(30, 35, 48);
            stackWrap.CornerRadius = 6;
            stackWrap.Location = new Point(16, 36);
            stackWrap.Size = new Size(w - 32, cardStack.Height - 50);

            _txtHotfixStack = new TextBox();
            _txtHotfixStack.Location = new Point(10, 8);
            _txtHotfixStack.Size = new Size(stackWrap.Width - 20, stackWrap.Height - 16);
            _txtHotfixStack.Multiline = true;
            _txtHotfixStack.WordWrap = true;
            _txtHotfixStack.ReadOnly = true;
            _txtHotfixStack.ScrollBars = ScrollBars.Vertical;
            _txtHotfixStack.BackColor = Theme.BgInput;
            _txtHotfixStack.ForeColor = Theme.TextPrimary;
            _txtHotfixStack.Font = new Font("Consolas", 8.8f);
            _txtHotfixStack.BorderStyle = BorderStyle.None;
            Theme.ApplyDarkScrollTheme(_txtHotfixStack);
            stackWrap.Controls.Add(_txtHotfixStack);
            cardStack.Controls.Add(stackWrap);

            // Progress Strip
            RoundedCard cardProg = new RoundedCard();
            cardProg.Location = new Point(0, 526);
            cardProg.Size = new Size(w, PAGE_H - 526);

            _lblHfProgressText = MakeLabel("Ready for .acrhf hotfix.", new Font("Segoe UI Semibold", 8.5f), Theme.TextSecondary, 16, 12, false);
            _lblHfProgressText.Size = new Size(w - 90, 18);

            _lblHfProgressPct = MakeLabel("0%", new Font("Segoe UI Semibold", 8.5f), Theme.Gold, w - 70, 12, false);
            _lblHfProgressPct.TextAlign = ContentAlignment.MiddleRight;
            _lblHfProgressPct.Size = new Size(54, 18);

            _hfProgressBar = new ModernProgressBar();
            _hfProgressBar.Location = new Point(16, 36);
            _hfProgressBar.Size = new Size(w - 32, 8);

            cardProg.Controls.AddRange(new Control[] { _lblHfProgressText, _lblHfProgressPct, _hfProgressBar });
            page.Controls.AddRange(new Control[] { _tileHfBase, _tileHfActive, _tileHfCount, cardDrop, cardStack, cardProg });
        }

        // ---- PAGE 2: PLAYER SETTINGS (31 INI KEYS) ----
        private void BuildSettingsPage(Panel page)
        {
            int w = PAGE_W;

            page.Controls.Add(MakeLabel("Player Settings", new Font("Segoe UI", 16f, FontStyle.Bold), Theme.TextPrimary, 0, 0, true));
            page.Controls.Add(MakeLabel("Tune all 31 player-facing options in ACR_APS.ini \u2014 press F10 in-game to hot-reload live.", new Font("Segoe UI", 9f), Theme.TextSecondary, 2, 30, true));

            Panel scroll = new Panel();
            scroll.Location = new Point(0, 56);
            scroll.Size = new Size(w, PAGE_H - 124);
            scroll.AutoScroll = true;
            scroll.BackColor = Theme.BgWindow;
            Theme.ApplyDarkScrollTheme(scroll);

            int y = 0;
            y = AddToggleCard(scroll, y, "GENERAL & PUPPETEERING ASSISTS", new[]
            {
                new[] { "Enabled", "Enable AC: Advanced Puppeteering System", "Master enable switch (OFF = dormant vanilla)" },
                new[] { "AutoJump", "Context Edge Auto-Freerun", "ON = Smart LT/RT edge flow (Recommended) | OFF = Manual A-jump only" },
                new[] { "DynamicHeadLookAt", "Dynamic Head Look-At", "Ezio naturally looks toward your active parkour target" },
                new[] { "DisableStumble", "Disable Ledge Stumble", "Suppresses unwanted stumble clips on sprint & vault landings" },
                new[] { "AutoCalibrate", "Auto-Calibrate Controller Stick", "Automatically adapts to your controller's stick throw & flick range" },
                new[] { "GateWallClimbToATap", "Require A Tap to Wall-Climb", "Prevents accidental wall climbing when running past walls" },
                new[] { "SwingRequireStickRelease", "Require Stick Release per Bar Swing", "OFF = Continuous flow across bars | ON = Re-press stick per bar" },
                new[] { "AllowStandOnPoles", "Allow Standing on Narrow Poles", "ON = Perch & Swing on poles | OFF = Swing-through only" }
            });

            y = AddNumberCard(scroll, y + 12, "MOVEMENT SPEEDS, TURNING & DEADZONE", new object[][]
            {
                new object[] { "WalkScale", "Walk Speed Scale", 0.50m, 1.50m, 0.05m, 2 },
                new object[] { "JogScale", "Jog (LT) Speed Scale", 0.50m, 1.50m, 0.05m, 2 },
                new object[] { "SprintScale", "Sprint (RT) Speed Scale", 0.50m, 1.50m, 0.05m, 2 },
                new object[] { "ChaseScale", "Chase (LT + RT) Speed Scale", 0.50m, 1.50m, 0.05m, 2 },
                new object[] { "JogPlayRate", "Jog Animation Rate", 0.60m, 1.50m, 0.05m, 2 },
                new object[] { "SprintPlayRate", "Sprint Animation Rate", 0.60m, 1.50m, 0.05m, 2 },
                new object[] { "GroundTurnRateWalk", "Ground Turn Rate (Walk)", 4.00m, 25.00m, 0.50m, 2 },
                new object[] { "GroundTurnRateJog", "Ground Turn Rate (Jog)", 4.00m, 25.00m, 0.50m, 2 },
                new object[] { "GroundTurnRateSprint", "Ground Turn Rate (Sprint)", 4.00m, 25.00m, 0.50m, 2 },
                new object[] { "GroundTurnStepCadence", "Ground Turn Step Cadence", 0.50m, 2.00m, 0.05m, 2 },
                new object[] { "StickDeadzone", "Left Stick Deadzone", 0.02m, 0.40m, 0.01m, 2 }
            });

            y = AddNumberCard(scroll, y + 12, "BUTTON HOLD & TAP TIMINGS (60 HZ TICKS)", new object[][]
            {
                new object[] { "L3EagleHoldTicks", "L3 Hold -> Eagle Vision", 5m, 40m, 1m, 0 },
                new object[] { "R3CamHoldTicks", "R3 Hold -> Reset Camera", 5m, 40m, 1m, 0 },
                new object[] { "BHoldForceGrabTicks", "B Hold -> Force-Grab", 4m, 30m, 1m, 0 },
                new object[] { "BDoubleTapTicks", "B Double-Tap Window", 6m, 40m, 1m, 0 },
                new object[] { "AHoldForceFootTicks", "A Hold -> Force-Foot", 4m, 30m, 1m, 0 },
                new object[] { "QuickTrickTapTicks", "LB Quick-Flip Tap Window", 4m, 30m, 1m, 0 },
                new object[] { "VaultVariantTapTicks", "RB Vault Variant Window", 4m, 30m, 1m, 0 },
                new object[] { "VaultAirTimingTicks", "Air-to-Vault Buffer Window", 4m, 60m, 1m, 0 },
                new object[] { "AutoFreerunGateTicks", "Auto-Freerun Engage Gate", 0m, 60m, 1m, 0 },
                new object[] { "AutoFreerunIdleDecayTicks", "Auto-Freerun Idle Decay", 0m, 300m, 5m, 0 }
            });

            y = AddHotkeyCard(scroll, y + 12, "IN-GAME HOTKEYS (VIRTUAL KEY HEX)", new[]
            {
                new[] { "HotReloadVK", "Hot-Reload INI Key (default 0x79 = F10)" },
                new[] { "CalibrateHotkeyVK", "Stick Calibration Key (default 0x78 = F9)" }
            });

            scroll.Controls.Add(new Panel { Location = new Point(0, y), Size = new Size(10, 12), BackColor = Color.Transparent });

            RoundedCard bar = new RoundedCard();
            bar.Location = new Point(0, PAGE_H - 56);
            bar.Size = new Size(w, 56);

            ModernButton btnSave = new ModernButton();
            btnSave.Text = "Save Settings";
            btnSave.Location = new Point(12, 10);
            btnSave.Size = new Size(134, 36);
            btnSave.BaseColor = Theme.Gold;
            btnSave.HoverColor = Theme.GoldLight;
            btnSave.ForeColor = Color.FromArgb(15, 17, 23);
            btnSave.Font = new Font("Segoe UI", 9.4f, FontStyle.Bold);
            btnSave.Click += OnSaveSettingsClick;

            ModernButton btnReload = new ModernButton();
            btnReload.Text = "Reload";
            btnReload.Location = new Point(156, 10);
            btnReload.Size = new Size(80, 36);
            btnReload.BaseColor = Theme.BgTile;
            btnReload.HoverColor = Color.FromArgb(36, 42, 58);
            btnReload.BorderColor = Theme.BorderSubtle;
            btnReload.Click += delegate
            {
                LoadSettingsIntoUi(false);
                _lblSettingsStatus.Text = "Reloaded current settings from disk.";
                _lblSettingsStatus.ForeColor = Theme.TextSecondary;
            };

            ModernButton btnDefaults = new ModernButton();
            btnDefaults.Text = "Reset Defaults";
            btnDefaults.Location = new Point(246, 10);
            btnDefaults.Size = new Size(116, 36);
            btnDefaults.BaseColor = Theme.RedBg;
            btnDefaults.HoverColor = Color.FromArgb(72, 30, 38);
            btnDefaults.BorderColor = Theme.RedBorder;
            btnDefaults.ForeColor = Theme.Red;
            btnDefaults.Click += delegate
            {
                LoadSettingsIntoUi(true);
                _lblSettingsStatus.Text = "Defaults loaded \u2014 click Save Settings to apply.";
                _lblSettingsStatus.ForeColor = Theme.Amber;
            };

            _lblSettingsStatus = MakeLabel("Press F10 in-game to apply changes live.", new Font("Segoe UI", 8.5f), Theme.TextSecondary, 374, 18, false);
            _lblSettingsStatus.Size = new Size(w - 386, 20);

            bar.Controls.AddRange(new Control[] { btnSave, btnReload, btnDefaults, _lblSettingsStatus });
            page.Controls.AddRange(new Control[] { scroll, bar });
        }

        private int AddToggleCard(Panel parent, int topY, string heading, string[][] rows)
        {
            int cw = PAGE_W - 24;
            int rowH = 44;
            int cardH = 38 + rows.Length * rowH + 6;
            RoundedCard card = new RoundedCard();
            card.Location = new Point(0, topY);
            card.Size = new Size(cw, cardH);

            card.Controls.Add(MakeLabel(heading, new Font("Segoe UI Semibold", 7.8f), Theme.Gold, 16, 13, true));

            int ry = 36;
            for (int i = 0; i < rows.Length; i++)
            {
                string key = rows[i][0];
                string title = rows[i][1];
                string hint = rows[i][2];

                if (i > 0)
                {
                    card.Controls.Add(new Panel { Location = new Point(16, ry), Size = new Size(cw - 32, 1), BackColor = Color.FromArgb(34, 40, 54) });
                }

                Label lt = MakeLabel(title, new Font("Segoe UI Semibold", 9.2f), Theme.TextPrimary, 16, ry + 6, true);
                Label lh = MakeLabel(hint, new Font("Segoe UI", 8.0f), Theme.TextMuted, 16, ry + 24, true);
                ModernToggle tgl = new ModernToggle { Location = new Point(cw - 56, ry + 12) };
                lt.Cursor = Cursors.Hand;
                lt.Click += delegate { tgl.Checked = !tgl.Checked; };

                card.Controls.AddRange(new Control[] { lt, lh, tgl });
                _settingControls[key] = tgl;
                ry += rowH;
            }
            parent.Controls.Add(card);
            return topY + cardH;
        }

        private int AddNumberCard(Panel parent, int topY, string heading, object[][] rows)
        {
            int cw = PAGE_W - 24;
            int rowH = 34;
            int cardH = 38 + rows.Length * rowH + 8;
            RoundedCard card = new RoundedCard();
            card.Location = new Point(0, topY);
            card.Size = new Size(cw, cardH);

            card.Controls.Add(MakeLabel(heading, new Font("Segoe UI Semibold", 7.8f), Theme.Gold, 16, 13, true));

            int ry = 36;
            for (int i = 0; i < rows.Length; i++)
            {
                string key = (string)rows[i][0];
                string label = (string)rows[i][1];
                decimal min = (decimal)rows[i][2];
                decimal max = (decimal)rows[i][3];
                decimal inc = (decimal)rows[i][4];
                int dec = (int)rows[i][5];

                if (i > 0)
                {
                    card.Controls.Add(new Panel { Location = new Point(16, ry), Size = new Size(cw - 32, 1), BackColor = Color.FromArgb(34, 40, 54) });
                }

                Label lbl = MakeLabel(label, new Font("Segoe UI", 9.2f), Theme.TextPrimary, 16, ry + 8, true);
                ModernStepper stp = new ModernStepper
                {
                    Location = new Point(cw - 132, ry + 4),
                    Size = new Size(116, 26),
                    Minimum = min,
                    Maximum = max,
                    Increment = inc,
                    DecimalPlaces = dec
                };
                card.Controls.AddRange(new Control[] { lbl, stp });
                _settingControls[key] = stp;
                ry += rowH;
            }
            parent.Controls.Add(card);
            return topY + cardH;
        }

        private int AddHotkeyCard(Panel parent, int topY, string heading, string[][] rows)
        {
            int cw = PAGE_W - 24;
            int rowH = 34;
            int cardH = 38 + rows.Length * rowH + 8;
            RoundedCard card = new RoundedCard();
            card.Location = new Point(0, topY);
            card.Size = new Size(cw, cardH);

            card.Controls.Add(MakeLabel(heading, new Font("Segoe UI Semibold", 7.8f), Theme.Gold, 16, 13, true));

            int ry = 36;
            for (int i = 0; i < rows.Length; i++)
            {
                string key = rows[i][0];
                string label = rows[i][1];
                if (i > 0)
                {
                    card.Controls.Add(new Panel { Location = new Point(16, ry), Size = new Size(cw - 32, 1), BackColor = Color.FromArgb(34, 40, 54) });
                }
                Label lbl = MakeLabel(label, new Font("Segoe UI", 9.2f), Theme.TextPrimary, 16, ry + 8, true);
                RoundedCard tbWrap = new RoundedCard
                {
                    Location = new Point(cw - 132, ry + 4),
                    Size = new Size(116, 26),
                    FillColor = Theme.BgInput,
                    BorderColor = Theme.BorderSubtle,
                    CornerRadius = 6
                };
                TextBox tb = new TextBox
                {
                    Location = new Point(8, 4),
                    Size = new Size(100, 18),
                    BackColor = Theme.BgInput,
                    ForeColor = Theme.Gold,
                    Font = new Font("Consolas", 9.2f, FontStyle.Bold),
                    BorderStyle = BorderStyle.None,
                    TextAlign = HorizontalAlignment.Center
                };
                tbWrap.Controls.Add(tb);
                card.Controls.AddRange(new Control[] { lbl, tbWrap });
                _settingControls[key] = tb;
                ry += rowH;
            }
            parent.Controls.Add(card);
            return topY + cardH;
        }

        // ---- PAGE 3: VISUAL CONTROLS & GUIDE ----
        private void BuildControlsPage(Panel page)
        {
            int w = PAGE_W;

            page.Controls.Add(MakeLabel("Controls & Guide", new Font("Segoe UI", 16f, FontStyle.Bold), Theme.TextPrimary, 0, 0, true));
            page.Controls.Add(MakeLabel("Classic AC Puppeteering expanded: 5-layer XInput control map, vaults, interrupts & hotfix tips.", new Font("Segoe UI", 9f), Theme.TextSecondary, 2, 30, true));

            Panel scroll = new Panel();
            scroll.Location = new Point(0, 56);
            scroll.Size = new Size(w, PAGE_H - 56);
            scroll.AutoScroll = true;
            scroll.BackColor = Theme.BgWindow;
            Theme.ApplyDarkScrollTheme(scroll);

            int y = 0;
            y = AddControlCard(scroll, y, "LAYER 1 & 2 \u2014 GLOBAL & ROAM (NO LT/RT)", new[]
            {
                new[] { "L3 Hold", "Eagle Vision (works in any layer)" },
                new[] { "R3 Tap / Hold", "Target Lock-On (Tap)  |  Reset Camera (Hold)" },
                new[] { "Mid-Air B Alone", "Breakfall / Hookblade Reach / Zipline Catch (!LT && !RT)" },
                new[] { "L3 Tap (Roam)", "Toggle Stealth Crouch" },
                new[] { "B Tap / 2x Tap", "Grab Ledge / Drop Down" },
                new[] { "Hang + RB Tap", "Vault UP onto ledge or bar (Hold RB = Weapon Wheel)" }
            });

            y = AddControlCard(scroll, y + 12, "LAYER 3, 4 & 5 \u2014 COMBAT, CHASE & PARKOUR", new[]
            {
                new[] { "Combat", "100% Vanilla combat (mod yields automatically)" },
                new[] { "LT + RT", "Chase Mode: Auto-Freerun speed boost + L3 Tap = Fast Roll" },
                new[] { "LT (Jog)", "Close, controlled hops, safe drops & roof-lip vaults" },
                new[] { "RT (Sprint)", "Far & upward reach, athletic leaps & wall-runs" },
                new[] { "A Tap / Hold", "Contextual Jump (Tap)  |  Force-Foot onto beams/ledges (Hold)" },
                new[] { "B Hold / X Hold", "Force-Grab / Dive-to-Hang (B)  |  Freeform jump (X)" },
                new[] { "L3 Tap (Parkour)", "Roll / Breakfall on landing" },
                new[] { "Wall-Run / Hang", "Wall-Run: Tap A or Flick Stick away mid-entry | Hang: 360 Flick eject" }
            });

            y = AddControlCard(scroll, y + 12, "FLIPS, VAULTS & BAR SWING", new[]
            {
                new[] { "(LT|RT) + LB Tap", "Quick-Flip (Ground / Wall / Bar / Mid-Air)" },
                new[] { "(LT|RT) + LB + X/Y/B", "Hold LB + X / Y / B for Flip Style 1 / 2 / 3" },
                new[] { "(LT|RT) + RB Tap", "Vault obstacle (or Hold RB + X / B / Y = Kong / Dash / 360)" },
                new[] { "LT vs RT Roof Lip", "LT = Vault-Down (auto 180 Hang on big drops) | RT = Jump + Air-Vault" },
                new[] { "Double-Kong", "Tap RB / X / B / Y mid-vault to chain Double-Kong across wide roofs" },
                new[] { "Mid-Vault Exit", "B+RT Grab  |  B+LT 180 Hang  |  X Freeform  |  A Jump-Cut  |  LB Flip" },
                new[] { "Bar Swing + Y Tap", "Triggers pump swing | Stick/Flick releases | Y Tap = Horse Flip 180" }
            });

            y = AddControlCard(scroll, y + 12, "HOTFIXES, 60 FPS & SUPPORT", new[]
            {
                new[] { "60 FPS Cap", "Lock ACR to 60 FPS (GPU driver or ModernFixes.asi) for best physics" },
                new[] { "F10 / F9 Keys", "F10 = Live-reload ACR_APS.ini  |  F9 = 5-sec stick calibration" },
                new[] { ".acrhf Hotfixes", "Drop any ACR_APS_HF*.acrhf file onto this launcher for instant updates" },
                new[] { "Bug Reports", "Click 'Open scripts/' and attach ACR_APS.log with a short clip/note" },
                new[] { "1-Click Restore", "Click 'Restore Vanilla' anytime to revert DataPC.forge byte-for-byte" }
            });

            scroll.Controls.Add(new Panel { Location = new Point(0, y), Size = new Size(10, 12), BackColor = Color.Transparent });
            page.Controls.Add(scroll);
        }

        private int AddControlCard(Panel parent, int topY, string heading, string[][] rows)
        {
            int cw = PAGE_W - 24;
            int rowH = 30;
            int cardH = 36 + rows.Length * rowH + 8;
            RoundedCard card = new RoundedCard();
            card.Location = new Point(0, topY);
            card.Size = new Size(cw, cardH);

            card.Controls.Add(MakeLabel(heading, new Font("Segoe UI Semibold", 7.8f), Theme.Gold, 16, 12, true));

            int ry = 34;
            for (int i = 0; i < rows.Length; i++)
            {
                string keyLabel = rows[i][0];
                string descText = rows[i][1];

                RoundedCard pill = new RoundedCard();
                pill.FillColor = Theme.BgTile;
                pill.BorderColor = Theme.BorderSubtle;
                pill.CornerRadius = 5;
                pill.Location = new Point(16, ry + 3);
                pill.Size = new Size(162, 23);

                Label lk = MakeLabel(keyLabel, new Font("Consolas", 8.4f, FontStyle.Bold), Theme.GoldLight, 0, 0, false);
                lk.TextAlign = ContentAlignment.MiddleCenter;
                lk.Dock = DockStyle.Fill;
                pill.Controls.Add(lk);

                Label ld = MakeLabel(descText, new Font("Segoe UI", 8.9f), Theme.TextPrimary, 190, ry + 5, false);
                ld.Size = new Size(cw - 204, 20);

                card.Controls.AddRange(new Control[] { pill, ld });
                ry += rowH;
            }
            parent.Controls.Add(card);
            return topY + cardH;
        }

        private void AppendLog(string line)
        {
            if (InvokeRequired)
            {
                BeginInvoke(new Action<string>(AppendLog), line);
                return;
            }
            string ts = DateTime.Now.ToString("HH:mm:ss", CultureInfo.InvariantCulture);
            _txtLog.AppendText("[" + ts + "] " + line + "\r\n");
        }

        private void SetProgressAll(int pct, string msg)
        {
            int clamped = Math.Max(0, Math.Min(100, pct));
            _progressBar.Value = clamped;
            _lblProgressPct.Text = clamped + "%";
            _lblProgressText.Text = msg;
            _hfProgressBar.Value = clamped;
            _lblHfProgressPct.Text = clamped + "%";
            _lblHfProgressText.Text = msg;
        }

        private void SetBusy(bool busy)
        {
            _busy = busy;
            _btnInstall.Enabled = !busy;
            _btnLaunch.Enabled = !busy;
            _btnUninstall.Enabled = !busy;
            _btnAutoDetect.Enabled = !busy;
            _btnBrowse.Enabled = !busy;
            _txtGameDir.ReadOnly = busy;
            _tglCameraPack.Enabled = !busy;
            _tglPreserveIni.Enabled = !busy;
            _btnApplyHotfix.Enabled = !busy;
            _btnRollbackHotfix.Enabled = !busy;
        }

        private void RefreshStatusAndSettings()
        {
            GameInspectResult st = AcrDetector.Inspect(_txtGameDir.Text);

            if (!st.DirExists)
            {
                _tileExe.SetStatus("Not selected", Theme.Amber);
                _tileMod.SetStatus("--", Theme.TextMuted);
                _tileBackup.SetStatus("--", Theme.TextMuted);
                _tileLoader.SetStatus("--", Theme.TextMuted);
                _tileHfBase.SetStatus("Not installed", Theme.TextMuted);
                _tileHfActive.SetStatus("--", Theme.TextMuted);
                _tileHfCount.SetStatus("0", Theme.TextMuted);
                _txtHotfixStack.Text = "Select your Assassin's Creed Revelations folder first.";
                _lblFpsBanner.Text = "Select your Assassin's Creed Revelations folder to check status and install.";
                _lblFpsBanner.ForeColor = Theme.TextSecondary;
                _lblSideDot.ForeColor = Theme.Amber;
                _lblSideBadge.Text = "Select ACR folder";
                _btnInstall.Enabled = false;
                _btnLaunch.Enabled = false;
                _btnUninstall.Enabled = false;
                _btnApplyHotfix.Enabled = false;
                _btnRollbackHotfix.Enabled = false;
                LoadSettingsIntoUi(true);
                return;
            }

            if (st.AcrspSignatureValid && st.ForgeHeaderValid)
            {
                _tileExe.SetStatus("ACRSP.exe v1.03 Verified", Theme.Green);
            }
            else if (!st.HasAcrspExe)
            {
                _tileExe.SetStatus("ACRSP.exe missing", Theme.Red);
            }
            else if (!st.HasDataPcForge || !st.ForgeHeaderValid)
            {
                _tileExe.SetStatus("DataPC.forge invalid", Theme.Red);
            }
            else
            {
                _tileExe.SetStatus(st.AcrspMessage, Theme.Red);
            }

            if (st.HasModAsi)
            {
                string verStr = !string.IsNullOrEmpty(st.ActiveVersion) ? ("v" + st.ActiveVersion) : "Installed";
                string camStr = st.InstalledCameraPack ? " + Cam" : "";
                string hfStr = st.AppliedHotfixes.Count > 0 ? (" (" + st.AppliedHotfixes.Count + " HF)") : "";
                _tileMod.SetStatus(verStr + camStr + hfStr, Theme.Green);
            }
            else if (st.HasLegacyUnityAsi)
            {
                _tileMod.SetStatus("Legacy UnityParkour (Auto-upgrade)", Theme.Amber);
            }
            else
            {
                _tileMod.SetStatus("Not Installed", Theme.Amber);
            }

            if (st.HasVanillaBackup)
                _tileBackup.SetStatus("Protected (Restore Ready)", Theme.Green);
            else
                _tileBackup.SetStatus("Auto-backup on install", Theme.TextSecondary);

            if (st.HasDinput8)
                _tileLoader.SetStatus("dinput8.dll Ready", Theme.Green);
            else
                _tileLoader.SetStatus("Auto-install on setup", Theme.TextSecondary);

            // Hotfix Tab status
            if (st.HasModAsi && st.HasBaseCache)
            {
                _tileHfBase.SetStatus("v" + (st.BaseVersion ?? _bundle.Version), Theme.Green);
                _tileHfActive.SetStatus("v" + (st.ActiveVersion ?? st.BaseVersion ?? _bundle.Version), Theme.Gold);
                _tileHfCount.SetStatus(st.AppliedHotfixes.Count.ToString(CultureInfo.InvariantCulture) + " applied",
                    st.AppliedHotfixes.Count > 0 ? Theme.Green : Theme.TextSecondary);
                if (st.AppliedHotfixes.Count == 0)
                {
                    _txtHotfixStack.Text = "No hotfixes applied yet (running clean Base v" + (st.BaseVersion ?? _bundle.Version) + ").\r\n" +
                        "Drop any ACR_APS_HF*.acrhf file onto this window or click 'Apply Hotfix (.acrhf)...' above.";
                }
                else
                {
                    StringBuilder sb = new StringBuilder();
                    for (int i = 0; i < st.AppliedHotfixes.Count; i++)
                    {
                        AppliedHotfixInfo h = st.AppliedHotfixes[i];
                        sb.AppendFormat(CultureInfo.InvariantCulture,
                            "#{0}  [{1}]  v{2}  ({3})\r\n    {4}\r\n",
                            h.Sequence, h.HotfixId, h.TargetVersion, h.Kind, h.Summary);
                    }
                    _txtHotfixStack.Text = sb.ToString().TrimEnd();
                }
            }
            else
            {
                _tileHfBase.SetStatus("Install Base first", Theme.Amber);
                _tileHfActive.SetStatus("--", Theme.TextMuted);
                _tileHfCount.SetStatus("0", Theme.TextMuted);
                _txtHotfixStack.Text = "Install the Base mod on the 'Install & Launch' tab first.\r\n" +
                    "Base setup caches patch tables so future .acrhf hotfixes apply cleanly in seconds.";
            }

            if (st.GameRunning)
            {
                _lblFpsBanner.Text = "ACRSP.exe is running \u2014 close the game before installing, hotfixing, or restoring.";
                _lblFpsBanner.ForeColor = Theme.Red;
                _lblSideDot.ForeColor = Theme.Red;
                _lblSideBadge.Text = "Game Running";
            }
            else if (st.AcrspSignatureValid && st.ForgeHeaderValid)
            {
                _lblSideDot.ForeColor = Theme.Green;
                _lblSideBadge.Text = st.HasModAsi ? ("v" + (st.ActiveVersion ?? _bundle.Version) + " Ready") : "ACR v1.03 Ready";
                if (st.HasModernFixes)
                {
                    _lblFpsBanner.Text = "ModernFixes.asi detected \u2014 ready for smooth 60 FPS puppeteering.";
                    _lblFpsBanner.ForeColor = Theme.Green;
                }
                else
                {
                    _lblFpsBanner.Text = "Tip: Cap ACR to 60 FPS (GPU driver or ModernFixes.asi) for best parkour physics.";
                    _lblFpsBanner.ForeColor = Theme.TextSecondary;
                }
            }
            else
            {
                _lblSideDot.ForeColor = Theme.Red;
                _lblSideBadge.Text = "Check Folder";
                _lblFpsBanner.Text = "Folder must contain Assassin's Creed Revelations v1.03 (ACRSP.exe + DataPC.forge).";
                _lblFpsBanner.ForeColor = Theme.Amber;
            }

            bool readyToInstall = st.AcrspSignatureValid && st.ForgeHeaderValid && !st.GameRunning;
            _btnInstall.Enabled = readyToInstall && !_busy;
            _btnLaunch.Enabled = st.HasAcrspExe && !_busy;
            _btnUninstall.Enabled = (st.HasModAsi || st.HasLegacyUnityAsi || st.HasVanillaBackup) && !st.GameRunning && !_busy;
            _tglPreserveIni.Enabled = st.HasModIni && !_busy;
            _btnApplyHotfix.Enabled = st.HasModAsi && st.HasBaseCache && !st.GameRunning && !_busy;
            _btnRollbackHotfix.Enabled = st.HasModAsi && st.HasBaseCache && st.AppliedHotfixes.Count > 0 && !st.GameRunning && !_busy;

            LoadSettingsIntoUi(!st.HasModIni);
        }

        private void LoadSettingsIntoUi(bool fromDefaults)
        {
            string gameDir = _txtGameDir.Text.Trim();
            string iniPath = Path.Combine(gameDir, @"scripts\" + ModInstaller.INI_FILENAME);
            string template = Directory.Exists(gameDir)
                ? HotfixEngine.GetEffectiveIniTemplate(gameDir, _bundle)
                : Encoding.UTF8.GetString(_bundle.IniBytes);
            Dictionary<string, string> vals = IniHelper.ParseFlatKeyValue(template);
            if (!fromDefaults && File.Exists(iniPath))
            {
                Dictionary<string, string> disk = IniHelper.ReadAllKeys(iniPath);
                foreach (KeyValuePair<string, string> kv in disk)
                {
                    vals[kv.Key] = kv.Value;
                }
            }

            foreach (KeyValuePair<string, Control> kv in _settingControls)
            {
                string raw;
                if (!vals.TryGetValue(kv.Key, out raw)) continue;
                ModernToggle tgl = kv.Value as ModernToggle;
                if (tgl != null)
                {
                    tgl.Checked = (raw == "1" || string.Equals(raw, "true", StringComparison.OrdinalIgnoreCase));
                    continue;
                }
                ModernStepper stp = kv.Value as ModernStepper;
                if (stp != null)
                {
                    decimal d;
                    if (decimal.TryParse(raw, NumberStyles.Float, CultureInfo.InvariantCulture, out d))
                    {
                        stp.Value = d;
                    }
                    continue;
                }
                TextBox tb = kv.Value as TextBox;
                if (tb != null)
                {
                    tb.Text = raw;
                }
            }
        }

        private void OnSaveSettingsClick(object sender, EventArgs e)
        {
            string gameDir = _txtGameDir.Text.Trim();
            if (string.IsNullOrEmpty(gameDir) || !Directory.Exists(gameDir))
            {
                MessageBox.Show("Select a valid ACR game folder first.", "Player Settings", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }
            if (!EnsureWritableOrOfferElevation(gameDir)) return;

            try
            {
                string scriptsDir = Path.Combine(gameDir, "scripts");
                Directory.CreateDirectory(scriptsDir);
                string iniPath = Path.Combine(scriptsDir, ModInstaller.INI_FILENAME);

                Dictionary<string, string> values = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
                foreach (KeyValuePair<string, Control> kv in _settingControls)
                {
                    ModernToggle tgl = kv.Value as ModernToggle;
                    if (tgl != null)
                    {
                        values[kv.Key] = tgl.Checked ? "1" : "0";
                        continue;
                    }
                    ModernStepper stp = kv.Value as ModernStepper;
                    if (stp != null)
                    {
                        values[kv.Key] = stp.DecimalPlaces > 0
                            ? stp.Value.ToString("F" + stp.DecimalPlaces, CultureInfo.InvariantCulture)
                            : ((int)stp.Value).ToString(CultureInfo.InvariantCulture);
                        continue;
                    }
                    TextBox tb = kv.Value as TextBox;
                    if (tb != null)
                    {
                        values[kv.Key] = tb.Text.Trim();
                    }
                }

                string template = HotfixEngine.GetEffectiveIniTemplate(gameDir, _bundle);
                string outText = IniHelper.ApplyValuesToTemplate(template, values);
                IniHelper.WriteCrlfUtf8(iniPath, outText);
                _lblSettingsStatus.Text = "Saved! Press F10 in-game to reload immediately.";
                _lblSettingsStatus.ForeColor = Theme.Green;
                AppendLog("Saved Player Settings to " + iniPath);
            }
            catch (Exception ex)
            {
                MessageBox.Show("Could not save " + ModInstaller.INI_FILENAME + ":\n\n" + ex.Message,
                    "Save Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
        }

        private bool EnsureWritableOrOfferElevation(string gameDir)
        {
            if (ModInstaller.CanWriteToDirectory(gameDir)) return true;

            DialogResult dr = MessageBox.Show(
                "Windows requires Administrator permission to modify files inside:\n" + gameDir +
                "\n\nRelaunch the AC: Advanced Puppeteering System Launcher as Administrator?",
                "Administrator Permission Needed",
                MessageBoxButtons.YesNo, MessageBoxIcon.Question);
            if (dr == DialogResult.Yes)
            {
                try
                {
                    ProcessStartInfo psi = new ProcessStartInfo();
                    psi.FileName = Assembly.GetExecutingAssembly().Location;
                    psi.Arguments = "--game-dir \"" + gameDir + "\"";
                    psi.UseShellExecute = true;
                    psi.Verb = "runas";
                    Process.Start(psi);
                    Application.Exit();
                }
                catch (Exception ex)
                {
                    MessageBox.Show("Elevation cancelled or failed: " + ex.Message, "Permission", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                }
            }
            return false;
        }

        private void OnInstallClick(object sender, EventArgs e)
        {
            string gameDir = _txtGameDir.Text.Trim();
            if (!EnsureWritableOrOfferElevation(gameDir)) return;

            bool installCam = _tglCameraPack.Checked;
            bool preserveIni = _tglPreserveIni.Checked && _tglPreserveIni.Enabled;

            SetBusy(true);
            SetProgressAll(0, "Starting Base Install...");
            AppendLog("=== Starting Base Install (CameraPack=" + (installCam ? "ON" : "OFF") + ") ===");

            ThreadPool.QueueUserWorkItem(delegate
            {
                string err = null;
                try
                {
                    ModInstaller.Install(_bundle, gameDir, installCam, preserveIni, delegate(int pct, string msg)
                    {
                        BeginInvoke(new Action(delegate
                        {
                            SetProgressAll(pct, msg);
                            if (!msg.EndsWith("MB)...", StringComparison.Ordinal))
                                AppendLog(msg);
                        }));
                    });
                }
                catch (Exception ex)
                {
                    err = ex.Message;
                }

                BeginInvoke(new Action(delegate
                {
                    SetBusy(false);
                    RefreshStatusAndSettings();
                    if (err != null)
                    {
                        AppendLog("[ERROR] " + err);
                        SetProgressAll(0, "Install failed.");
                        MessageBox.Show("Installation failed:\n\n" + err, "Install Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
                    }
                    else
                    {
                        MessageBox.Show(
                            _bundle.ModName + " v" + _bundle.Version + " [" + _bundle.BuildTag + "] installed successfully!\n\n" +
                            "\u2022 Vanilla DataPC.forge safely backed up\n" +
                            "\u2022 All 12 Phase-2 animation & locomotion packages patched\n" +
                            (installCam ? "\u2022 Camera 9403 Overhaul Pack installed\n" : "\u2022 Vanilla cameras preserved\n") +
                            "\u2022 ACR_APS.asi, player settings & .acrhf hotfix cache ready\n\n" +
                            "Click 'Launch ACR' whenever you're ready to play!",
                            "Install Complete", MessageBoxButtons.OK, MessageBoxIcon.Information);
                    }
                }));
            });
        }

        private void OnBrowseHotfixClick(object sender, EventArgs e)
        {
            using (OpenFileDialog dlg = new OpenFileDialog())
            {
                dlg.Title = "Select AC: Advanced Puppeteering System Hotfix (.acrhf)";
                dlg.Filter = "ACR APS Hotfix (*.acrhf)|*.acrhf|All Files (*.*)|*.*";
                if (dlg.ShowDialog(this) == DialogResult.OK)
                {
                    PromptAndApplyHotfix(dlg.FileName);
                }
            }
        }

        private void PromptAndApplyHotfix(string acrhfPath)
        {
            string gameDir = _txtGameDir.Text.Trim();
            GameInspectResult st = AcrDetector.Inspect(gameDir);
            if (!st.HasModAsi || !st.HasBaseCache)
            {
                MessageBox.Show(
                    "Please install the Base mod on the 'Install & Launch' tab first before applying a hotfix.",
                    "Base Install Required", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }
            if (st.GameRunning)
            {
                MessageBox.Show("Close Assassin's Creed Revelations before applying a hotfix.", "Game Running", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }

            HotfixPackage preview;
            try
            {
                preview = HotfixPackage.LoadAndVerify(acrhfPath);
            }
            catch (Exception ex)
            {
                MessageBox.Show("Invalid or corrupt .acrhf hotfix package:\n\n" + ex.Message,
                    "Hotfix Verification Failed", MessageBoxButtons.OK, MessageBoxIcon.Error);
                return;
            }

            DialogResult dr = MessageBox.Show(
                string.Format(CultureInfo.InvariantCulture,
                    "Apply Hotfix {0} (v{1})?\n\nType: {2}\nSummary: {3}\n\n{4}",
                    preview.HotfixId, preview.TargetVersion, preview.Kind, preview.Summary,
                    preview.HasForgeDelta
                        ? "This hotfix includes Forge animation updates and will cleanly rebuild DataPC.forge from your vanilla backup."
                        : "ASI-only hotfix: applies in <1 second without touching DataPC.forge."),
                "Confirm Apply Hotfix",
                MessageBoxButtons.YesNo, MessageBoxIcon.Question);
            if (dr != DialogResult.Yes) return;
            if (!EnsureWritableOrOfferElevation(gameDir)) return;

            SetBusy(true);
            SetProgressAll(0, "Applying hotfix " + preview.HotfixId + "...");
            AppendLog("=== Applying Hotfix " + preview.HotfixId + " (" + preview.Kind + ") ===");

            ThreadPool.QueueUserWorkItem(delegate
            {
                string err = null;
                HotfixApplyResult res = null;
                try
                {
                    res = HotfixEngine.ApplyHotfix(gameDir, acrhfPath, delegate(int pct, string msg)
                    {
                        BeginInvoke(new Action(delegate
                        {
                            SetProgressAll(pct, msg);
                            if (!msg.EndsWith("MB)...", StringComparison.Ordinal))
                                AppendLog(msg);
                        }));
                    });
                }
                catch (Exception ex)
                {
                    err = ex.Message;
                }

                BeginInvoke(new Action(delegate
                {
                    SetBusy(false);
                    RefreshStatusAndSettings();
                    if (err != null)
                    {
                        AppendLog("[ERROR] Hotfix failed: " + err);
                        SetProgressAll(0, "Hotfix failed.");
                        MessageBox.Show("Hotfix failed:\n\n" + err, "Hotfix Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
                    }
                    else
                    {
                        MessageBox.Show(
                            string.Format(CultureInfo.InvariantCulture,
                                "Hotfix {0} applied cleanly!\n\nActive version: v{1}\nDataPC.forge rebuilt: {2}",
                                res.HotfixId, res.ActiveVersion, res.ForgeRebuilt ? "Yes (clean from vanilla backup)" : "No (instant ASI patch)"),
                            "Hotfix Applied", MessageBoxButtons.OK, MessageBoxIcon.Information);
                    }
                }));
            });
        }

        private void OnRollbackHotfixClick(object sender, EventArgs e)
        {
            string gameDir = _txtGameDir.Text.Trim();
            GameInspectResult st = AcrDetector.Inspect(gameDir);
            if (st.AppliedHotfixes.Count == 0) return;

            AppliedHotfixInfo top = st.AppliedHotfixes[st.AppliedHotfixes.Count - 1];
            DialogResult dr = MessageBox.Show(
                string.Format(CultureInfo.InvariantCulture,
                    "Rollback the most recent hotfix ({0} — v{1})?\n\n{2}",
                    top.HotfixId, top.TargetVersion,
                    top.HasForgeDelta
                        ? "DataPC.forge will be cleanly rebuilt to the previous state."
                        : "ASI-only rollback: completes in <1 second without touching DataPC.forge."),
                "Confirm Hotfix Rollback",
                MessageBoxButtons.YesNo, MessageBoxIcon.Question);
            if (dr != DialogResult.Yes) return;
            if (!EnsureWritableOrOfferElevation(gameDir)) return;

            SetBusy(true);
            SetProgressAll(0, "Rolling back " + top.HotfixId + "...");
            AppendLog("=== Rolling Back Hotfix " + top.HotfixId + " ===");

            ThreadPool.QueueUserWorkItem(delegate
            {
                string err = null;
                HotfixRollbackResult res = null;
                try
                {
                    res = HotfixEngine.RollbackLastHotfix(gameDir, delegate(int pct, string msg)
                    {
                        BeginInvoke(new Action(delegate
                        {
                            SetProgressAll(pct, msg);
                            if (!msg.EndsWith("MB)...", StringComparison.Ordinal))
                                AppendLog(msg);
                        }));
                    });
                }
                catch (Exception ex)
                {
                    err = ex.Message;
                }

                BeginInvoke(new Action(delegate
                {
                    SetBusy(false);
                    RefreshStatusAndSettings();
                    if (err != null)
                    {
                        AppendLog("[ERROR] Rollback failed: " + err);
                        SetProgressAll(0, "Rollback failed.");
                        MessageBox.Show("Rollback failed:\n\n" + err, "Rollback Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
                    }
                    else
                    {
                        MessageBox.Show(
                            string.Format(CultureInfo.InvariantCulture,
                                "Rolled back {0} cleanly!\nActive version is now v{1}.",
                                res.PoppedHotfixId, res.ActiveVersion),
                            "Rollback Complete", MessageBoxButtons.OK, MessageBoxIcon.Information);
                    }
                }));
            });
        }

        private void OnUninstallClick(object sender, EventArgs e)
        {
            string gameDir = _txtGameDir.Text.Trim();
            DialogResult dr = MessageBox.Show(
                "Restore Assassin's Creed Revelations to 100% vanilla?\n\n" +
                "This restores DataPC.forge from DataPC.forge.parkour_backup and removes ACR_APS mod files and hotfix cache.",
                "Confirm Restore Vanilla",
                MessageBoxButtons.YesNo, MessageBoxIcon.Question);
            if (dr != DialogResult.Yes) return;
            if (!EnsureWritableOrOfferElevation(gameDir)) return;

            SetBusy(true);
            SetProgressAll(0, "Starting Vanilla Restore...");
            AppendLog("=== Starting Uninstall & Vanilla Restore ===");

            ThreadPool.QueueUserWorkItem(delegate
            {
                string err = null;
                try
                {
                    ModInstaller.Uninstall(gameDir, delegate(int pct, string msg)
                    {
                        BeginInvoke(new Action(delegate
                        {
                            SetProgressAll(pct, msg);
                            if (!msg.EndsWith("MB)...", StringComparison.Ordinal))
                                AppendLog(msg);
                        }));
                    });
                }
                catch (Exception ex)
                {
                    err = ex.Message;
                }

                BeginInvoke(new Action(delegate
                {
                    SetBusy(false);
                    RefreshStatusAndSettings();
                    if (err != null)
                    {
                        AppendLog("[ERROR] " + err);
                        SetProgressAll(0, "Restore failed.");
                        MessageBox.Show("Uninstall failed:\n\n" + err, "Restore Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
                    }
                    else
                    {
                        MessageBox.Show("Assassin's Creed Revelations has been cleanly restored to vanilla!",
                            "Restore Complete", MessageBoxButtons.OK, MessageBoxIcon.Information);
                    }
                }));
            });
        }

        private void OnLaunchClick(object sender, EventArgs e)
        {
            string gameDir = _txtGameDir.Text.Trim();
            GameInspectResult st = AcrDetector.Inspect(gameDir);
            if (!st.HasAcrspExe)
            {
                MessageBox.Show("ACRSP.exe not found in selected folder.", "Launch ACR", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }
            try
            {
                if (st.IsSteamInstall)
                {
                    AppendLog("Launching Assassin's Creed Revelations via Steam (AppID 201870)...");
                    Process.Start(new ProcessStartInfo("steam://rungameid/201870") { UseShellExecute = true });
                }
                else
                {
                    string exe = Path.Combine(gameDir, "ACRSP.exe");
                    AppendLog("Launching " + exe + "...");
                    Process.Start(new ProcessStartInfo(exe) { WorkingDirectory = gameDir, UseShellExecute = true });
                }
            }
            catch (Exception ex)
            {
                MessageBox.Show("Could not launch ACR:\n\n" + ex.Message, "Launch Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
        }
    }
}
