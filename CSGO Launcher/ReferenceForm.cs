using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace LegacyLauncher
{
    internal sealed class ReferenceButton : Button
    {
        bool hover;
        bool down;
        internal ReferenceButton(string text, Rectangle bounds)
        {
            Text = text;
            Bounds = bounds;
            FlatStyle = FlatStyle.Flat;
            Font = new Font("Verdana", 9, FontStyle.Regular, GraphicsUnit.Pixel);
            ForeColor = Color.FromArgb(205, 205, 205);
            Cursor = Cursors.Hand;
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true);
        }
        protected override void OnMouseEnter(EventArgs e) { hover = true; Invalidate(); base.OnMouseEnter(e); }
        protected override void OnMouseLeave(EventArgs e) { hover = false; down = false; Invalidate(); base.OnMouseLeave(e); }
        protected override void OnMouseDown(MouseEventArgs e) { down = true; Invalidate(); base.OnMouseDown(e); }
        protected override void OnMouseUp(MouseEventArgs e) { down = false; Invalidate(); base.OnMouseUp(e); }
        protected override void OnPaint(PaintEventArgs e)
        {
            var r = new Rectangle(0, 0, Width - 1, Height - 1);
            int shade = down ? 24 : hover ? 43 : 35;
            using (var brush = new LinearGradientBrush(r, Color.FromArgb(shade, shade, shade), Color.FromArgb(25, 25, 25), 90F)) e.Graphics.FillRectangle(brush, r);
            using (var pen = new Pen(Color.Black)) e.Graphics.DrawRectangle(pen, r);
            using (var pen = new Pen(Color.FromArgb(48, 48, 48))) e.Graphics.DrawRectangle(pen, 1, 1, Width - 3, Height - 3);
            TextRenderer.DrawText(e.Graphics, Text, Font, new Rectangle(0, 0, Width, Height), Enabled ? ForeColor : Color.Gray,
                TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.SingleLine | TextFormatFlags.NoPadding);
            if (Focused && ShowFocusCues) ControlPaint.DrawFocusRectangle(e.Graphics, new Rectangle(4, 4, Width - 8, Height - 8), ForeColor, Color.FromArgb(30, 30, 30));
        }
    }

    internal sealed class LauncherForm : Form
    {
        readonly string config;
        readonly ReferenceButton load;
        readonly List<string> messages = new List<string>();
        readonly Font small = new Font("Verdana", 9, FontStyle.Bold, GraphicsUnit.Pixel);
        readonly Font logFont = new Font("Verdana", 9, FontStyle.Bold, GraphicsUnit.Pixel);
        readonly Font heading = new Font("Verdana", 9, FontStyle.Bold, GraphicsUnit.Pixel);
        readonly Image gameIcon;
        readonly Image tile;
        readonly ToolTip tip = new ToolTip();
        readonly Rectangle gameRow = new Rectangle(22, 23, 269, 40);
        string game = "";
        string notice = "Click the game entry to select csgo.exe";
        bool starting;
        bool closeRequested;
        CancellationTokenSource operation;
        int scroll;
        static readonly Color Accent = Color.FromArgb(153, 204, 0);

        [DllImport("user32.dll")] static extern bool ReleaseCapture();
        [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd, int message, IntPtr wparam, IntPtr lparam);

        internal LauncherForm(string configFile)
        {
            config = configFile;
            Text = "CS:GO Launcher";
            AutoScaleMode = AutoScaleMode.None;
            FormBorderStyle = FormBorderStyle.None;
            ClientSize = new Size(520, 398);
            StartPosition = FormStartPosition.CenterScreen;
            BackColor = Color.FromArgb(20, 20, 20);
            DoubleBuffered = true;
            KeyPreview = true;
            gameIcon = ReadImage("game-icon.png");
            tile = ReadImage("background-tile.png");
            load = new ReferenceButton("Load", new Rectangle(318, 46, 162, 40));
            load.Click += delegate { if (String.IsNullOrEmpty(game)) Choose(); else Launch(); };
            Controls.Add(load);
            var exit = new ReferenceButton("Exit", new Rectangle(318, 96, 162, 40));
            exit.Click += delegate { Close(); };
            Controls.Add(exit);
            tip.SetToolTip(this, "Click the game entry to choose csgo.exe. Drag the outer border to move. Esc closes.");
            Shown += delegate {
                Log("Launcher ready");
                Log("Welcome back,");
                Log("Added Counter-Strike: GO");
                try { game = LaunchCore.ReadPath(config); }
                catch (Exception ex) { Log("Cannot read path: " + ex.Message); }
                if (String.IsNullOrWhiteSpace(game) || !File.Exists(game) || !String.Equals(Path.GetFileName(game), "csgo.exe", StringComparison.OrdinalIgnoreCase)) {
                    game = GameLocator.Find(GameLocator.DefaultRoots());
                    LogFile(String.IsNullOrEmpty(game) ? "No legacy installation found in Steam libraries" : "Detected legacy CS:GO automatically");
                } else LogFile("Legacy game location saved");
                notice = String.IsNullOrEmpty(game) ? "Click the game entry to select csgo.exe" : "Ready - press Load to start";
                Invalidate();
            };
        }
        static Bitmap ReadImage(string name)
        {
            using (var stream = typeof(LauncherForm).Assembly.GetManifestResourceStream(name))
            using (var source = new Bitmap(stream)) return new Bitmap(source);
        }
        void Fill(Graphics g, Color color, int x, int y, int width, int height)
        {
            using (var brush = new SolidBrush(color)) g.FillRectangle(brush, x, y, width, height);
        }
        void Outline(Graphics g, Color color, int x, int y, int width, int height)
        {
            using (var pen = new Pen(color)) g.DrawRectangle(pen, x, y, width - 1, height - 1);
        }
        void TextAt(Graphics g, string text, Font font, Color color, Rectangle bounds)
        {
            TextRenderer.DrawText(g, text, font, bounds, color, TextFormatFlags.NoPadding | TextFormatFlags.SingleLine | TextFormatFlags.NoPrefix | TextFormatFlags.EndEllipsis);
        }
        void Group(Graphics g, Rectangle bounds, string label)
        {
            Outline(g, Color.Black, bounds.X, bounds.Y, bounds.Width, bounds.Height);
            Outline(g, Color.FromArgb(48, 48, 48), bounds.X + 1, bounds.Y + 1, bounds.Width - 2, bounds.Height - 2);
            if (label.Length == 0) return;
            int width = TextRenderer.MeasureText(label, heading, Size.Empty, TextFormatFlags.NoPadding).Width;
            Fill(g, Color.FromArgb(20, 20, 20), bounds.X + 11, bounds.Y - 3, width + 8, 10);
            TextAt(g, label, heading, Color.FromArgb(190, 190, 190), new Rectangle(bounds.X + 14, bounds.Y - 3, width + 2, 12));
        }
        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            using (var texture = new TextureBrush(tile, WrapMode.Tile)) g.FillRectangle(texture, ClientRectangle);
            Outline(g, Color.Black, 0, 0, 520, 398);
            Outline(g, Color.FromArgb(60, 60, 60), 1, 1, 518, 396);
            Outline(g, Color.FromArgb(40, 40, 40), 2, 2, 516, 394);
            Outline(g, Color.FromArgb(40, 40, 40), 3, 3, 514, 392);
            Outline(g, Color.FromArgb(15, 15, 15), 4, 4, 512, 390);
            Outline(g, Color.FromArgb(60, 60, 60), 5, 5, 510, 388);
            using (var line = new LinearGradientBrush(new Rectangle(7, 7, 506, 1), Color.FromArgb(60, 170, 190), Color.FromArgb(180, 180, 65), 0F)) {
                var blend = new ColorBlend { Colors = new [] { Color.FromArgb(60,170,190), Color.FromArgb(145,80,180), Color.FromArgb(180,180,65) }, Positions = new [] { 0F, .5F, 1F } };
                line.InterpolationColors = blend;
                g.FillRectangle(line, 7, 7, 506, 1);
            }
            Fill(g, Color.FromArgb(35,35,35), 22, 23, 269, 136);
            Fill(g, Color.FromArgb(26,26,26), 22, 23, 269, 40);
            Group(g, new Rectangle(20, 21, 273, 140), "");
            g.DrawImageUnscaled(gameIcon, 31, 28);
            TextAt(g, "Counter-Strike: GO", small, Accent, new Rectangle(70, 28, 209, 13));
            TextAt(g, "Legacy", small, Color.FromArgb(190,190,190), new Rectangle(70, 44, 209, 13));
            Fill(g, Color.FromArgb(23,23,23), 305, 23, 188, 136);
            Group(g, new Rectangle(303, 21, 192, 140), "Options");
            Fill(g, Color.FromArgb(23,23,23), 22, 177, 471, 196);
            Group(g, new Rectangle(20, 174, 476, 201), "Status");
            Outline(g, Color.Black, 35, 188, 446, 172);
            Outline(g, Color.FromArgb(48,48,48), 36, 189, 444, 170);
            Fill(g, Color.FromArgb(35,35,35), 37, 190, 442, 168);
            var clip = g.Save();
            g.SetClip(new Rectangle(38, 191, 440, 167));
            int count = Math.Min(10, messages.Count);
            int first = Math.Max(0, messages.Count - count - scroll);
            int y = 193;
            for (int i = first; i < Math.Min(messages.Count, first + count); i++) {
                TextAt(g, messages[i], logFont, Color.FromArgb(175,175,175), new Rectangle(50, y, 418, 14));
                y += 15;
            }
            Fill(g, Color.FromArgb(26,26,26), 38, y - 3, 441, 15);
            TextAt(g, notice, logFont, Accent, new Rectangle(50, y, 419, 14));
            g.Restore(clip);
            base.OnPaint(e);
        }
        protected override void OnMouseMove(MouseEventArgs e)
        {
            Cursor = gameRow.Contains(e.Location) ? Cursors.Hand : Cursors.Default;
            base.OnMouseMove(e);
        }
        protected override void OnMouseDown(MouseEventArgs e)
        {
            base.OnMouseDown(e);
            if (e.Button != MouseButtons.Left) return;
            if (gameRow.Contains(e.Location)) { Choose(); return; }
            if (e.Y < 19 || e.X < 18 || e.X >= 497 || e.Y >= 377) {
                ReleaseCapture();
                SendMessage(Handle, 0xA1, new IntPtr(2), IntPtr.Zero);
            }
        }
        protected override void OnMouseWheel(MouseEventArgs e)
        {
            scroll = Math.Max(0, Math.Min(Math.Max(0, messages.Count - 10), scroll + (e.Delta > 0 ? 1 : -1)));
            Invalidate();
            base.OnMouseWheel(e);
        }
        protected override void OnKeyDown(KeyEventArgs e)
        {
            if (e.KeyCode == Keys.Escape) Close();
            if (e.Control && e.KeyCode == Keys.O) Choose();
            base.OnKeyDown(e);
        }
        void Log(string text)
        {
            messages.Add(text);
            LogFile(text);
            if (messages.Count > 100) messages.RemoveAt(0);
            scroll = 0;
            Invalidate();
        }
        // Writes to loader.log only, without adding a line to the status panel.
        void LogFile(string text)
        {
            try {
                string directory = Path.GetDirectoryName(config);
                Directory.CreateDirectory(directory);
                File.AppendAllText(Path.Combine(directory, "loader.log"), DateTime.UtcNow.ToString("o") + " " + text + Environment.NewLine);
            } catch (IOException ex) { messages.Add("Log file error: " + ex.Message); }
            catch (UnauthorizedAccessException ex) { messages.Add("Log file error: " + ex.Message); }
        }
        void Choose()
        {
            using (var dialog = new OpenFileDialog { Title = "Select legacy Counter-Strike: Global Offensive", Filter = "Legacy CS:GO (csgo.exe)|csgo.exe", CheckFileExists = true }) {
                if (dialog.ShowDialog(this) != DialogResult.OK) return;
                try {
                    LaunchCore.SavePath(config, dialog.FileName);
                    game = LaunchCore.Validate(dialog.FileName);
                    LogFile("Saved legacy game location");
                    notice = "Ready - press Load to start";
                } catch (Exception ex) { Log("Could not save path: " + ex.Message); }
            }
        }
        async void Launch()
        {
            if (starting) return;
            starting = true;
            load.Enabled = false;
            operation = new CancellationTokenSource();
            try {
                string full = LaunchCore.Validate(game);
                using (Process running = InjectionFlow.FindGame(full)) {
                    if (running == null) {
                        using (Process request = LaunchCore.Start(full, true)) LogFile("CS:GO launch requested in -insecure mode");
                    } else LogFile("Found your running legacy CS:GO (PID " + running.Id + ")");
                }
                var progress = new Progress<string>(delegate(string message) { LogFile(message); });
                await Task.Run(delegate {
                    InjectionFlow.Run(full, InjectionSettings.Load(AppDomain.CurrentDomain.BaseDirectory),
                        ((IProgress<string>)progress).Report, operation.Token);
                });
            } catch (OperationCanceledException) {
                notice = "Cancelled before injection";
                Log(notice);
            } catch (Exception ex) {
                notice = "Load failed - see status and loader.log";
                Log(ex.Message);
                LogFile(ex.ToString());
            } finally {
                starting = false;
                operation.Dispose();
                operation = null;
                if (!IsDisposed) {
                    load.Enabled = true;
                    Invalidate();
                    if (closeRequested) Close();
                }
            }
        }
        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            if (starting) {
                closeRequested = true;
                operation.Cancel();
                notice = "Closing after the current operation completes...";
                Invalidate();
                e.Cancel = true;
            }
            base.OnFormClosing(e);
        }
        protected override void Dispose(bool disposing)
        {
            if (disposing) { gameIcon.Dispose(); tile.Dispose(); small.Dispose(); logFont.Dispose(); heading.Dispose(); tip.Dispose(); }
            base.Dispose(disposing);
        }
    }
}
