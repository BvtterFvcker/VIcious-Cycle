// VIcious Cycle.exe: opens the launcher window (launch\launcher.ps1 beside it) with no console window.
// Made by launch\starter\make.ps1 (the .NET Framework compiler every Windows PC has).
using System;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Windows.Forms;

[assembly: AssemblyTitle("VIcious Cycle")]
[assembly: AssemblyProduct("VIcious Cycle")]
[assembly: AssemblyDescription("Opens the VIcious Cycle launcher")]
[assembly: AssemblyVersion("1.0.0.0")]
[assembly: AssemblyFileVersion("1.0.0.0")]

static class Starter
{
    [STAThread]
    static int Main()
    {
        string root = AppDomain.CurrentDomain.BaseDirectory;
        string script = Path.Combine(root, "launch", "launcher.ps1");
        if (!File.Exists(script))
        {
            MessageBox.Show("launch\\launcher.ps1 is not beside VIcious Cycle.exe.\n\nExtract the whole folder, then start VIcious Cycle.exe from there.",
                            "VIcious Cycle", MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 1;
        }
        string shell = Path.Combine(Environment.SystemDirectory, "WindowsPowerShell", "v1.0", "powershell.exe");
        var si = new ProcessStartInfo(shell, "-STA -NoProfile -ExecutionPolicy Bypass -File \"" + script + "\"");
        si.UseShellExecute = false;
        si.CreateNoWindow = true;
        si.WorkingDirectory = root;
        try { Process.Start(si); }
        catch (Exception e)
        {
            MessageBox.Show("Could not open the launcher: " + e.Message, "VIcious Cycle", MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 1;
        }
        return 0;
    }
}
