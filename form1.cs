using System;
using System.Windows.Forms;
using System.Drawing;
using System.IO;
using System.Text.Json;

namespace PilotLite
{
    public partial class Form1 : Form
    {
        Button btnPlay, btnRecord, btnImport, btnExport;
        TextBox txtHotkey, txtRepeat;
        CheckBox chkInfinite;
        bool waitingHotkey = false;

        public Form1()
        {
            InitializeComponent();
            this.Text = "";
            this.FormBorderStyle = FormBorderStyle.None;
            this.Size = new Size(420, 300);
            this.StartPosition = FormStartPosition.CenterScreen;
            this.BackColor = Color.FromArgb(30, 30, 30);

            // Custom top bar
            Panel topBar = new Panel();
            topBar.Size = new Size(this.Width, 30);
            topBar.BackColor = Color.FromArgb(45, 45, 45);
            topBar.Dock = DockStyle.Top;
            this.Controls.Add(topBar);

            Label title = new Label();
            title.Text = "Pilot Lite";
            title.ForeColor = Color.White;
            title.Location = new Point(10, 5);
            title.AutoSize = true;
            topBar.Controls.Add(title);

            Button btnClose = new Button();
            btnClose.Text = "X";
            btnClose.ForeColor = Color.White;
            btnClose.BackColor = Color.FromArgb(200, 50, 50);
            btnClose.FlatStyle = FlatStyle.Flat;
            btnClose.FlatAppearance.BorderSize = 0;
            btnClose.Size = new Size(30, 30);
            btnClose.Location = new Point(this.Width - 30, 0);
            btnClose.Click += (s, e) => { this.Close(); };
            topBar.Controls.Add(btnClose);

            // Dragging window
            topBar.MouseDown += (s, e) => {
                if (e.Button == MouseButtons.Left) { 
                    ReleaseCapture();
                    SendMessage(this.Handle, 0xA1, 0x2, 0);
                }
            };

            // Buttons
            btnPlay = CreateButton("Play", 10, 40);
            btnRecord = CreateButton("Record", 100, 40);
            btnImport = CreateButton("Import", 190, 40);
            btnExport = CreateButton("Export", 280, 40);

            btnPlay.Click += (s, e) => MessageBox.Show("Play clicked");
            btnRecord.Click += (s, e) => MessageBox.Show("Record clicked");
            btnImport.Click += (s, e) => ImportMacros();
            btnExport.Click += (s, e) => ExportMacros();

            this.Controls.Add(btnPlay);
            this.Controls.Add(btnRecord);
            this.Controls.Add(btnImport);
            this.Controls.Add(btnExport);

            // Hotkey and Repeat
            txtHotkey = new TextBox();
            txtHotkey.Location = new Point(220, 90);
            txtHotkey.Size = new Size(180, 25);
            txtHotkey.BackColor = Color.FromArgb(50, 50, 50);
            txtHotkey.ForeColor = Color.White;
            txtHotkey.Click += (s, e) => waitingHotkey = true;
            this.Controls.Add(txtHotkey);

            txtRepeat = new TextBox();
            txtRepeat.Location = new Point(20, 90);
            txtRepeat.Size = new Size(50, 25);
            txtRepeat.BackColor = Color.FromArgb(50, 50, 50);
            txtRepeat.ForeColor = Color.White;
            txtRepeat.Text = "1";
            this.Controls.Add(txtRepeat);

            chkInfinite = new CheckBox();
            chkInfinite.Location = new Point(80, 90);
            chkInfinite.Text = "Infinite";
            chkInfinite.ForeColor = Color.White;
            chkInfinite.CheckedChanged += (s, e) => {
                txtRepeat.Enabled = !chkInfinite.Checked;
            };
            this.Controls.Add(chkInfinite);
        }

        private Button CreateButton(string text, int x, int y)
        {
            Button b = new Button();
            b.Text = text;
            b.Size = new Size(80, 25);
            b.Location = new Point(x, y);
            b.BackColor = Color.FromArgb(70, 70, 70);
            b.ForeColor = Color.White;
            b.FlatStyle = FlatStyle.Flat;
            b.FlatAppearance.BorderSize = 0;
            return b;
        }

        private void ImportMacros()
        {
            OpenFileDialog ofd = new OpenFileDialog();
            ofd.Filter = "JSON Files|*.json";
            if (ofd.ShowDialog() == DialogResult.OK)
            {
                string json = File.ReadAllText(ofd.FileName);
                MessageBox.Show("Imported macros: " + json.Substring(0, Math.Min(50, json.Length)) + "...");
            }
        }

        private void ExportMacros()
        {
            SaveFileDialog sfd = new SaveFileDialog();
            sfd.Filter = "JSON Files|*.json";
            if (sfd.ShowDialog() == DialogResult.OK)
            {
                string json = "{}"; // placeholder
                File.WriteAllText(sfd.FileName, json);
                MessageBox.Show("Exported macros!");
            }
        }

        // Needed for dragging
        [System.Runtime.InteropServices.DllImport("user32.dll")]
        public static extern bool ReleaseCapture();
        [System.Runtime.InteropServices.DllImport("user32.dll")]
        public static extern int SendMessage(IntPtr hWnd, int Msg, int wParam, int lParam);
    }
}
