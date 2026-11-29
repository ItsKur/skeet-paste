using System;
using System.Diagnostics;
using System.IO;
using System.Windows.Forms;

namespace LegacyLauncher
{
    internal static class LaunchCore
    {
        internal static string Validate(string path)
        {
            if (String.IsNullOrWhiteSpace(path)) throw new InvalidOperationException("Select your legacy csgo.exe first.");
            string full = Path.GetFullPath(path);
            if (!String.Equals(Path.GetFileName(full), "csgo.exe", StringComparison.OrdinalIgnoreCase))
                throw new InvalidOperationException("Select legacy csgo.exe, not cs2.exe or Steam.");
            if (!File.Exists(full)) throw new FileNotFoundException("The selected csgo.exe no longer exists.", full);
            return full;
        }
        internal static Process Start(string path, bool insecure = false)
        {
            string full = Validate(path);
            ProcessStartInfo steam = GameLocator.SteamLaunchInfo(full, insecure);
            return Process.Start(steam ?? new ProcessStartInfo(full, insecure ? "-insecure" : "") {
                WorkingDirectory = Path.GetDirectoryName(full),
                UseShellExecute = false
            });
        }
        internal static string ReadPath(string file)
        {
            return File.Exists(file) ? File.ReadAllText(file).Trim() : "";
        }
        internal static void SavePath(string file, string path)
        {
            string full = Validate(path);
            Directory.CreateDirectory(Path.GetDirectoryName(file));
            File.WriteAllText(file, full);
        }
    }

    internal static class Program
    {
        [STAThread]
        static void Main(string[] args)
        {
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            string config = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "LegacyCSGOLauncher", "game-path.txt");
            Application.Run(new LauncherForm(config));
        }
    }
}
