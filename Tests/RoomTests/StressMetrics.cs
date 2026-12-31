using System.ComponentModel;
using System.Diagnostics;
using System.Text.Json;

// Sample by PID, since guests can get their lobby seat in a different order
// from launch. Use separate Process objects to avoid touching asynchronous
// stderr readers and exit observers in the game harness.
sealed class StressMetrics : IDisposable
{
    readonly record struct Point(double Seconds, double CpuSeconds, long Private, long Resident, int Handles);
    readonly Dictionary<int,List<Point>> history;
    readonly Func<long>? networkBytes;
    readonly long? startBytes;
    readonly Stopwatch clock = new();
    readonly StreamWriter csv;
    readonly CancellationTokenSource stop = new();
    readonly Task sampling;
    readonly string summary;
    long peakPrivate, peakResident;
    long? lastBytes;
    double lastSeconds;
    bool disposed;

    public StressMetrics(IEnumerable<Process> clients, string directory, Func<long>? networkBytes = null, int intervalMs = 5000)
    {
        if(intervalMs < 100)throw new ArgumentOutOfRangeException(nameof(intervalMs));
        history=clients.ToDictionary(client=>client.Id,_=>new List<Point>());
        if(history.Count is <1 or >8)throw new ArgumentException("Expected 1 to 8 game processes");
        this.networkBytes=networkBytes;
        startBytes=networkBytes?.Invoke();
        summary=Path.Combine(directory,"stress-summary.json");
        csv=new StreamWriter(Path.Combine(directory,"stress-metrics.csv"));
        csv.WriteLine("elapsed_seconds,pid,cpu_seconds,private_bytes,working_set_bytes,handles,room_bytes_total");
        clock.Start();
        sampling=Run(intervalMs);
    }

    async Task Run(int intervalMs)
    {
        using var timer=new PeriodicTimer(TimeSpan.FromMilliseconds(intervalMs));
        try {
            while(Sample() && await timer.WaitForNextTickAsync(stop.Token)){}
        } catch(OperationCanceledException) when(stop.IsCancellationRequested){}
    }

    bool Sample()
    {
        double seconds=clock.Elapsed.TotalSeconds;
        long? bytes=networkBytes?.Invoke()-startBytes;
        long totalPrivate=0,totalResident=0;
        int live=0;
        foreach(var (pid,points) in history){
            Point p;
            try {
                using var proc=Process.GetProcessById(pid);
                if(proc.HasExited)continue;
                proc.Refresh();
                p=new(seconds,proc.TotalProcessorTime.TotalSeconds,proc.PrivateMemorySize64,
                      proc.WorkingSet64,proc.HandleCount);
            } catch(Exception ex) when(ex is ArgumentException or InvalidOperationException or Win32Exception){
                // A client can exit between any two counter reads.
                continue;
            }
            points.Add(p);
            live++;
            totalPrivate+=p.Private;
            totalResident+=p.Resident;
            // The room counter is repeated for each PID. It is not per-client.
            csv.WriteLine(FormattableString.Invariant(
                $"{seconds:F4},{pid},{p.CpuSeconds:F6},{p.Private},{p.Resident},{p.Handles},{bytes}"));
        }
        if(live==0)return false;
        csv.Flush();
        peakPrivate=Math.Max(peakPrivate,totalPrivate);
        peakResident=Math.Max(peakResident,totalResident);
        lastSeconds=seconds;
        lastBytes=bytes;
        return true;
    }

    public void Dispose()
    {
        if(disposed)return;
        disposed=true;
        stop.Cancel();
        try {
            sampling.GetAwaiter().GetResult();
            if(clock.Elapsed.TotalSeconds-lastSeconds>0.1)Sample();
        } finally {
            stop.Dispose();
            csv.Dispose();
        }
        var clients=history.Select(pair=>{
            var points=pair.Value;
            Point first=points.FirstOrDefault(),last=points.LastOrDefault();
            double duration=last.Seconds-first.Seconds;
            // Discard launch and loading where possible. Short tests report raw
            // peaks and CPU but don't extrapolate a leak rate from startup.
            int baseline=points.FindIndex(p=>p.Seconds>=120);
            bool trend=baseline>=0 && last.Seconds-points[baseline].Seconds>=60;
            // A sample during shutdown can include partially freed level assets.
            // Use typical values in two disjoint 30-second windows.
            long? Growth(Func<Point,long> value){
                if(!trend)return null;
                static long Median(long[] sorted)=>sorted[sorted.Length/2];
                var early=points.Where(p=>p.Seconds>=points[baseline].Seconds &&
                    p.Seconds<points[baseline].Seconds+30).Select(value).Order().ToArray();
                var late=points.Where(p=>p.Seconds>last.Seconds-30).Select(value).Order().ToArray();
                return Median(late)-Median(early);
            }
            return new {
                pid=pair.Key, samples=points.Count, seconds=duration,
                meanCpuCores=duration>0?(last.CpuSeconds-first.CpuSeconds)/duration:(double?)null,
                peakPrivateBytes=points.Max(p=>(long?)p.Private),
                peakWorkingSetBytes=points.Max(p=>(long?)p.Resident),
                peakHandles=points.Max(p=>(int?)p.Handles),
                trendSeconds=trend?last.Seconds-points[baseline].Seconds:(double?)null,
                privateGrowthBytes=Growth(p=>p.Private),
                workingSetGrowthBytes=Growth(p=>p.Resident),
                handleGrowth=Growth(p=>p.Handles)
            };
        }).ToArray();
        File.WriteAllText(summary,JsonSerializer.Serialize(new {
            seconds=lastSeconds, peakCombinedPrivateBytes=peakPrivate, peakCombinedWorkingSetBytes=peakResident,
            roomBytes=lastBytes, roomBytesPerSecond=lastSeconds>0?lastBytes/lastSeconds:null, clients
        },new JsonSerializerOptions {WriteIndented=true}));
        Console.WriteLine($"[stress] Peak combined private memory {peakPrivate/1048576.0:F1} MiB, working set {peakResident/1048576.0:F1} MiB. Report {summary}");
        foreach(var client in clients)
            Console.WriteLine($"[stress] PID {client.pid} samples={client.samples} mean cores={client.meanCpuCores:F2} private growth bytes={client.privateGrowthBytes?.ToString()??"n/a"} handle growth={client.handleGrowth?.ToString()??"n/a"}");
    }
}
