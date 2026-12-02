using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Management;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

namespace LegacyLauncher
{
    internal sealed class InjectionSettings
    {
        internal readonly string Dll;
        internal readonly string Script;
        internal readonly string Python;
        internal InjectionSettings(string dll, string script, string python)
        {
            Dll = Path.GetFullPath(dll);
            Script = Path.GetFullPath(script);
            Python = Path.GetFullPath(python);
        }
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
        static extern uint GetPrivateProfileString(string section, string key, string fallback, StringBuilder result, uint size, string file);
        static string Setting(string directory, string name, string fallback)
        {
            var value = new StringBuilder(32768);
            GetPrivateProfileString("loader", name, fallback, value, (uint)value.Capacity, Path.Combine(directory, "loader.ini"));
            return Path.GetFullPath(Path.Combine(directory, value.ToString()));
        }
        internal static InjectionSettings Load(string directory)
        {
            string project = Setting(directory, "project", Path.Combine("..", "Skeet-hook-source"));
            string sourceDll = Path.Combine(project, "build", "native-core-x86", "bin", "skeet_client.dll");
            string sourceScript = Path.Combine(project, "tools", "load_source_dll.py");
            return new InjectionSettings(
                Setting(directory, "dll", File.Exists(sourceDll) ? sourceDll : "skeet_client.dll"),
                Setting(directory, "script", File.Exists(sourceScript) ? sourceScript : Path.Combine("loader-support", "load_source_dll.py")),
                Setting(directory, "python", Path.Combine(".loader-runtime", "Scripts", "python.exe")));
        }
        internal void Validate()
        {
            if (!File.Exists(Dll)) throw new FileNotFoundException("Your built skeet_client.dll was not found.", Dll);
            if (!String.Equals(Path.GetFileName(Dll), "skeet_client.dll", StringComparison.OrdinalIgnoreCase)) throw new InvalidOperationException("Select the project's skeet_client.dll.");
            if (!File.Exists(Script)) throw new FileNotFoundException("The project's injector script was not found.", Script);
            if (!File.Exists(Python)) throw new FileNotFoundException("Loader runtime is missing. Run build.ps1 -SetupRuntime.", Python);
        }
    }

