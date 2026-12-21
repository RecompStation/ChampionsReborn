using System.Diagnostics;

// NamedPipeServerStream accepts an absolute Unix socket path on Linux.
if (args.Length == 0 || !OperatingSystem.IsLinux()) return 2;
var start = new ProcessStartInfo(args[0]) { UseShellExecute = false };
foreach (var arg in args.Skip(1)) start.ArgumentList.Add(arg);
var folder = Directory.CreateTempSubdirectory("rta-");
try {
    int directory = Array.IndexOf(args, "--game-dir");
    string? profile = directory >= 0 && directory + 1 < args.Length ? args[directory+1] switch {
        "games/rta" => "rta",
        "games/rta-eu-101" => "rta-eu-101",
        _ => null
    } : null;
    using var link = new GameLink(start, folder.FullName, profile);
    using var game = Process.Start(start)!;
    await game.WaitForExitAsync();
    return game.ExitCode;
} finally {
    folder.Delete(true);
}
