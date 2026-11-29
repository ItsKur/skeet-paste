using System;
using System.Diagnostics;
using System.IO;
using LegacyLauncher;

internal static class Tests
{
    static int checks;
    static void Assert(bool value, string name) { if (!value) throw new Exception(name); checks++; Console.WriteLine("PASS " + name); }
    static void Reject(Action action, string name) { bool rejected = false; try { action(); } catch (Exception) { rejected = true; } Assert(rejected, name); }
    // Opens the form, optionally presses Load once it is shown, and reports whether the game fixture ran.
    static bool RunForm(string config, string result, bool pressLoad)
    {
        if (File.Exists(result)) File.Delete(result);
        using (var form = new LauncherForm(config))
        using (var timer = new System.Windows.Forms.Timer { Interval = 100 }) {
            int ticks = 0;
            timer.Tick += delegate {
                ticks++;
                if (pressLoad && ticks == 5)
                    foreach (System.Windows.Forms.Control c in form.Controls)
                        if (c.Text == "Load") ((System.Windows.Forms.Button)c).PerformClick();
                if (File.Exists(result) || ticks >= (pressLoad ? 100 : 15)) { timer.Stop(); form.Close(); }
            };
            timer.Start();
            System.Windows.Forms.Application.Run(form);
        }
        return File.Exists(result);
    }
    [STAThread]
    public static int Main(string[] args)
    {
        string root = args[0];
        string fixture = Path.Combine(root, "csgo.exe");
        string config = Path.Combine(root, "settings", "game-path.txt");
        Assert(LaunchCore.ReadPath(config) == "", "first run has no saved game");
        Reject(delegate { LaunchCore.Validate(""); }, "empty path rejected");
        Reject(delegate { LaunchCore.Validate(Path.Combine(root, "cs2.exe")); }, "CS2 rejected");
        Reject(delegate { LaunchCore.Validate(Path.Combine(root, "missing", "csgo.exe")); }, "missing legacy executable rejected");
        LaunchCore.SavePath(config, fixture);
        Assert(LaunchCore.ReadPath(config) == Path.GetFullPath(fixture), "selected legacy path persists");
        using (Process process = LaunchCore.Start(LaunchCore.ReadPath(config))) {
            Assert(process.WaitForExit(10000), "real launch subprocess completes");
            Assert(process.ExitCode == 0, "real launch subprocess succeeds");
        }
        string[] lines = File.ReadAllLines(Path.Combine(root, "fixture-result.txt"));
        Assert(lines[0] == Path.GetFullPath(root), "game working directory is executable directory");
        Assert(lines[1] == "0", "no unexpected launch arguments");
        Reject(delegate { LaunchCore.SavePath(config, Path.Combine(root, "cs2.exe")); }, "cannot replace saved path with CS2");
        Assert(LaunchCore.ReadPath(config) == Path.GetFullPath(fixture), "invalid save preserves previous game");
        string result = Path.Combine(root, "fixture-result.txt");
        File.Delete(result);
        System.Windows.Forms.Application.EnableVisualStyles();
        using (var form = new LauncherForm(config))
        using (var timer = new System.Windows.Forms.Timer { Interval = 800 }) {
            timer.Tick += delegate {
                timer.Stop();
                using (var image = new System.Drawing.Bitmap(form.Width, form.Height)) {
                    form.DrawToBitmap(image, new System.Drawing.Rectangle(0, 0, form.Width, form.Height));
                    Assert(image.GetPixel(40, 80).ToArgb() == System.Drawing.Color.FromArgb(35, 35, 35).ToArgb(), "game panel paints without GDI errors");
                    Assert(image.GetPixel(40, 300).ToArgb() == System.Drawing.Color.FromArgb(35, 35, 35).ToArgb(), "status panel paints without GDI errors");
                    image.Save(Path.Combine(root, "launcher-preview.png"), System.Drawing.Imaging.ImageFormat.Png);
                }
                form.Close();
            };
            timer.Start();
            System.Windows.Forms.Application.Run(form);
        }
        Assert(!File.Exists(result), "opening GUI does not launch game");
        Assert(!RunForm(config, result, false), "saved path does not launch until Load is pressed");
        Assert(RunForm(config, result, true), "pressing Load launches saved legacy game");
        File.Delete(result);
        string firstRunConfig = Path.Combine(root, "first-run", "game-path.txt");
        Assert(!RunForm(firstRunConfig, result, false), "first run does not launch until Load is pressed");
        Assert(RunForm(firstRunConfig, result, true), "first run discovers legacy game and Load starts it");
        string fakeSteam = Path.Combine(root, "steam-primary");
        string otherLibrary = Path.Combine(root, "other-library");
        string legacyFolder = Path.Combine(otherLibrary, "steamapps", "common", "csgo legacy");
        Directory.CreateDirectory(legacyFolder);
        File.Copy(fixture, Path.Combine(legacyFolder, "cs2.exe"));
        Assert(GameLocator.Find(new [] { otherLibrary }) == "", "Steam discovery never substitutes CS2");
        string legacyFixture = Path.Combine(legacyFolder, "csgo.exe");
        File.Copy(fixture, legacyFixture);
        Directory.CreateDirectory(Path.Combine(fakeSteam, "steamapps"));
        File.WriteAllText(Path.Combine(fakeSteam, "steamapps", "libraryfolders.vdf"),
            "\"libraryfolders\" { \"1\" { \"path\" \"" + otherLibrary.Replace("\\", "\\\\") + "\" } }");
        Assert(GameLocator.Find(GameLocator.SteamLibraries(fakeSteam)) == legacyFixture,
            "discovers legacy CS:GO in a secondary Steam library with spaces");
        Directory.CreateDirectory(Path.GetDirectoryName(firstRunConfig));
        File.WriteAllText(firstRunConfig, Path.Combine(root, "removed-game", "csgo.exe"));
        File.Delete(result);
        Assert(!RunForm(firstRunConfig, result, false), "stale path does not launch until Load is pressed");
        Assert(RunForm(firstRunConfig, result, true), "stale saved path is rediscovered and Load starts it");
        File.Copy(fixture, Path.Combine(otherLibrary, "steam.exe"));
        string manifest = Path.Combine(otherLibrary, "steamapps", "appmanifest_4465480.acf");
        File.WriteAllText(manifest, "\"AppState\" { \"appid\" \"4465480\" \"installdir\" \"csgo legacy\" }");
        using (var process = LaunchCore.Start(legacyFixture)) {
            Assert(process.WaitForExit(10000), "Steam launch request completes");
        }
        string steamResult = Path.Combine(otherLibrary, "fixture-result.txt");
        Assert(File.Exists(steamResult), "Steam-managed legacy game starts through its matching Steam app");
        Assert(GameLocator.SteamLaunchInfo(legacyFixture).Arguments == "-applaunch 4465480", "launch uses manifest app ID rather than CS2 app ID");
        Assert(File.ReadAllLines(steamResult)[1] == "2", "Steam receives the app launch switch and ID");
        File.WriteAllText(manifest, "\"AppState\" { \"appid\" \"730\" \"installdir\" \"csgo legacy\" }");
        Assert(GameLocator.SteamLaunchInfo(legacyFixture) == null, "does not route legacy launch to CS2 app 730");
        Console.WriteLine("ALL " + checks + " CHECKS PASSED");
        return 0;
    }
}