    internal static class GameModules
    {
        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        struct ModuleEntry
        {
            internal uint Size, ModuleId, ProcessId, GlobalUsage, ProcessUsage;
            internal IntPtr Base;
            internal uint ImageSize;
            internal IntPtr Module;
            [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 256)] internal string Name;
            [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 260)] internal string Path;
        }
        [DllImport("kernel32.dll", SetLastError = true)] static extern IntPtr CreateToolhelp32Snapshot(uint flags, uint pid);
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern bool Module32FirstW(IntPtr handle, ref ModuleEntry entry);
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern bool Module32NextW(IntPtr handle, ref ModuleEntry entry);
        [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr handle);
        internal static Dictionary<string, string> Read(int pid)
        {
            IntPtr handle = new IntPtr(-1);
            for (int attempt = 0; attempt < 8; attempt++) {
                handle = CreateToolhelp32Snapshot(0x18, (uint)pid);
                if (handle != new IntPtr(-1)) break;
                int error = Marshal.GetLastWin32Error();
                if (error != 24) throw new Win32Exception(error, "Cannot inspect game modules");
                Thread.Sleep(50);
            }
            if (handle == new IntPtr(-1)) throw new Win32Exception(Marshal.GetLastWin32Error(), "Game module list remained unavailable");
            try {
                var entry = new ModuleEntry { Size = (uint)Marshal.SizeOf(typeof(ModuleEntry)) };
                var result = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
                if (!Module32FirstW(handle, ref entry)) throw new Win32Exception(Marshal.GetLastWin32Error(), "Cannot read game module list");
                do { result[entry.Name] = entry.Path; } while (Module32NextW(handle, ref entry));
                int error = Marshal.GetLastWin32Error();
                if (error != 18) throw new Win32Exception(error, "Game module list was incomplete");
                return result;
            } finally { CloseHandle(handle); }
        }
    }

    internal static class InjectionFlow
    {
        internal static Process FindGame(string path)
        {
            foreach (Process process in Process.GetProcessesByName("csgo")) {
                try {
                    if (!process.HasExited) {
                        ProcessModule module = process.MainModule;
                        if (module != null && String.Equals(module.FileName, path, StringComparison.OrdinalIgnoreCase)) return process;
                    }
                } catch (Win32Exception) { }
                catch (InvalidOperationException) { }
                process.Dispose();
            }
            return null;
        }
        internal static bool HasInsecureFlag(int pid)
        {
            using (var searcher = new ManagementObjectSearcher("SELECT CommandLine FROM Win32_Process WHERE ProcessId=" + pid))
            using (var results = searcher.Get()) {
                foreach (ManagementObject item in results) {
                    using (item) {
                        string command = item["CommandLine"] as string;
                        if (command == null) return false;
                        foreach (string token in command.Split(new [] { ' ', '\t' }, StringSplitOptions.RemoveEmptyEntries))
                            if (String.Equals(token.Trim('"'), "-insecure", StringComparison.OrdinalIgnoreCase)) return true;
                    }
                }
            }
            return false;
        }
        static Process WaitForGame(string game, Action<string> report, CancellationToken cancel)
        {
            var clock = Stopwatch.StartNew();
            string[] required = { "client.dll", "engine.dll", "serverbrowser.dll", "gameoverlayrenderer.dll" };
            string last = "";
            while (clock.ElapsedMilliseconds < 180000) {
                cancel.ThrowIfCancellationRequested();
                Process process = FindGame(game);
                if (process != null) {
                    bool ready = false;
                    bool transferred = false;
                    try {
                        if (process.MainWindowTitle == "Launcher Error") throw new InvalidOperationException("CS:GO opened a launcher error; injection was not attempted.");
                        var modules = GameModules.Read(process.Id);
                        string missing = "";
                        foreach (string name in required) if (!modules.ContainsKey(name)) { missing = name; break; }
                        ready = missing.Length == 0;
                        string message = ready ? "Game modules ready; allowing startup to settle" : "Waiting for " + missing;
                        if (message != last) { report(message); last = message; }
                        if (ready) {
                            for (int i = 0; i < 50; i++) { cancel.ThrowIfCancellationRequested(); Thread.Sleep(100); }
                            if (process.HasExited) throw new InvalidOperationException("CS:GO exited during startup.");
                            transferred = true;
                            return process;
                        }
                    } catch (Win32Exception) { }
                    finally { if (!transferred) process.Dispose(); }
                }
                if (cancel.WaitHandle.WaitOne(250)) cancel.ThrowIfCancellationRequested();
            }
            throw new TimeoutException("CS:GO did not become ready within 3 minutes; no injection was attempted.");
        }
        static string Quote(string value)
        {
            if (value.IndexOf('"') >= 0) throw new ArgumentException("A loader path cannot contain a quote.");
            return "\"" + value + "\"";
        }
        internal static void Run(string game, InjectionSettings settings, Action<string> report, CancellationToken cancel)
        {
            settings.Validate();
            report("Waiting for legacy CS:GO to finish loading...");
            using (Process process = WaitForGame(game, report, cancel)) {
                if (!HasInsecureFlag(process.Id)) throw new InvalidOperationException("CS:GO is running without -insecure. Close it and press Load to restart in insecure mode.");
                cancel.ThrowIfCancellationRequested();
                report("Injecting your skeet_client.dll (PID " + process.Id + ")...");
                var info = new ProcessStartInfo(settings.Python,
                    Quote(settings.Script) + " --pid " + process.Id + " --dll " + Quote(settings.Dll) + " --reuse") {
                    WorkingDirectory = Path.GetDirectoryName(settings.Script), UseShellExecute = false,
                    CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true
                };
                using (Process loader = Process.Start(info)) {
                    // Drain both streams concurrently; do not kill an in-progress LoadLibrary call.
                    var stdout = loader.StandardOutput.ReadToEndAsync();
                    var stderr = loader.StandardError.ReadToEndAsync();
                    if (!loader.WaitForExit(90000)) throw new TimeoutException("Injector is still running. Outcome unknown; do not retry until its result is known.");
                    string output = stdout.GetAwaiter().GetResult();
                    string error = stderr.GetAwaiter().GetResult();
                    foreach (string line in output.Split(new [] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries)) report(line);
                    if (loader.ExitCode != 0) throw new InvalidOperationException("Injector exit " + loader.ExitCode + ": " + (String.IsNullOrWhiteSpace(error) ? output.Trim() : error.Trim()));
                    string loaded;
                    if (!GameModules.Read(process.Id).TryGetValue("skeet_client.dll", out loaded) ||
                        !String.Equals(Path.GetFullPath(loaded), settings.Dll, StringComparison.OrdinalIgnoreCase))
                        throw new InvalidOperationException("Injector returned success, but the exact project DLL could not be confirmed in CS:GO.");
                    report("Verified: your DLL is loaded and initialized");
                }
            }
        }
    }
}
