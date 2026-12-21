// SlicerStudio - Duet 3 6HC (SBC mode) connection window: test, upload G-code, start print, status
// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.IO;
using System.Text.Json.Nodes;
using System.Threading.Tasks;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using SlicerStudio.Core;

namespace SlicerStudio.App;

/// <summary>
/// Talks to the Duet board over the RepRapFirmware HTTP API (Duet Web Control / DSF on the SBC).
/// The G-code is sliced and written to a temporary file first, then uploaded to 0:/gcodes.
/// </summary>
public sealed class DuetWindow : Window
{
    private readonly Func<Task<(bool Ok, string PathOrError)>> _prepareGcode;
    private readonly TextBox _hostBox;
    private readonly TextBox _passwordBox;
    private readonly TextBlock _status;
    private readonly Button _testBtn;
    private readonly Button _uploadBtn;
    private readonly Button _printBtn;
    private readonly Button _stateBtn;

    private static string ConfigPath => Path.Combine(ProfileStore.DefaultDirectory(), "duet.json");

    public DuetWindow(Func<Task<(bool Ok, string PathOrError)>> prepareGcode)
    {
        _prepareGcode = prepareGcode;
        Title = "Duet 3 6HC (SBC mode)";
        Width = 580;
        SizeToContent = SizeToContent.Height;
        CanResize = false;
        WindowStartupLocation = WindowStartupLocation.CenterOwner;

        var root = new StackPanel { Margin = new Thickness(18), Spacing = 10 };
        root.Children.Add(Ui.Hint(
            "Sends G-code to the Duet 3 6HC over the network with the RepRapFirmware HTTP API " +
            "(the same API that Duet Web Control / the SBC uses). SlicerStudio slices the active plate " +
            "first, writes a temporary G-code file, uploads it to 0:/gcodes and can start it with M32. " +
            "Enter the IP address or host name of the Duet (or the SBC), for example 192.168.1.50 or duet.local."));

        Control Row(string label, Control editor)
        {
            var g = new Grid { ColumnDefinitions = new ColumnDefinitions("150,*") };
            g.Children.Add(new TextBlock { Text = label, VerticalAlignment = VerticalAlignment.Center });
            Grid.SetColumn(editor, 1);
            editor.HorizontalAlignment = HorizontalAlignment.Stretch;
            g.Children.Add(editor);
            return g;
        }

        _hostBox = new TextBox { Text = LoadHost(), Watermark = "192.168.1.50 or duet.local" };
        root.Children.Add(Row("Duet host or IP:", _hostBox));

        _passwordBox = new TextBox { PasswordChar = '*', Watermark = "Leave empty when no password is set" };
        root.Children.Add(Row("Password (optional):", _passwordBox));

        var buttons = new Grid { ColumnDefinitions = new ColumnDefinitions("*,*,*,*"), ColumnSpacing = 8, Margin = new Thickness(0, 4, 0, 0) };
        _testBtn = new Button { Content = "Test Connection", HorizontalAlignment = HorizontalAlignment.Stretch, HorizontalContentAlignment = HorizontalAlignment.Center };
        _uploadBtn = new Button { Content = "Upload G-code", HorizontalAlignment = HorizontalAlignment.Stretch, HorizontalContentAlignment = HorizontalAlignment.Center };
        _printBtn = new Button { Content = "Upload & Print", HorizontalAlignment = HorizontalAlignment.Stretch, HorizontalContentAlignment = HorizontalAlignment.Center };
        _stateBtn = new Button { Content = "Print Status", HorizontalAlignment = HorizontalAlignment.Stretch, HorizontalContentAlignment = HorizontalAlignment.Center };
        ToolTip.SetTip(_testBtn, "Connect and send M115 to read the firmware information.");
        ToolTip.SetTip(_uploadBtn, "Slice, write the G-code file and upload it to 0:/gcodes on the Duet.");
        ToolTip.SetTip(_printBtn, "Upload the G-code file and start the print with M32.");
        ToolTip.SetTip(_stateBtn, "Read the print state (idle, printing, paused, ...).");
        Grid.SetColumn(_uploadBtn, 1);
        Grid.SetColumn(_printBtn, 2);
        Grid.SetColumn(_stateBtn, 3);
        buttons.Children.Add(_testBtn);
        buttons.Children.Add(_uploadBtn);
        buttons.Children.Add(_printBtn);
        buttons.Children.Add(_stateBtn);
        root.Children.Add(buttons);

        _status = new TextBlock
        {
            Text = "Ready. Enter the Duet address and select Test Connection.",
            TextWrapping = TextWrapping.Wrap,
            MinHeight = 44,
            Foreground = Brushes2.From(AppColors.Text),
        };
        root.Children.Add(_status);

        var close = new Button { Content = "Close", MinWidth = 84, IsCancel = true, HorizontalAlignment = HorizontalAlignment.Right };
        close.Click += (_, _) => Close();
        root.Children.Add(close);

        _testBtn.Click += async (_, _) => await RunAsync("Testing connection (M115)...",
            c => c.TestAsync(_passwordBox.Text ?? ""));
        _uploadBtn.Click += async (_, _) => await RunAsync("Slicing and uploading G-code...", async c =>
        {
            (bool Ok, string PathOrError) g = await _prepareGcode();
            if (!g.Ok) return (false, g.PathOrError);
            var conn = await c.ConnectAsync(_passwordBox.Text ?? "");
            if (!conn.Ok) return conn;
            var up = await c.UploadAsync(g.PathOrError);
            if (!up.Ok) return up;
            return (true, "Uploaded to " + up.Message + ".\nStart it from Duet Web Control, or use Upload & Print.");
        });
        _printBtn.Click += async (_, _) => await RunAsync("Slicing, uploading and starting the print...", async c =>
        {
            (bool Ok, string PathOrError) g = await _prepareGcode();
            if (!g.Ok) return (false, g.PathOrError);
            var conn = await c.ConnectAsync(_passwordBox.Text ?? "");
            if (!conn.Ok) return conn;
            var up = await c.UploadAndPrintAsync(g.PathOrError);
            if (!up.Ok) return up;
            return (true, up.Message);
        });
        _stateBtn.Click += async (_, _) => await RunAsync("Reading the print state...", async c =>
        {
            var conn = await c.ConnectAsync(_passwordBox.Text ?? "");
            if (!conn.Ok) return conn;
            var st = await c.GetStatusAsync();
            return st.Ok ? (true, "Print status: " + st.Status) : (false, st.Status);
        });

        Content = root;
    }

