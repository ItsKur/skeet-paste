using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Text.RegularExpressions;
using Microsoft.Win32;

namespace LegacyLauncher
{
    internal static class GameLocator
    {
        internal static IEnumerable<string> SteamLibraries(string steamRoot)
        {
            var roots = new List<string>();
            if (String.IsNullOrWhiteSpace(steamRoot)) return roots;
            roots.Add(steamRoot);
            string folders = Path.Combine(steamRoot, "steamapps", "libraryfolders.vdf");
            if (!File.Exists(folders)) return roots;
            string text;
            try { text = File.ReadAllText(folders); }
            catch (IOException) { return roots; }
            catch (UnauthorizedAccessException) { return roots; }
            foreach (Match match in Regex.Matches(text, "\"path\"\\s*\"([^\"]+)\""))
                roots.Add(match.Groups[1].Value.Replace("\\\\", "\\"));
            return roots;
        }

        internal static IEnumerable<string> DefaultRoots()
        {
            var roots = new List<string> { AppDomain.CurrentDomain.BaseDirectory };
            string steam = "";
            using (var key = Registry.CurrentUser.OpenSubKey(@"Software\Valve\Steam"))
                if (key != null) steam = key.GetValue("SteamPath") as string;
            if (String.IsNullOrWhiteSpace(steam))
                steam = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86), "Steam");
            roots.AddRange(SteamLibraries(steam));
            return roots;
        }

        internal static ProcessStartInfo SteamLaunchInfo(string gamePath, bool insecure = false)
        {
            var gameFolder = new DirectoryInfo(Path.GetDirectoryName(gamePath));
            while (gameFolder.Parent != null && !String.Equals(gameFolder.Parent.Name, "common", StringComparison.OrdinalIgnoreCase))
                gameFolder = gameFolder.Parent;
            if (gameFolder.Parent == null || gameFolder.Parent.Parent == null) return null;
            var steamapps = gameFolder.Parent.Parent;
            if (!String.Equals(steamapps.Name, "steamapps", StringComparison.OrdinalIgnoreCase)) return null;
            string steamExe = Path.Combine(steamapps.Parent.FullName, "steam.exe");
            if (!File.Exists(steamExe)) {
                foreach (string root in DefaultRoots()) {
                    string candidate = Path.Combine(root, "steam.exe");
                    if (File.Exists(candidate)) { steamExe = candidate; break; }
                }
            }
            if (!File.Exists(steamExe)) return null;
            foreach (string manifest in Directory.GetFiles(steamapps.FullName, "appmanifest_*.acf")) {
                string text;
                try { text = File.ReadAllText(manifest); }
                catch (IOException) { continue; }
                catch (UnauthorizedAccessException) { continue; }
                var directory = Regex.Match(text, "\"installdir\"\\s*\"([^\"]+)\"");
                var app = Regex.Match(text, "\"appid\"\\s*\"([0-9]+)\"");
                if (!directory.Success || !app.Success || app.Groups[1].Value == "730") continue;
                if (!String.Equals(directory.Groups[1].Value, gameFolder.Name, StringComparison.OrdinalIgnoreCase)) continue;
                return new ProcessStartInfo(steamExe, "-applaunch " + app.Groups[1].Value + (insecure ? " -insecure" : "")) {
                    WorkingDirectory = Path.GetDirectoryName(steamExe), UseShellExecute = false
                };
            }
            return null;
        }

        internal static string Find(IEnumerable<string> roots)
        {
            foreach (string root in roots)
            {
                string adjacent = Path.Combine(root, "csgo.exe");
                if (File.Exists(adjacent)) return Path.GetFullPath(adjacent);
                string common = Path.Combine(root, "steamapps", "common");
                if (!Directory.Exists(common)) continue;
                string[] games;
                try { games = Directory.GetDirectories(common); }
                catch (IOException) { continue; }
                catch (UnauthorizedAccessException) { continue; }
                Array.Sort(games, StringComparer.OrdinalIgnoreCase);
                foreach (string folder in games)
                {
                    foreach (string relative in new [] { "csgo.exe", Path.Combine("csgo_legacy", "csgo.exe") })
                    {
                        string candidate = Path.Combine(folder, relative);
                        if (File.Exists(candidate)) return Path.GetFullPath(candidate);
                    }
                }
            }
            return "";
        }
    }
}
