using System.Diagnostics;
using System.Net;
using System.Net.Sockets;
static async Task Wait(Func<bool> done)
{
    for (int i = 0; i < 1500; i++) { if (done()) return; await Task.Delay(20); }
    throw new TimeoutException();
}
var url = new Uri("ws://127.0.0.1:22074/rooms");
var config = new ProcessStartInfo("dotnet")
{
    UseShellExecute = false,
    CreateNoWindow = true,
    Arguments = "Rooms/bin/Release/net10.0/Rooms.dll --urls http://127.0.0.1:22074"
};
config.Environment["ROOM_UDP_PORT"] = "22074";
config.Environment["Logging__LogLevel__Default"] = "Warning";
using var server = Process.Start(config)!;
try
{
    using var http = new HttpClient();
    for (int i = 0; i < 100; i++)
    {
        try { if ((await http.GetStringAsync("http://127.0.0.1:22074/health")).Contains("Champions")) break; } catch (HttpRequestException) { }
        await Task.Delay(50);
    }
    if (args.Contains("--game"))
    {
        bool pair = args.Contains("--party-pair");
        if (pair && Environment.GetEnvironmentVariable("RTA_PARTY_V1") == "0") throw new InvalidOperationException("Pair ownership test requires party mode");
        int count = pair ? 2 : 4;
        var root = Directory.GetCurrentDirectory();
        var runner = Environment.GetEnvironmentVariable("RTA_TEST_RUNNER") ?? "build/native-rta/ps2run.exe";
        var engine = Path.Combine(root, "engine");
        // Recreate a clean pre-lobby test state from the user's local build.
        var state = "lobby-" + Guid.NewGuid().ToString("N") + ".state";
        var testRoot = pair ? "games/rta/room-tests/" + Path.GetFileNameWithoutExtension(state) : "games/rta/room-tests";
        var saves = Directory.CreateDirectory(Path.Combine(engine, testRoot)).FullName;
        var start = new ProcessStartInfo(Path.Combine(engine, runner))
        {
            WorkingDirectory = engine,
            UseShellExecute = false,
            CreateNoWindow = true,
            Arguments = $"--disc games/rta/disc.iso --game-dir games/rta --no-record --press 300:start --press 600:cross --press 700:down --save-state 750:{state} --frames 760 --memcard {testRoot}/start"
        };
        start.Environment["RTA_SAVES"] = saves;
        start.Environment["PS2_SCALE"] = "1";
        // The initial save-folder setup consumes the scripted title inputs.
        // Warm up only the isolated test directory, then capture on a normal boot.
        if (!File.Exists(Path.Combine(saves, "current")))
        {
            var argsWithSnapshot = start.Arguments;
            start.Arguments = start.Arguments.Replace($"--save-state 750:{state}", "");
            using var warmup = Process.Start(start)!;
            await warmup.WaitForExitAsync();
            if (warmup.ExitCode != 0 || !File.Exists(Path.Combine(saves, "current")))
                throw new Exception("Could not initialize the isolated saves");
            start.Arguments = argsWithSnapshot;
        }
        using (var setup = Process.Start(start)!)
        {
            await setup.WaitForExitAsync();
            if (setup.ExitCode != 0 || !File.Exists(Path.Combine(engine, state))) throw new Exception("Missing local lobby state");
        }
        var games = new List<(Process proc, GameLink link, Task<string> log)>();
        Environment.SetEnvironmentVariable("RTA_ROOM_URL", url.ToString());
        try
        {
            for (int i = 0; i < count; i++)
            {
                // Wait for all three clients to boot before pressing Start in the flexible lobby.
                string keys = i == 0 ? "--press 850:down --press 900:cross " +
                    string.Join(" ", Enumerable.Range(0, 10).Select(k => $"--press {3200 + 100 * k}:cross")) : "--press 850:cross --press 910:cross";
                var p = new ProcessStartInfo(Path.Combine(engine, runner))
                {
                    WorkingDirectory = engine,
                    UseShellExecute = false,
                    CreateNoWindow = true,
                    RedirectStandardError = true,
                    Arguments = $"--disc games/rta/disc.iso --game-dir games/rta --no-record --load-state {state} --press 800:cross {keys} --memcard {testRoot}/seat{i} --frames 4500"
                };
                if(pair && Environment.GetEnvironmentVariable("RTA_NATIVE_GAMEPLAY")=="1")
                    p.Environment["RTA_EVENT_FIXTURE"]="1";
                p.Environment["RTA_SAVES"] = pair ? Directory.CreateDirectory(Path.Combine(saves, $"peer{i}")).FullName : saves;
                p.Environment["RTA_READONLY"] = i==0?"0":"1";
                p.Environment["RTA_INSTANCE"] = (i+1).ToString();
                p.Environment["PS2_SCALE"] = "1";
                if (i != 0) p.Environment["RTA_ROOM_CODE"] = games[0].link.CurrentCode.ToString();
                var link = new GameLink(p, root);
                var proc = Process.Start(p)!;
                games.Add((proc, link, proc.StandardError.ReadToEndAsync()));
                if (i == 0) await Wait(() => link.CurrentCode > 0);
            }
            var completed = 0;
            foreach (var game in games)
            {
                await game.proc.WaitForExitAsync().WaitAsync(TimeSpan.FromMinutes(3));
                var log = await game.log;
                Console.WriteLine(string.Join("\n", log.Split('\n').Where(l => l.StartsWith("[room]"))));
                if (pair)
                {
                    var link = game.link;
                    Console.WriteLine($"Game slot {link.TestSlot}, distinct pad frames {link.TestDistinctFrames}");
                    var mode = Environment.GetEnvironmentVariable("RTA_NATIVE_PROBE");
                    bool live = Environment.GetEnvironmentVariable("RTA_NATIVE_LIVE") == "1";
                    bool extended = live && Environment.GetEnvironmentVariable("RTA_NATIVE_GAMEPLAY")=="1" &&
                        Environment.GetEnvironmentVariable("RTA_NATIVE_EXTENDED")=="1";
                    bool hostMode = extended && Environment.GetEnvironmentVariable("RTA_HOST_EVENTS")=="1";
                    bool probe = !live && mode is ("1" or "save");
                    bool saveExit = log.Contains("[room] native save exit verified");
                    bool roster = log.Contains($"[room] native roster 2 local P{link.TestSlot + 1} verified");
                    bool verified = log.Contains($"[room] native channel 3 P{link.TestSlot + 1} handler verified");
                    if (roster == (probe || live) && verified == probe && saveExit == (live || mode == "save") &&
                        (!extended || log.Contains("character check mismatch mask")) &&
                        log.Contains("host events enabled") == hostMode &&
                        (!hostMode || (log.Contains("merchant bounds and identity 1") &&
                            (link.TestSlot==0 || (log.Contains("unsolicited choice result 2") &&
                             log.Contains("channel 5 command 9"))))) &&
                        log.Contains("original controller codec enabled") == extended &&
                        log.Contains($"extended fixture mask {(hostMode?1487:463)} local reference 1") == extended &&
                        log.Contains("native save commands enabled") == live &&
                        log.Contains($"event fixture mask {(hostMode?1039:15)} direction 1") == (live && Environment.GetEnvironmentVariable("RTA_NATIVE_GAMEPLAY")=="1") &&
                        log.Contains("native gameplay enabled") == (live && Environment.GetEnvironmentVariable("RTA_NATIVE_GAMEPLAY")=="1") &&
                        game.proc.ExitCode == 0 && link.TestSession != Guid.Empty &&
                        link.TestSession == games[0].link.TestSession && link.TestSlot == games.IndexOf(game) &&
                        link.TestDistinctFrames > 0 && log.Contains("synchronized 1200 inputs, 2 players") &&
                        (link.TestSlot == 0 || log.Contains("disconnected local pad retained on slot 1")) &&
                        !log.Contains("restored host checkpoint")) completed++;
                    continue;
                }
                var expected = game.proc == games[0].proc ? "published local checkpoint at 32" : "restored host checkpoint at 32";
                if (log.Contains("synchronized 300 inputs, 4 players") && log.Contains(expected)) completed++;
            }
            if (completed != count) throw new Exception(pair ? "Pair ownership test failed" : "Not all games reached 300 input frames");
        }
        finally
        {
            foreach (var g in games) { g.link.Dispose(); if (!g.proc.HasExited) g.proc.Kill(); g.proc.Dispose(); }
            File.Delete(Path.Combine(engine, state));
        }
    }
    else foreach (var (n, relay) in new[] { (2, 0), (3, 0), (4, 0), (4, 1), (4, 4) })
    {
        OnlineRoom[] peers = Enumerable.Range(0, n).Select(i => new OnlineRoom(i < relay)).ToArray();
        try
        {
            for (int i = 0; i < n; i++)
            {
                _ = peers[i].Run(url, i == 0 ? 0 : peers[0].Code, 4);
                await Wait(() => peers[i].Code != 0);
            }
            await Wait(() => peers[0].Joined == n);
            if (peers[0].Joined != n) throw new Exception("Wrong membership");
            await Task.Delay(300);
            await peers[0].Start();
            await Wait(() => peers.All(p => p.Live));
            using var extra = new OnlineRoom();
            _ = extra.Run(url, peers[0].Code, 4);
            await Wait(() => extra.Failed);
            foreach (var peer in peers)
            {
                var status = new byte[33];
                peer.Status(status);
                if (status[1] != n) throw new Exception("Open slots entered game");
            }
            await Task.Delay(600);
            var paths = peers.Sum(p => p.Direct);
            if (paths != (n - relay) * (n - relay - 1)) throw new Exception("Bad route count " + paths);
            foreach (int owner in new[] {n-1, 0})
            {
                var libraries = peers.Select((_, i) => Enumerable.Range(0,OnlineRoom.CharacterBytes)
                    .Select(k => (byte)(k + 13*i)).ToArray()).ToArray();
                var imported = await Task.WhenAll(peers.Select((peer,i) => peer.Import(owner,libraries[i])));
                if (imported.Any(r => !r.SequenceEqual(libraries[owner])) ||
                    libraries.Where((r,i) => r[0] != 13*i).Any()) throw new Exception("Import ownership");
            }
            // Independently advance through a load so P1 exhausts the three buffered inputs.
            if (n == 2)
            {
                await Task.WhenAll(peers.Select((peer, i) => Task.Run(async () =>
                {
                    var output = new byte[32];
                    for (int frame = 0; frame < 300; frame++)
                    {
                        if (frame == 96 && i == 1) await Task.Delay(6000);
                        await peer.Sample(BitConverter.GetBytes((long)(1000 * i + frame)), output);
                        if (frame >= 3) for (int j = 0; j < n; j++)
                            if (BitConverter.ToInt64(output, 8 * j) != 1000 * j + frame - 3)
                                throw new Exception("Wrong input across load stall");
                    }
                })));
            }
            else
            for (int tick = 0; tick < 300; tick++)
            {
                if (n == 4 && relay == 0 && tick == 150) peers[0].LoseUdp();
                if (relay > 0 || (n == 4 && tick >= 150)) await Task.Delay(10);
                var outputs = peers.Select(_ => new byte[32]).ToArray();
                // In three-player rooms everyone opts in. Four-player rooms
                // include one legacy peer, so the whole room must fall back.
                await Task.WhenAll(peers.Select((p, i) => {
                    var sample = BitConverter.GetBytes((long)(1000 * i + tick));
                    if (tick != 0 || (n == 4 && relay != 4 && i == 2)) return p.Sample(sample, outputs[i]);
                    var command = new byte[16];
                    command[2]=1;
                    command[3]=(byte)(n==3 && i==1?0:1);
                    command[4]=(byte)(relay==4 || i==0 ? 1 : 0);
                    sample.CopyTo(command,8);
                    return p.FirstLiveSample(command,outputs[i]);
                }));
                bool native = (n == 3 || relay == 4) && Environment.GetEnvironmentVariable("RTA_PARTY_V1") != "0";
                if (tick == 0 && outputs.Any(o => o[0] != (native ? (relay==4 ? 0xd7 : 0xd5) : 0)))
                    throw new Exception("Native mode negotiation mismatch");
                if(native && relay==4 && tick==25) {
                    foreach(byte type in new byte[]{1,2,3,4}){
                        byte[] record=new byte[55];
                        record[0]=2; record[1]=1; record[2]=type;
                        await peers[0].HostCommand(1,record);
                        if((await peers[1].HostCommand(1,record))[1]!=0)
                            throw new Exception("Guest published a host event");
                    }
                }
                if(native && relay==4 && tick==50) {
                    foreach(var guest in peers.Skip(1))
                        foreach(byte expected in new byte[]{1,2,3,4,0}){
                            var item=await guest.HostCommand(2,new byte[55]);
                            if(item[2]!=expected)throw new Exception("Delayed host event order or duplicate");
                        }
                    Console.WriteLine("Host-only delivery after 25 ticks, in order, exactly once");
                }
                if(tick==20 || tick==21){
                    foreach(byte type in new byte[]{0,2,7,5,1}){
                        byte[] record=new byte[55];
                        record[0]=3; record[1]=type==7?(byte)9:(byte)2;
                        record[2]=type; record[3]=1;
                        if(type==7)"gateway"u8.CopyTo(record.AsSpan(3));
                        var results=await Task.WhenAll(peers.Select((peer,i)=>Task.Run(async ()=>{
                            var local=record.ToArray();
                            if(i!=0 && type==2)local[3]=255;
                            return await peer.Gameplay(local);
                        })));
                        if(results.Any(r=>!r.SequenceEqual(native?record:new byte[55])))
                            throw new Exception("Original event route or fallback failed");
                    }
                }
                if (tick >= 3) foreach (var output in outputs)
                    for (int j = 0; j < n; j++) if (BitConverter.ToInt64(output, 8 * j) != 1000 * j + tick - 3) throw new Exception("Wrong seat or frame");
            }
            if(relay==4 && Environment.GetEnvironmentVariable("RTA_PARTY_V1")!="0"){
                // Only the fourth observer has a different view of slot two.
                await Task.WhenAll(peers.Select((peer,i)=>{
                    var hashes=new byte[16]; if(i==3)hashes[4]=1;
                    return peer.CheckCharacters(hashes);
                }));
                await Wait(()=>peers.All(peer=>peer.TestCheckResult==5));
            }
            if (n == 4 && relay == 0 && (peers[0].Direct != 0 || peers.Skip(1).Any(p => p.Direct > 2))) throw new Exception("Missing failover");
            var session = peers[0].SessionId;
            void VerifyParty(int revision, uint area)
            {
                if (Environment.GetEnvironmentVariable("RTA_PARTY_V1") == "0") return;
                if (session == Guid.Empty || peers.Where((p,i) => p.SessionId != session ||
                    p.Revision != revision || p.CommittedArea != area || p.PartySlot != i).Any())
                    throw new Exception("Party state or ownership diverged");
            }
            VerifyParty(0, 0);
            Console.WriteLine($"{n} seats, {paths / 2} direct pairs, {relay} relay-only clients: 300 matching frames");
            for (uint area = 1; area <= 2; area++)
            {
                // On consecutive loads alternate which player stops producing frames first.
                int first = area == 1 ? 0 : n-1;
                await Task.WhenAll(peers.Select((p,i) => Task.Run(async () =>
                {
                    if (i != first)
                        for (int j=0; j<18; j++)
                        {
                            var output = new byte[32];
                            await p.Sample(BitConverter.GetBytes(700L+j), output);
                            if (j >= 3 && BitConverter.ToUInt16(output,8*first)!=0)
                                throw new Exception("Repeated a stopped peer's input");
                        }
                    await p.BeginArea(area);
                }))).WaitAsync(TimeSpan.FromSeconds(12));
                var waiting = peers.SkipLast(1).Select(p => Task.Run(() => p.FinishArea(area))).ToArray();
                await Task.Delay(250);
                if (waiting.Any(t => t.IsCompleted)) throw new Exception("Resumed without last guest");
                await Task.WhenAll(waiting.Append(Task.Run(() => peers[^1].FinishArea(area))));
                VerifyParty((int)area, area);
                for (int frame = 0; frame < 10; frame++)
                {
                    var output = peers.Select(_ => new byte[32]).ToArray();
                    await Task.WhenAll(peers.Select((p,i) => Task.Run(() => p.Sample(BitConverter.GetBytes(500L+i+frame),output[i]))));
                    foreach (var data in output) for (int i=0;i<n;i++)
                        if (frame < 3 ? BitConverter.ToUInt16(data,8*i)!=0 :
                            BitConverter.ToInt64(data,8*i)!=500L+i+frame-3) throw new Exception("Stale area input");
                }
            }
            Console.WriteLine("Two area barriers and post-load input passed");
            if (n == 2)
            {
                var host = Task.Run(() => peers[0].BeginArea(42));
                try { await peers[1].BeginArea(43); throw new Exception("Accepted wrong destination"); }
                catch (IOException) { peers[1].Dispose(); }
                try { await host; throw new Exception("Host continued on mismatch"); }
                catch (IOException) { }
            }
            else peers[^1].Dispose();
            await Wait(() => peers.All(p => p.Failed));
        }
        finally { foreach (var p in peers) p.Dispose(); }
    }
}
finally { if (!server.HasExited) server.Kill(); }