    private static string LoadHost()
    {
        try
        {
            if (File.Exists(ConfigPath) && JsonNode.Parse(File.ReadAllText(ConfigPath)) is JsonObject o &&
                o["host"] is JsonValue v && v.TryGetValue(out string? s) && !string.IsNullOrWhiteSpace(s))
                return s;
        }
        catch (Exception) { }
        return "192.168.1.100";
    }

    private static void SaveHost(string host)
    {
        try
        {
            Directory.CreateDirectory(ProfileStore.DefaultDirectory());
            File.WriteAllText(ConfigPath, new JsonObject { ["host"] = host }.ToJsonString());
        }
        catch (Exception) { }
    }

    private void SetBusy(bool busy)
    {
        _testBtn.IsEnabled = !busy;
        _uploadBtn.IsEnabled = !busy;
        _printBtn.IsEnabled = !busy;
        _stateBtn.IsEnabled = !busy;
        _hostBox.IsEnabled = !busy;
        _passwordBox.IsEnabled = !busy;
    }

    private async Task RunAsync(string busy, Func<DuetClient, Task<(bool Ok, string Message)>> action)
    {
        string host = (_hostBox.Text ?? "").Trim();
        if (host.Length == 0)
        {
            _status.Text = "Enter the Duet host name or IP address first.";
            return;
        }
        SaveHost(host);
        SetBusy(true);
        _status.Text = busy;
        try
        {
            using var client = new DuetClient(host);
            (bool Ok, string Message) res = await action(client);
            _status.Text = res.Message;
        }
        catch (Exception ex)
        {
            _status.Text = "Error: " + ex.Message;
        }
        finally
        {
            SetBusy(false);
        }
    }
}
