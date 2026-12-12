using Microsoft.Data.Sqlite;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Windows.ApplicationModel.DataTransfer;
using Windows.System;
using System.Text;
using Microsoft.Win32;
using Microsoft.Win32.SafeHandles;
using System.Runtime.InteropServices;

namespace DittoPicker;

public record Clip(long Id, string Preview);

public sealed partial class Picker : Window
{
    private static string DatabasePath()
    {
        var root = Path.GetFullPath(Path.Combine(AppContext.BaseDirectory, ".."));
        if (File.Exists(Path.Combine(root, "portable")))
            return Path.Combine(root, "Ditto.db");
        var configured = Registry.GetValue(@"HKEY_CURRENT_USER\Software\Ditto", "DBPath3", null) as string;
        if (!string.IsNullOrWhiteSpace(configured) && Path.IsPathFullyQualified(configured))
            return configured;
        return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "Ditto", "Ditto.db");
    }
    private readonly string database = DatabasePath();
    private int revision;
    private readonly SemaphoreSlim reader = new(1);

    public Picker()
    {
        InitializeComponent();
        AppWindow.Resize(new Windows.Graphics.SizeInt32(480, 560));
        WatchTheme();
        Closed += (_, _) =>
        {
            closed = true;
            ++revision;
            themeWait?.Unregister(null);
            themeKey?.Dispose();
            changed.Dispose();
        };
        Search.Loaded += (_, _) => { Search.Focus(FocusState.Programmatic); Reload(); };
    }

    private readonly RegistryKey? themeKey = Registry.CurrentUser.OpenSubKey(
        @"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize");
    private readonly AutoResetEvent changed = new(false);
    private RegisteredWaitHandle? themeWait;

    [DllImport("advapi32.dll")]
    private static extern int RegNotifyChangeKeyValue(SafeRegistryHandle key, bool subtree,
        uint filter, SafeWaitHandle signal, bool asynchronous);

    private void WatchTheme()
    {
        if (themeKey == null || themeKey.Handle.IsClosed) return;
        // Rearm before reading the setting so a second quick switch is never missed.
        const uint lastSet = 4;
        if (RegNotifyChangeKeyValue(themeKey.Handle, false, lastSet, changed.SafeWaitHandle, true) == 0)
        {
            var queue = DispatcherQueue;
            themeWait = ThreadPool.RegisterWaitForSingleObject(changed,
                (_, _) => queue.TryEnqueue(() => { if (!closed) WatchTheme(); }), null, -1, true);
        }
        ((FrameworkElement)Content).RequestedTheme = themeKey.GetValue("AppsUseLightTheme") switch
        {
            0 => ElementTheme.Dark,
            1 => ElementTheme.Light,
            _ => ElementTheme.Default
        };
    }
    private bool closed;

    private SqliteConnection Open()
    {
        var db = new SqliteConnection(new SqliteConnectionStringBuilder {
            DataSource = database, Mode = SqliteOpenMode.ReadOnly, Pooling = false, DefaultTimeout = 2
        }.ToString());
        db.Open();
        return db;
    }

    private List<Clip> Read(string term)
    {
        using var db = Open();
        using var cmd = db.CreateCommand();
        cmd.CommandText = """
            SELECT m.lID, substr(m.mText,1,300) FROM Main m
            WHERE m.bIsGroup=0 AND m.mText LIKE $term ESCAPE '\'
              AND EXISTS (SELECT 1 FROM Data d WHERE d.lParentID=m.lID AND d.strClipBoardFormat='CF_UNICODETEXT')
            ORDER BY m.stickyClipOrder DESC, m.clipOrder DESC, m.lID DESC LIMIT 501
            """;
        cmd.Parameters.AddWithValue("$term", "%" + term.Replace(@"\", @"\\").Replace("%", @"\%").Replace("_", @"\_") + "%");
        using var rows = cmd.ExecuteReader();
        List<Clip> result = [];
        while (rows.Read()) result.Add(new(rows.GetInt64(0), rows.GetString(1)));
        return result;
    }

    private void SearchChanged(object sender, TextChangedEventArgs e) => Reload();
    private void Refresh(object sender, RoutedEventArgs e) => Reload();
    private async void Reload()
    {
        int request = ++revision;
        string term = Search.Text;
        Clips.ItemsSource = null;
        Status.Text = "Searching…";
        await Task.Delay(130);
        if (revision != request) return;
        await reader.WaitAsync();
        try
        {
            if (revision != request) return;
            var results = await Task.Run(() => Read(term));
            if (revision != request) return;
            bool more = results.Count > 500;
            if (more) results.RemoveAt(500);
            Clips.ItemsSource = results;
            Status.Text = results.Count switch
            {
                0 => "No matching text clips",
                1 => "1 result · Click to copy",
                _ => $"{results.Count}{(more ? "+" : "")} results · Click to copy"
            };
        }
        catch (SqliteException)
        {
            if (revision == request) Status.Text = File.Exists(database) ?
                "Can’t read the database. Try Refresh." : "Start Ditto first, then refresh.";
        }
        finally { reader.Release(); }
    }

    private void SearchKey(object sender, KeyRoutedEventArgs e)
    {
        if (Clips.Items.Count == 0) return;
        if (e.Key == VirtualKey.Enter) { e.Handled = true; Copy((Clip)Clips.Items[0]); }
        if (e.Key == VirtualKey.Down) { e.Handled = true; Clips.SelectedIndex = 0; Clips.Focus(FocusState.Keyboard); }
    }

    private void CopyClicked(object sender, ItemClickEventArgs e) => Copy((Clip)e.ClickedItem);
    private string? FullText(long id)
    {
        using var db = Open();
        using var cmd = db.CreateCommand();
        cmd.CommandText = "SELECT ooData FROM Data WHERE lParentID=$id AND strClipBoardFormat='CF_UNICODETEXT' LIMIT 1";
        cmd.Parameters.AddWithValue("$id", id);
        if (cmd.ExecuteScalar() is not byte[] bytes) return null;
        string text = Encoding.Unicode.GetString(bytes);
        int end = text.IndexOf('\0');
        return end < 0 ? text : text[..end];
    }

    private async void Copy(Clip clip)
    {
        int request = ++revision;
        try
        {
            string? value = await Task.Run(() => FullText(clip.Id));
            if (request != revision) return;
            if (string.IsNullOrEmpty(value)) { Status.Text = "Clip unavailable. Try Refresh."; return; }
            var data = new DataPackage();
            data.SetText(value);
            Clipboard.SetContent(data);
            Clipboard.Flush();
            Status.Text = "Copied";
        }
        catch (Exception)
        {
            if (request == revision) Status.Text = "Couldn’t copy this clip. Try Refresh.";
        }
    }
}
