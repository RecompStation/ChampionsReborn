using System.Diagnostics;
using System.Net;
using System.Net.Sockets;
static async Task Wait(Func<bool> done)
{
    for (int i = 0; i < 1500; i++) { if (done()) return; await Task.Delay(20); }
    throw new TimeoutException();
}
if(args.Contains("--project")){
    var root=Directory.CreateTempSubdirectory();
    try {
        var dir=root.FullName;
        var stage=root.CreateSubdirectory("stage").FullName;
        void Settings(string at,string key,string repo)=>File.WriteAllText(Path.Combine(at,"project.json"),
            System.Text.Json.JsonSerializer.Serialize(new {projectId=key,projectName="Test",updateRepository=repo}));
        void Expect(bool enabled){
            if((ProjectSettings.UpdateSource(dir,stage)!=null)!=enabled)throw new Exception("Unsafe update source");
        }
        Expect(false);
        Settings(dir,"fork","org/repo");
        Expect(false);
        Settings(stage,"another","org/repo");
        Expect(false);
        Settings(stage,"fork","org/different");
        Expect(false);
        Settings(stage,"fork","org/repo");
        Expect(true);
        foreach(var repo in new[]{"","../bad","RecompStation/ChampionsReborn","org/name?x"}){
            Settings(dir,"fork",repo);
            Settings(stage,"fork",repo);
            Expect(false);
        }
        Settings(dir,"fork","org/repo");
        Settings(stage,"fork","org/repo");
        root.CreateSubdirectory(".git");
        Expect(false);
    } finally {root.Delete(true);}
}
// Exercise size boundaries without starting a room or reading any saves.
if(args.Contains("--campaign-codec")){
    byte[] Encode(byte[] source){
        var data = new byte[System.IO.Compression.BrotliEncoder.GetMaxCompressedLength(source.Length)];
        if(!System.IO.Compression.BrotliEncoder.TryCompress(source,data,out int size,5,20))
            throw new Exception("Compression failed");
        return data[..size];
    }
    var original = new byte[OnlineRoom.WorldBytes];
    new Random(42).NextBytes(original);
    var packed = Encode(original);
    if(packed.Length<=65536 || !OnlineRoom.DecodeCampaign(packed).SequenceEqual(original))
        throw new Exception("Large campaign changed");
    foreach(byte[] invalid in new byte[][]{
        [], packed[..^1], [.. Encode(new byte[original.Length]),0],
        Encode(new byte[original.Length-1]), Encode(new byte[original.Length+1]),
        new byte[OnlineRoom.MaxCompressed+1]
    }){
        try { OnlineRoom.DecodeCampaign(invalid); }
        catch(IOException){ continue; }
        throw new Exception("Accepted invalid campaign");
    }
    Console.WriteLine($"Campaign codec verified {packed.Length} bytes and rejected six malformed records");
    return;
}
if(args.Contains("--launcher-modes")){
    await GameLink.TestTransportDeadlines();
    OnlineRoom.CheckPartyReplicas();
    foreach(int preference in new[]{0,16,65552,1550532312}){
        var display=new Dictionary<string,string?> {["RTA_VISUAL"]=preference.ToString()};
        if(GameLink.ConfigureFiveRenderer(display,false)!=((preference&65536)!=0) ||
           display["RTA_VISUAL"]!=preference.ToString())
            throw new Exception("Configured relay advertised an unsupported renderer or changed preferences");
        if(!GameLink.ConfigureFiveRenderer(display,true) || display["RTA_VISUAL"]!=(preference|65536).ToString())
            throw new Exception("Campaign room did not enable the Reborn scene");
    }
    var env = new Dictionary<string,string?>();
    GameLink.ConfigureRoom(env,"unknown");
    if(env.Count!=0)throw new Exception("Changed unsupported profile defaults");
    foreach(var game in new[]{"rta","rta-eu-101"}){
        foreach(var (instance,readOnly) in new[]{("1","0"),("1","1"),("2","0"),("8","1")}){
            var start=new ProcessStartInfo();
            var launch=start.Environment;
            launch.Clear();
            launch["RTA_INSTANCE"]=instance;
            launch["RTA_READONLY"]=readOnly;
            launch["RTA_VISUAL"]="16";
            launch["RTA_NATIVE_PARTY"]="5";
            launch["RTA_NATIVE_PARTY_SAVES"]="1";
            using var link=new GameLink(start,Path.GetTempPath(),game,localRelay:"ws://127.0.0.1:32123/rooms");
            bool writable=instance=="1" && readOnly=="0";
            if(launch["RTA_NATIVE_PARTY"]!="8" || launch["RTA_VISUAL"]!="65552" ||
               (launch.TryGetValue("RTA_NATIVE_PARTY_SAVES",out var save) && save=="1")!=writable ||
               launch["RTA_READONLY"]!=(writable?"0":"1"))
                throw new Exception($"Wrong Play defaults for {game}, window {instance}, readonly={readOnly}");
        }
        foreach(string flag in new[]{"RTA_NATIVE_LIVE","RTA_NATIVE_PROBE","RTA_PARTY_V1"}){
            env.Clear();
            env[flag]=flag=="RTA_NATIVE_PROBE"?"save":flag=="RTA_PARTY_V1"?"0":"1";
            GameLink.ConfigureRoom(env,game);
            if(env.Count!=1)throw new Exception($"Overrode {flag}");
        }
        foreach(string mode in new[]{"0","1"}){
            env.Clear();
            if(mode=="0")env["RTA_ORIGINAL_LOOP"]="0";
            GameLink.ConfigureRoom(env,game);
            if(env["RTA_US_SIMULATION"]!="1" || env["RTA_ORIGINAL_LOOP"]!=mode || env["RTA_RELAY_ONLY"]!="1" ||
               env["RTA_NO_LOCAL_CHECKPOINT"]!="1" || env["RTA_FRAME_SYNC"]!="1")
                throw new Exception($"Incorrect room defaults for mode {mode}");
        }
    }
    Console.WriteLine("US and EU defaults, legacy, probe and unsupported settings verified");
    return;
}
int testPort = Random.Shared.Next(22074, 32000);
var url = new Uri($"ws://127.0.0.1:{testPort}/rooms");
var legacyRoom=Environment.GetEnvironmentVariable("RTA_TEST_LEGACY_ROOM_DLL");
var config = new ProcessStartInfo("dotnet")
{
    UseShellExecute = false,
    CreateNoWindow = true,
    ArgumentList = { legacyRoom ?? "Rooms/bin/Release/net10.0/Rooms.dll", "--urls", $"http://127.0.0.1:{testPort}" }
};
config.Environment["ROOM_PROJECT_ID"]="test-project";
if(args.Contains("--network-stress") && !args.Contains("--network-full-timeout")){
    config.Environment["ROOM_LOOPBACK_ONLY"]="1";
    config.Environment["ROOM_TEST_STALL"]="1";
}
config.Environment["ROOM_ALLOW_LEGACY"]=args.Contains("--legacy-project")?"1":"0";
config.Environment["ROOM_CONNECTIONS_PER_MINUTE"]=args.Contains("--project")?"5":"300";
config.Environment["ROOM_CREATIONS_PER_MINUTE"]=args.Contains("--project")?"1":"150";
config.Environment["ROOM_UDP_PORT"] = testPort.ToString();
config.Environment["Logging__LogLevel__Default"] = "Warning";
using var server = Process.Start(config)!;
try
{
    using var http = new HttpClient();
    for (int i = 0; i < 100; i++)
    {
        try { if ((await http.GetStringAsync($"http://127.0.0.1:{testPort}/health")).Contains("Champions")) break; } catch (HttpRequestException) { }
        await Task.Delay(50);
    }
    if(args.Contains("--five-lobby") || args.Contains("--guest-exit")){
        await FiveLobby.Run(url,args.Contains("--guest-exit"));
        return;
    }
    if(args.Contains("--project")){
        async Task Probe(string? id,int status,bool create=false,bool admitted=false){
            using var socket=new System.Net.WebSockets.ClientWebSocket();
            socket.Options.CollectHttpResponseDetails=true;
            if(id!=null)socket.Options.SetRequestHeader("X-Champions-Project",id);
            using var timeout=new CancellationTokenSource(TimeSpan.FromSeconds(5));
            try{await socket.ConnectAsync(url,timeout.Token);}
            catch(System.Net.WebSockets.WebSocketException) when(status!=101){}
            if((int)socket.HttpStatusCode!=status)throw new Exception($"Expected {status}, got {socket.HttpStatusCode}");
            if(!create)return;
            await socket.SendAsync(new ArraySegment<byte>(new byte[]{67,82,48,51,0,0,0,0,2}),
                System.Net.WebSockets.WebSocketMessageType.Binary,true,timeout.Token);
            bool hello=false;
            try{
                var buf=new byte[256];
                var msg=await socket.ReceiveAsync(new ArraySegment<byte>(buf),timeout.Token);
                hello=System.Text.Encoding.ASCII.GetString(buf,0,msg.Count).StartsWith("HELLO ");
            }catch(System.Net.WebSockets.WebSocketException) when(!admitted){}
            if(hello!=admitted)throw new Exception("Incorrect room creation limit");
        }
        await Probe("other-project",403);
        await Probe(null,args.Contains("--legacy-project")?101:403);
        await Probe("Test-Project",403);
        await Probe("test-project",101,true,true);
        await Probe("test-project",101,true,false);
        await Probe("test-project",429);
        Console.WriteLine("Project and capacity checks passed");
        return;
    }
    if(args.Contains("--con")){
        var scratch=Directory.CreateTempSubdirectory("con-party-");
        var python=OperatingSystem.IsWindows()?"engine/tools/portable/python/python.exe":"python3";
        var setup=new ProcessStartInfo(python){RedirectStandardOutput=true,UseShellExecute=false};
        foreach(var arg in new[]{"-B","engine/tests/con_party_runner.py",args[1],scratch.FullName})setup.ArgumentList.Add(arg);
        using var init=Process.Start(setup)!;
        var digest=(await init.StandardOutput.ReadToEndAsync()).Trim();
        await init.WaitForExitAsync();
        if(init.ExitCode!=0 || digest.Length!=64)throw new Exception("Cannot prepare isolated CON test");
        for(int load=0;load<3;load++){
            using var host=new OnlineRoom(true);
            using var guest=new OnlineRoom(true);
            _=host.Run(url,0,4,"Host",true,false,true,content:digest);
            await Wait(()=>host.Joined==1);
            _=guest.Run(url,host.Code,4,"Guest",true,true,true,content:digest);
            await Wait(()=>guest.Joined==2 && host.Joined==2);
            using var third=new OnlineRoom(true);
            using var fourth=new OnlineRoom(true);
            if(load==2){
                _=third.Run(url,host.Code,4,"Third",true,false,true,content:digest);
                await Wait(()=>third.Joined==3 && host.Joined==3);
                _=fourth.Run(url,host.Code,4,"Fourth",true,true,true,content:digest);
                await Wait(()=>fourth.Joined==4 && host.Joined==4);
            }
            byte code=(byte)(int.Parse(args[4])+Math.Min(load,1));
            byte[] card=new byte[16],other=new byte[16],reply=new byte[33];
            card[9]=other[9]=1;
            card[10]=other[10]=20;
            card[13]=2;
            card[15]=code;
            card[1]=1;
            for(int i=0;i<350 && !(host.Live && guest.Live);i++){
                await Task.Delay(10);
                if(i==12)other[15]=(byte)(code==193?195:193);
                if(i==24)other[15]=code;
                await host.Stage(card,reply);
                await guest.Stage(other,reply);
                if(load==2){
                    await third.Stage(other,reply);
                    await fourth.Stage(other,reply);
                }
                if(i<24 && (host.Live || guest.Live))throw new Exception("Missing or mismatched CON guest admitted");
            }
            await Wait(()=>guest.Live && host.Live);
            ProcessStartInfo Peer(string disc){
                var runner=new ProcessStartInfo(python);
                runner.Environment["CON_TEST_DROP"]=load==1 && disc==args[3]?"1":"0";
                foreach(var arg in new[]{"-B","engine/tests/con_party_runner.py",scratch.FullName,disc,digest})runner.ArgumentList.Add(arg);
                return runner;
            }
            var leader=host.RunCon(Peer(args[2]));
            var client=guest.RunCon(Peer(args[3]));
            if(load==1){
                try{await client.WaitAsync(TimeSpan.FromMinutes(4));throw new Exception("Guest stayed connected");}
                catch(IOException) when(File.Exists(Path.Combine(scratch.FullName,"dropped"))){}
                guest.Dispose();
                try{await leader.WaitAsync(TimeSpan.FromSeconds(30));throw new Exception("Host continued after disconnect");}
                catch(Exception e) when(e is IOException or OperationCanceledException){}
                Console.WriteLine("CON interrupted session stopped");
                continue;
            }
            if(load==2){
                await Wait(()=>third.Live && fourth.Live);
                await Task.WhenAll(leader,client,third.RunCon(Peer(args[2])),fourth.RunCon(Peer(args[3])))
                    .WaitAsync(TimeSpan.FromMinutes(4));
            }else await Task.WhenAll(leader,client).WaitAsync(TimeSpan.FromMinutes(4));
            Console.WriteLine($"CON {(load==0?"new":"rejoin")} passed");
        }
        scratch.Delete(true);
        return;
    }
    if(args.Contains("--content")){
        var rulesEnv = new Dictionary<string,string?>();
        static string Fingerprint(string blob)=>Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(
            System.Text.Encoding.UTF8.GetBytes(blob))).ToLowerInvariant();
        string reference = Fingerprint("1|");
        if(GameLink.ApprovedContent(rulesEnv,reference))throw new Exception("Missing pack accepted");
        rulesEnv["RTA_CONTENT_HASH"]=reference;
        rulesEnv["RTA_CONTENT_V1"]="1|";
        if(!GameLink.ApprovedContent(rulesEnv,reference))throw new Exception("Official content blocked");
        rulesEnv["RTA_CONTENT_V1"]="1|trial.test,3,500";
        if(GameLink.ApprovedContent(rulesEnv,reference))throw new Exception("Stale fingerprint accepted");
        rulesEnv["RTA_CONTENT_HASH"]=Fingerprint("1|trial.test,3,500");
        if(GameLink.ApprovedContent(rulesEnv,reference))throw new Exception("Modified content accepted");
        foreach(bool pal in new[]{true,false}){
            using var host=new OnlineRoom(true);
            using var guest=new OnlineRoom(true);
            var digest=new string('a',64);
            _=host.Run(url,0,4,"Host",true,pal,true,content:digest);
            await Wait(()=>host.Joined==1);
            foreach(string bad in new[]{"", new string('b',64)}){
                using var other=new OnlineRoom(true);
                await other.Run(url,host.Code,4,"Other",true,!pal,true,content:bad).WaitAsync(TimeSpan.FromSeconds(10));
                if(!other.GameplayMismatch || host.Joined!=1)throw new Exception("Accepted different content");
            }
            _=guest.Run(url,host.Code,4,"Guest",true,!pal,true,content:digest);
            await Wait(()=>guest.Joined==2 && host.Joined==2);
            var card=new byte[16];
            card[9]=1; card[10]=42;
            var status=new byte[33];
            await guest.Stage(card,status);
            await host.Stage(card,status);
            for(int i=0;i<300 && !host.Live;i++){
                await Task.Delay(10);
                card[1]=1;
                await host.Stage(card,status);
                card[1]=0;
                await guest.Stage(card,status);
            }
            await Wait(()=>guest.Live && host.Live);
            var world=new byte[OnlineRoom.WorldBytes];
            var hero=new byte[OnlineRoom.CharacterBytes];
            new Random(42).NextBytes(world);
            new Random(43).NextBytes(hero);
            var copies=await Task.WhenAll(host.Campaign(world),guest.Campaign(new byte[world.Length]));
            var heroes=await Task.WhenAll(host.Import(1,new byte[hero.Length]),guest.Import(1,hero));
            if(copies.Any(c=>!c.SequenceEqual(world)) || heroes.Any(h=>!h.SequenceEqual(hero)))
                throw new Exception("Content extension altered native data");
        }
        Console.WriteLine("Mixed content membership and transfer checks passed");
        return;
    }
    if(args.Contains("--network-stress")){
        await NetworkStress.Run(url,args);
        return;
    }
    if(args.Contains("--rules")){
        foreach(int version in new[]{1,2}){
            using var host=new OnlineRoom(true);
            using var wrong=new OnlineRoom(true);
            using var first=new OnlineRoom(true);
            using var last=new OnlineRoom(true);
            using var replacement=new OnlineRoom(true);
            _=host.Run(url,0,4,"Host",true,false,true,version);
            await Wait(()=>host.Joined==1);
            await wrong.Run(url,host.Code,4,"Mismatch",true,true,true,3-version).WaitAsync(TimeSpan.FromSeconds(10));
            var status=new byte[33];
            wrong.Status(status);
            if(status[0]!=6 || wrong.Code!=0 || host.Joined!=1 || host.Failed)
                throw new Exception("Gameplay mismatch was not isolated");
            _=first.Run(url,host.Code,4,"First",true,true,true,version);
            await Wait(()=>first.Joined==2);
            _=last.Run(url,host.Code,4,"Last",true,false,true,version);
            await Wait(()=>last.Joined==3);
            var card=new byte[16];
            card[9]=1; card[10]=42;
            await last.Stage(card,status);
            await Wait(()=>host.Joined==3);
            for(int i=0;i<200 && status[17]!=42;i++){
                await Task.Delay(10);
                await host.Stage(new byte[16],status);
            }
            if(status[17]!=42)throw new Exception("Missing slot three");
            first.Dispose();
            await Wait(()=>host.Joined==2 && last.Seat==1 && last.Joined==2);
            _=replacement.Run(url,host.Code,4,"New",true,true,true,version);
            await Wait(()=>replacement.Seat==2 && host.Joined==3);
            await host.Stage(new byte[16],status);
            if(status[10]!=42 || status[17]!=0)throw new Exception("Stale lobby character");
            foreach(var player in new[]{host,last,replacement})await player.Stage(card,status);
            for(int i=0;i<300 && !host.Live;i++){
                await Task.Delay(10);
                foreach(var player in new[]{host,last,replacement}){
                    card[1]=(byte)(player==host?1:0);
                    await player.Stage(card,status);
                }
            }
            await Wait(()=>host.Live && replacement.Live && last.Live);
            host.Dispose();
            await Wait(()=>replacement.Failed && last.Failed);
        }
        Console.WriteLine("Gameplay mismatch, middle guest departure, replacement, start and host loss verified");
        return;
    }
    if(args.Contains("--editions") || args.Contains("--legacy-editions")){
        bool fallback=args.Contains("--legacy-editions");
        foreach(bool pal in new[]{false,true}){
            using var host=new OnlineRoom(true);
            using var guest=new OnlineRoom(true);
            using var match=new OnlineRoom(true);
            _=host.Run(url,0,4,"Host",true,pal,fallback);
            await Wait(()=>host.Code>0 && host.Joined==1);
            await guest.Run(url,host.Code,4,"Other",true,!pal,fallback).WaitAsync(TimeSpan.FromSeconds(10));
            var status=new byte[33];
            guest.Status(status);
            if(status[0]!=5 || guest.Code!=0 || host.Failed || host.Joined!=1)
                throw new Exception("Mixed session accepted or disturbed room");
            _=match.Run(url,host.Code,4,"Match",true,pal,fallback);
            await Wait(()=>host.Joined==2 && match.Joined==2);
        }
        if(fallback){
            Console.WriteLine("Updated clients retained both native rates on a legacy edition-aware service");
            return;
        }
        foreach(bool pal in new[]{false,true}){
            using var host=new OnlineRoom(true);
            using var legacy=new OnlineRoom(true);
            using var guest=new OnlineRoom(true);
            _=host.Run(url,0,4,"Host",true,pal,true);
            await Wait(()=>host.Code>0 && host.Joined==1);
            await legacy.Run(url,host.Code,4,"Legacy",true,pal).WaitAsync(TimeSpan.FromSeconds(10));
            var status=new byte[33];
            legacy.Status(status);
            if(status[0]!=5 || host.Joined!=1 || host.Failed)throw new Exception("Legacy simulation admitted");
            _=guest.Run(url,host.Code,4,"Other",true,!pal,true);
            await Wait(()=>host.Joined==2 && guest.Joined==2);
        }
        Console.WriteLine("Legacy editions isolated and both US 2.00 simulation directions joined");
        return;
    }
    if(args.Contains("--solo") && legacyRoom!=null){
        using var host=new OnlineRoom(true);
        using var guest=new OnlineRoom(true);
        _=host.Run(url,0,4,"Host",true);
        await Wait(()=>host.Code!=0 && host.Joined==1);
        var cmd=new byte[16];
        cmd[9]=cmd[10]=1;
        var status=new byte[33];
        for(int i=0;i<500 && status[30]!=2;i++){
            await host.Stage(cmd,status);
            cmd[1]=(byte)(status[2]==1?1:0);
            await Task.Delay(10);
        }
        if(status[30]!=2 || host.ConfirmOffline(cmd)!=null)
            throw new Exception("Expected an explicit offline choice");
        cmd[1]=2;
        cmd[9]=2;
        if(host.ConfirmOffline(cmd)!=null)throw new Exception("Accepted changed character");
        cmd[9]=1;
        _=guest.Run(url,host.Code,0,"Guest",true);
        await Wait(()=>host.Joined==2 && guest.Joined==2);
        if(host.ConfirmOffline(cmd)!=null)throw new Exception("Solo start after guest joined");
        await host.Stage(cmd,status);
        if(status[30]!=0)throw new Exception("Stale offline prompt");
        Console.WriteLine("Legacy host confirmation and guest join verified");
        return;
    }
    if(args.Contains("--solo")){
        foreach(bool staging in new[]{true,false}){
            using var host=new OnlineRoom(true);
            _=host.Run(url,0,4,"Host",staging);
            await Wait(()=>host.Code!=0 && host.Joined==1);
            if(staging){
                var cmd=new byte[16];
                cmd[9]=cmd[10]=1;
                cmd[13]=2;
                var status=new byte[33];
                for(int i=0;i<250 && !host.Live;i++){
                    await host.Stage(cmd,status);
                    cmd[1]=(byte)(status[2]==1 && status[0]==0?1:0);
                    await Task.Delay(10);
                }
            }else await host.Start();
            await Wait(()=>host.Live);
            var offer=new byte[16];
            offer.AsSpan(2,5).Fill(1);offer[7]=12;
            var reply=new byte[32];
            await host.FirstLiveSample(offer,reply);
            var id=host.SessionId;
            if(reply[0]!=0xe3 || id==Guid.Empty)throw new Exception("Missing online session");
            var hero=new byte[0x4c30];hero[0]=42;
            if(!(await host.Import(0,hero)).SequenceEqual(hero))throw new Exception("Hero mismatch");
            await host.BeginArea(1);
            await host.FinishArea(1);
            if(!host.Live || host.Failed || host.Joined!=1 || host.SessionId!=id)
                throw new Exception("Host lost its online session");
            Console.WriteLine($"One-player online session retained across travel, staging={staging}");
        }
        return;
    }
    if(args.Contains("--roster")){
        if(args.Contains("--service"))url=new Uri(File.ReadAllText("rooms.url.txt").Trim());
        using var host=new OnlineRoom(true);
        using var guest=new OnlineRoom(true);
        using var late=new OnlineRoom(true);
        _=host.Run(url,0,4,"Host",true);
        await Wait(()=>host.Code!=0);
        _=guest.Run(url,host.Code,0,"Guest",true);
        await Wait(()=>host.Joined==2 && guest.Joined==2);
        bool checkNames=args.Contains("--names");
        var hostView=new byte[60];
        var guestView=new byte[60];
        string guestName="Sir O'Neil";
        async Task<byte[]> Update(OnlineRoom peer,int mode,int hero,bool start=false){
            var command=new byte[16];
            command[1]=(byte)(start?1:0);command[8]=(byte)mode;
            command[9]=(byte)hero;command[10]=1;
            var reply=new byte[33];
            if(checkNames && peer!=late){
                var label=new byte[15];
                System.Text.Encoding.ASCII.GetBytes(peer==host?"Hero":guestName,label);
                await peer.Stage(command,reply,label,peer==host?hostView:guestView);
            }else await peer.Stage(command,reply);
            return reply;
        }
        async Task Until(Func<Task<bool>> check){
            for(int i=0;i<250;i++){if(await check())return;await Task.Delay(20);}
            throw new Exception("Lobby did not converge");
        }
        foreach(int mode in new[]{1,2,3,0}){
            await Until(async ()=>{
                var a=await Update(host,mode,1);
                var b=await Update(guest,3,7);
                return a[9]==7 && b[2]==1 && b[1]==mode;
            });
        }
        if(checkNames){
            foreach(string label in new[]{"Sir O'Neil","FifteenLettersX","A"}){
                guestName=label;
                await Until(async ()=>{
                    await Update(guest,0,7);
                    await Update(host,0,1);
                    return System.Text.Encoding.ASCII.GetString(hostView,15,15).TrimEnd('\0')==label &&
                        System.Text.Encoding.ASCII.GetString(guestView,0,15).TrimEnd('\0')=="Hero";
                });
            }
            Console.WriteLine("Character names, same-class changes and shorter replacements verified");
        }
        await Update(host,0,1,true);
        await Until(async ()=>(await Update(host,0,1))[0]==1);
        _=late.Run(url,host.Code,0,"Late",true);
        await Wait(()=>host.Joined==3 && late.Joined==3);
        await Until(async ()=>(await Update(host,0,1))[0]==0);
        await Update(host,0,1,true);
        await Update(guest,0,7);
        await Until(async ()=>{
            await Update(late,0,4);
            var a=await Update(host,0,1);
            return a[16]==4 && a[0]==0;
        });
        await Update(host,0,1,true);
        await Until(async ()=>{
            await Update(host,0,1);await Update(guest,0,7);await Update(late,0,4);
            return host.Live && guest.Live && late.Live;
        });
        Console.WriteLine("Live lobby mode, readiness, late join and start verified");
        return;
    }
    if(args.Contains("--controllers"))
    {
        // Test the actual room protocol. The --game pair separately exercises
        // the native codec. No game parser receives these synthetic samples.
        foreach(int capability in new[]{6,7,8,9,10,11,12,13,14,15,16,17}){
            int stride=capability==17?178:36;
            bool mixed=capability==6;
            var peers=Enumerable.Range(0,4).Select(_=>new OnlineRoom(true)).ToArray();
            try{
                foreach(var p in peers){
                    _=p.Run(url,peers[0].Code,4);
                    await Wait(()=>p.Code!=0);
                }
                await Wait(()=>peers[0].Joined==4);
                await peers[0].Start();
                await Wait(()=>peers.All(p=>p.Live));
                await Task.WhenAll(peers.Select(async (p,i)=>{
                    byte[] offer=new byte[16],reply=new byte[32];
                    offer.AsSpan(2,6).Fill(1);
                    offer[7]=(byte)(i==2 && capability==8?1:i==2 && capability==9?2:i==2 && capability==10?3:i==2 && capability==11?4:i==2 && capability==12?5:i==2 && capability==13?6:i==2 && capability==14?7:capability==17 || capability==16 && i!=2?12:10);
                    if(i==2 && capability<8)offer[capability]=0;
                    await p.FirstLiveSample(offer,reply);
                    if(reply[0]!=(mixed?0xd8:capability==7?0xd9:capability==8?0xda:capability<=10?0xdb:capability==11?0xdc:capability==12?0xdd:capability==13?0xde:capability==14?0xdf:capability==17?0xe3:0xe2))throw new Exception("Controller vote");
                }));
                if(mixed){
                    for(int j=0;j<12;j++)
                        await Task.WhenAll(peers.Select(p=>p.Sample(new byte[8],new byte[32])));
                    Console.WriteLine("One event-only peer kept all seats on legacy input");
                    continue;
                }
                if(capability>=9){
                    static byte[] Roll(float x,int seed){
                        byte[] bytes=new byte[55];
                        BitConverter.TryWriteBytes(bytes,0x10f408);
                        BitConverter.TryWriteBytes(bytes.AsSpan(4),x);
                        BitConverter.TryWriteBytes(bytes.AsSpan(16),seed);
                        return bytes;
                    }
                    await peers[0].HostCommand(6,Roll(10,123));
                    await peers[0].HostCommand(6,Roll(30,456));
                    foreach(var guest in peers.Skip(1)){
                        var second=await guest.HostCommand(6,Roll(30,0));
                        var first=await guest.HostCommand(6,Roll(10,0));
                        if(BitConverter.ToInt32(first,16)!=123 || BitConverter.ToInt32(second,16)!=456)
                            throw new Exception("Host roll ordering");
                    }
                    Console.WriteLine("Four seats matched reversed item rolls");
                }
                var session=peers[0].SessionId;
                byte[] Frame(int seat,int number){
                    var f=new byte[stride];
                    BitConverter.TryWriteBytes(f,0xbd3f);
                    BitConverter.TryWriteBytes(f.AsSpan(4),number);
                    f[8]=(byte)(0xf0|seat); f[9]=f[10]=1; f[11]=255;
                    f[12]=(byte)(number+seat); f[34]=(byte)seat;
                    if(capability==15 && seat==1 && number%7==0)f[35]=checked((byte)(3+number%253));
                    f.AsSpan(24,4).Fill(255);
                    if(stride==178){
                        BitConverter.TryWriteBytes(f.AsSpan(36),number);
                        if((number+seat)%5==0){
                            f[49]=new byte[]{2,52,54,55,108,109,128}[number%7];
                            for(int k=0;k<f[49];++k)f[50+k]=(byte)(k+seat+number);
                        }
                    }
                    return f;
                }
                async Task Play(int ticks){
                    for(int j=1;j<=ticks;++j){
                        await Task.WhenAll(peers.Select((p,i)=>Task.Run(async ()=>{
                            byte[] reply=new byte[stride*4];
                            await p.Sample(Frame(i,j),reply);
                            for(int k=0;k<4;k++){
                                if(!reply.AsSpan(k*stride,stride).SequenceEqual(j<=3?new byte[stride]:Frame(k,j-3)))
                                    throw new Exception($"Wrong frame {j} on seat {i} for {k}");
                            }
                        })));
                        await Task.Delay(10);
                    }
                }
                await Play(270);
                await Task.WhenAll(peers.Select(p=>Task.Run(()=>p.BeginArea(1))));
                await Task.WhenAll(peers.Select(p=>Task.Run(()=>p.FinishArea(1))));
                await Play(12);
                const uint blood=0xc4baac02;
                await Task.WhenAll(peers.Select((p,i)=>Task.Run(async ()=>{
                    if(i!=1){
                        for(int j=13;j<94;j++){
                            var result=new byte[stride*4];
                            await p.Sample(Frame(i,j),result);
                            if(j>=16 && result[stride+35]!=1)throw new Exception("Stopped guest input");
                            var area=BitConverter.ToUInt32(await p.HostCommand(3,new byte[55]));
                            if(area==blood)break;
                            if(j==93 || area!=0)throw new Exception("Travel recovery");
                        }
                    }
                    await p.BeginArea(blood);
                }))).WaitAsync(TimeSpan.FromSeconds(15));
                await Task.WhenAll(peers.Select(p=>Task.Run(()=>p.FinishArea(blood))));
                await Play(12);
                if(session==Guid.Empty || peers.Where((p,i)=>p.SessionId!=session || p.PartySlot!=i ||
                    p.Revision!=2 || p.CommittedArea!=blood).Any())throw new Exception("Lost roster");
                Console.WriteLine("Four native streams passed wraparound, guest-first blood1 and resume");
            }finally{foreach(var p in peers)p.Dispose();}
        }
    }
    else if (args.Contains("--native-datagrams"))
    {
        using var host = new OnlineRoom(true);
        using var guest = new OnlineRoom(true);
        _ = host.Run(url, 0, 4);
        await Wait(() => host.Code != 0);
        _ = guest.Run(url, host.Code, 4);
        await Wait(() => host.Joined == 2);
        await host.Start();
        await Wait(() => host.Live && guest.Live);
        int sequence = 0;
        while (Console.ReadLine() is string line)
        {
            var bytes = Convert.FromHexString(line);
            var (source, target) = sequence % 2 == 0 ? (host,guest) : (guest,host);
            var received = await source.TestRelay(target, ++sequence, bytes);
            Console.WriteLine("DATAGRAM " + Convert.ToHexString(received));
        }
    }
    else if (args.Contains("--game"))
    {
        bool pair = args.Contains("--party-pair");
        bool equipReplay=Environment.GetEnvironmentVariable("RTA_DISC_EQUIP")=="1";
        bool launcherDefaults = args.Contains("--launcher-defaults");
        bool nativeCon=args.Contains("--native-con");
        var worldFixture=args.Contains("--world-picker") ? Environment.GetEnvironmentVariable("RTA_TEST_WORLD_LIBRARY") ?? throw new ArgumentException("Missing test library") : null;
        bool expandedGame=args.Any(a=>a.StartsWith("--native-count="));
        if(worldFixture!=null && ((!pair && !expandedGame) || !launcherDefaults))
            throw new ArgumentException("Use --world-picker with --party-pair or --native-count and --launcher-defaults");
        bool conSave=nativeCon && Environment.GetEnvironmentVariable("RTA_DISC_BROWSER")=="1";
        bool skipIntro=nativeCon && worldFixture!=null && args.Contains("--skip-intro");
        bool conSkip=args.Contains("--con-skip-replay");
        if(conSkip && (!nativeCon || !pair || worldFixture!=null || !url.IsLoopback || args.Contains("--service")))
            throw new ArgumentException("Cutscene replay requires a fresh local CON pair");
        var transferTarget=nativeCon && worldFixture!=null ? Environment.GetEnvironmentVariable("RTA_TEST_CON_DESTINATION") : null;
        var resumeCon=Environment.GetEnvironmentVariable("RTA_TEST_CON_RESUME");
        if(resumeCon!=null && (!nativeCon || conSave || !Guid.TryParseExact(resumeCon,"N",out _)))
            throw new ArgumentException("Use a retained native CON lobby ID without the save probe");
        bool joint=conSave;
        bool rtaCheckpoint=!nativeCon && Environment.GetEnvironmentVariable("RTA_DISC_BROWSER")=="1";
        bool temporaryGuest=args.Contains("--temporary-checkpoint");
        if(temporaryGuest && !joint)throw new ArgumentException("Temporary guest requires a host checkpoint");
        bool busyGuest=joint && Environment.GetEnvironmentVariable("RTA_DISC_MENU")=="1";
        static bool UpgradeFailed(string log) =>
            Environment.GetEnvironmentVariable("RTA_DISC_UPGRADE")=="1" &&
            (!log.Contains("tick 59 P2 channel 7 type 0") ||
             !log.Contains("tick 69 P2 channel 5 type 8") ||
             !log.Contains("tick 69 P2 channel 5 type 0") ||
             !log.Contains("tick 89 P2 channel 7 type 1") ||
             !log.Contains("disc shop P2 tick 65 gold 1201 count 4 effects 23 e ffff ffff") ||
             !log.Contains("disc shop P2 tick 75 gold 1201 count 3 effects 23 e 5 ffff") ||
             !log.Contains("disc shop P2 tick 95 gold 926 count 3 effects 23 e 5 ffff"));
        if(conSave && Environment.GetEnvironmentVariable("RTA_DISC_WRITE")!="1")
            throw new ArgumentException("Native CON checkpoint test requires a write");
        bool regression=args.Contains("--small-party-stress");
        if(regression && (expandedGame || !launcherDefaults || !url.IsLoopback || args.Contains("--service") ||
           conSave || worldFixture!=null))
            throw new ArgumentException("Small-party regression requires a fresh private 1-4 player room");
        bool allEditions=args.Contains("--con-four");
        if(allEditions && (!nativeCon || pair || conSave || resumeCon!=null || args.Contains("--host-only") || args.Contains("--party-trio")))
            throw new ArgumentException("--con-four requires a fresh four-player native CON room");
        bool desyncGuest=args.Contains("--desync-guest");
        if(desyncGuest && (!url.IsLoopback || args.Contains("--service") || !(expandedGame || regression) ||
                           args.Contains("--native-save-replay") || worldFixture!=null || conSave))
            throw new ArgumentException("Desync replay requires an isolated private game");
        bool crashGuest=args.Contains("--crash-guest") || desyncGuest;
        bool trioExit=(args.Contains("--party-trio") || (regression && crashGuest)) && !pair && !args.Contains("--host-only") &&
            (crashGuest || Environment.GetEnvironmentVariable("RTA_DISC_EXIT")=="1") &&
            Environment.GetEnvironmentVariable("RTA_DISC_HOST_EXIT")!="1";
        bool nativeWrite=args.Contains("--native-save-replay");
        bool smallWrite=args.Contains("--small-save-replay");
        if(smallWrite && (!regression || !trioExit || !crashGuest || desyncGuest || nativeWrite ||
           Environment.GetEnvironmentVariable("RTA_DISC_BROWSER")=="1" ||
           Environment.GetEnvironmentVariable("RTA_DISC_TRAVEL")=="1"))
            throw new ArgumentException("Small save replay requires a private 2–4 player crash regression without travel");
        if(expandedGame && worldFixture!=null && (conSave || args.Contains("--service") || !url.IsLoopback))
            throw new ArgumentException("Expanded world replay requires a private read-only room");

        if(nativeCon && ((!pair && !allEditions && !trioExit && !expandedGame && !regression) || !launcherDefaults))
            throw new ArgumentException("--native-con requires a pair, exit trio or four editions with launcher defaults");
        bool frameTest = launcherDefaults || Environment.GetEnvironmentVariable("RTA_FRAME_SYNC")=="1";
        bool originalLoop = launcherDefaults || Environment.GetEnvironmentVariable("RTA_ORIGINAL_LOOP")=="1";
        if (pair && Environment.GetEnvironmentVariable("RTA_PARTY_V1") == "0") throw new InvalidOperationException("Pair ownership test requires party mode");
        bool duel=args.Contains("--five-duel");
        if(duel && (!expandedGame || args.Contains("--service") || !url.IsLoopback ||
           Environment.GetEnvironmentVariable("RTA_DISC_TRAVEL")!="1"))
            throw new ArgumentException("--five-duel requires the private expanded travel test");
        if(expandedGame && (!launcherDefaults || pair || !args.Contains("--keep-artifacts") ||
           !url.IsLoopback || args.Contains("--service") || Environment.GetEnvironmentVariable("RTA_DISC_IMPORT")!=null ||
           args.Any(x=>x is "--universal-import" or "--party-trio" or "--host-only" or "--competitive" or "--co-op")))
            throw new ArgumentException("Expanded tests require --launcher-defaults --keep-artifacts and private generated heroes");
        var scaled=args.FirstOrDefault(a=>a.StartsWith("--native-count="));
        int capacity=5;
        if(scaled!=null && (!int.TryParse(scaled["--native-count=".Length..],out capacity) ||
           capacity<5 || capacity>8))
            throw new ArgumentException("Expected --native-count=5..8");
        if(nativeWrite && (scaled==null || duel || Environment.GetEnvironmentVariable("RTA_DISC_TRAVEL")=="1" ||
           worldFixture!=null || !url.IsLoopback || args.Contains("--service")))
            throw new ArgumentException("Save replay requires isolated native test libraries and no travel");
        bool dialogueReplay=args.Contains("--native-dialogue-replay");
        bool varied=args.Contains("--varied-roster");
        if(varied && capacity!=8)throw new ArgumentException("--varied-roster requires eight seats");
        bool mixedClasses=args.Contains("--mixed-classes") || varied;
        if(mixedClasses && (!expandedGame || worldFixture!=null || duel || !url.IsLoopback || args.Contains("--service")))
            throw new ArgumentException("Mixed classes require a new private native party without the scripted duel");
        if(dialogueReplay && (!expandedGame || nativeCon || nativeWrite || worldFixture!=null ||
           Environment.GetEnvironmentVariable("RTA_DISC_TRAVEL")!="0" || !url.IsLoopback || args.Contains("--service")))
            throw new ArgumentException("Dialogue replay needs a private new RTA party without travel");
        bool nativeGate=args.Contains("--native-gate-replay");
        if(nativeGate && (!expandedGame || duel || nativeCon || nativeWrite ||
           Environment.GetEnvironmentVariable("RTA_DISC_TRAVEL")!="1" || !url.IsLoopback || args.Contains("--service")))
            throw new ArgumentException("Gate replay requires private RTA native travel without a duel");
        bool reviveP5=args.Contains("--revive-p5");
        bool authorityReplay=args.Contains("--authority-drift");
        if(authorityReplay && (!url.IsLoopback || args.Contains("--service") || nativeWrite ||
           worldFixture!=null || (!expandedGame && !regression)))
            throw new ArgumentException("Authority drift requires a private disposable party");
        static void VerifyAuthority(string log,int seat,bool combat){
            if(!log.Contains("host authority negotiated") || !log.Contains("host convergence P") ||
               !log.Contains("disc scheduler return 1200 ") || !log.Contains("host outcomes tick=600 ") ||
               (seat==1 && !log.Contains("host refresh tick=")) ||
               (seat!=1 && (!log.Contains("host corrected position and RNG") || !log.Contains("requested host refresh tick=") ||
                (combat && !log.Contains("host transaction verified P")) ||
                (combat && !log.Contains("host corrected enemy")))))
                throw new Exception($"Authority recovery missing on P{seat}");
            var end=log.LastIndexOf(combat?"disc scheduler return 3000 ":"disc scheduler return 1200 ");
            if(end<0 || log[..end].Contains("authority rejected") || log.Contains("disc checksum mismatch"))
                throw new Exception($"Premature authority disconnect on P{seat}");
            if(seat!=1){
                if(!log.Contains("host corrected dialogue and travel tick=620") || !log.Contains("host convergence P1 tick="))
                    throw new Exception($"Missing host correction on P{seat}");
                foreach(var marker in new[]{"combat recovery probe tick=490 suppressed=1","pickup miss verified tick=630"}){
                    int probe=log.IndexOf(marker,StringComparison.Ordinal);
                    if(probe<0 || probe>=end || log.IndexOf("event recovery confirmed tick=",probe,end-probe,StringComparison.Ordinal)<0)
                        throw new Exception($"Missing recovery after {marker} on P{seat}");
                }
            }
        }
        bool nativeRevive=reviveP5 || args.Contains("--native-revive-replay");
        int victimSeat=reviveP5?5:capacity;
        if(nativeRevive && (!expandedGame || capacity<(reviveP5?5:6) || !duel || nativeWrite || nativeCon ||
           Environment.GetEnvironmentVariable("RTA_DISC_TRAVEL")!="1" || !url.IsLoopback || args.Contains("--service")))
            throw new ArgumentException("Revive replay requires an isolated expanded RTA duel with travel (six or more for last-seat rescue)");
        bool nativeShop=args.Contains("--native-shop-replay");
        if(nativeShop && (nativeCon || !expandedGame || nativeWrite || !url.IsLoopback || args.Contains("--service")))
            throw new ArgumentException("Shop replay requires a private read-only RTA native room");
        bool nativeLoot=args.Contains("--native-loot-replay");
        if(nativeLoot && (!expandedGame || nativeWrite || !url.IsLoopback || args.Contains("--service")))
            throw new ArgumentException("Loot replay requires a private read-only native room");
        int soak=0;
        var duration=args.SingleOrDefault(x=>x.StartsWith("--soak-minutes="));
        bool interaction=args.Contains("--native-interaction-replay");
        bool allMenus=args.Contains("--all-menus");
        bool levelMenu=allMenus && regression && Environment.GetEnvironmentVariable("RTA_TEST_LEVEL_MENU")=="1";
        bool optionsMenu=allMenus && Environment.GetEnvironmentVariable("RTA_TEST_OPTIONS_MENU")=="1";
        bool menuReplay=allMenus || args.Contains("--native-menu-replay");
        void VerifyMenus(string log,int me){
            bool drives=allMenus || me>=5;
            int previous=0;
            for(int tick=1170; tick<=1770; tick+=60){
                bool inventoryOpen=drives && tick is >=1230 and <=1590;
                string prefix=$"[room] native menu P{me} tick={tick} ";
                int index=log.IndexOf(prefix,previous,StringComparison.Ordinal);
                if(index<0)throw new Exception($"P{me} missing menu sample at {tick}");
                string menuState=log[index..log.IndexOf('\n',index)].TrimEnd();
                if(!menuState.Contains(inventoryOpen?$" owner={Math.Min(me-1,3)} other=-1 ":" owner=-1 other=-1 ") ||
                   inventoryOpen==menuState.Contains(" active=0 "))
                    throw new Exception($"Unexpected P{me} menu at {tick}: {menuState}");
                if(inventoryOpen){
                    int expectedPage=tick==1590?4:levelMenu?5:(tick-1230)/60;
                    if(!menuState.EndsWith($" page={expectedPage}",StringComparison.Ordinal))
                        throw new Exception($"Unexpected P{me} inventory tab at {tick}: {menuState}");
                }
                // Online pause draws the local menu while the world keeps running.
                var interval=log.AsSpan(previous,index-previous);
                if(interval.Contains(" pause visible ",StringComparison.Ordinal)!=(drives && tick==1710) ||
                   interval.Contains(" pause inactive ",StringComparison.Ordinal)!=(drives && tick==1770))
                    throw new Exception($"Unexpected P{me} pause transition before tick {tick}");
                previous=index;
            }
            if(levelMenu && (!log.Contains("[room] pending level 4 menu fixture") || !log.Contains("[room] restored draw notification")))
                throw new Exception($"P{me} missed level-up draw recovery");
            if(optionsMenu && (!log.Contains("[room] local options opened") ||
               !log.Contains($"[room] local option changed row=0 speed={(me%2==1?125:75)}") ||
               !log.Contains("[room] local options closed")))
                throw new Exception($"P{me} missed local options round trip");
        }
        bool wipe=args.Contains("--native-wipe-replay");
        if(menuReplay && (interaction || wipe || duration!=null || crashGuest || conSave || resumeCon!=null))
            throw new ArgumentException("Run --native-menu-replay separately on a fresh native party");
        if(wipe && soak>0)throw new ArgumentException("Run wipe separately from the timed movement replay");
        if(duration!=null && (!int.TryParse(duration.Split('=')[1],out soak) || soak is <1 or >60))
            throw new ArgumentException("Expected --soak-minutes=1..60");
        if((soak>0 || interaction || wipe || menuReplay) && (!(expandedGame || (allMenus && regression && !interaction && !wipe && soak==0)) || nativeWrite || worldFixture!=null || !url.IsLoopback ||
           args.Contains("--service") || Environment.GetEnvironmentVariable("RTA_DISC_TRAVEL")=="1" ||
           duel || nativeGate || nativeLoot || dialogueReplay || nativeShop))
            throw new ArgumentException("Stress replay requires a fresh local read-only native party without travel");
        var paced=new Stopwatch();
        int soakTicks=soak*1200;
        int count = expandedGame ? capacity : args.Contains("--host-only") ? 1 : pair ? 2 : frameTest && args.Contains("--party-trio") ? 3 : 4;
        if(trioExit && crashGuest && args.Contains("--last-guest"))count=2;
        int crashSeat=count;
        var seatArg=args.SingleOrDefault(arg=>arg.StartsWith("--crash-seat="));
        if(seatArg!=null && (!expandedGame || !crashGuest || !int.TryParse(seatArg[13..],out crashSeat) ||
           crashSeat<2 || crashSeat>count))
            throw new ArgumentException("--crash-seat requires an expanded guest seat with --crash-guest");
        var root = Directory.GetCurrentDirectory();
        var runner = Environment.GetEnvironmentVariable("RTA_TEST_RUNNER") ?? "build/native-rta/ps2run.exe";
        var engine = Path.Combine(root, "engine");
        // Recreate a clean pre-lobby test state from the user's local build.
        string? importRun=Environment.GetEnvironmentVariable("RTA_DISC_IMPORT");
        bool universalImport=args.Contains("--universal-import");
        if(universalImport && (importRun==null || !pair || !launcherDefaults || args.Contains("--load-campaign") || args.Contains("--verify-import")))
            throw new Exception("--universal-import requires an isolated Universal fixture and a launcher-defaults pair");
        bool loadCampaign=args.Contains("--load-campaign");
        // Row zero is the most recent save, not necessarily slot zero.
        int campaignSlot=int.Parse(Environment.GetEnvironmentVariable("RTA_TEST_CAMPAIGN_SLOT")??"0");
        if(campaignSlot is <0 or >4)throw new ArgumentOutOfRangeException(nameof(campaignSlot));
        int arena=args.Contains("--competitive")?3:args.Contains("--co-op")?2:0;
        string? expectedLoad=null;
        int importer=args.Contains("--host-import") ? 0 : 1;
        if(loadCampaign && importer!=0)throw new Exception("--load-campaign requires --host-import");
        bool verifyGameplay=args.Contains("--verify-gameplay");
        if(verifyGameplay && (!pair || !launcherDefaults || arena!=0 ||
           loadCampaign==args.Contains("--item-collection")))
            throw new Exception("--verify-gameplay requires a two-player item collection or Blood1 campaign");
        bool verifyImport=args.Contains("--verify-import");
        if(verifyImport && (importRun==null || !launcherDefaults || !pair || arena!=0 ||
           Environment.GetEnvironmentVariable("RTA_DISC_IMPORT_CANCEL")=="1"))
            throw new Exception("--verify-import requires a saved two-player launcher-defaults import");
        byte[]? expectedCharacter=null;
        byte[]? leader=null;
        if(importer==0){
            if(importRun==null || !launcherDefaults || Environment.GetEnvironmentVariable("RTA_DISC_BROWSER")=="1" ||
               Environment.GetEnvironmentVariable("RTA_DISC_IMPORT_CANCEL")=="1")
                throw new Exception("Host import requires launcher defaults and a standalone import fixture");
        }
        bool cancelImport=importRun!=null && Environment.GetEnvironmentVariable("RTA_DISC_IMPORT_CANCEL")=="1";
        if(importRun!=null && ((!pair && !(count==1 && importer==0)) || !Guid.TryParseExact(importRun,"N",out _)))
            throw new Exception("Expected an isolated run ID for import");

        const int saver=0;
        var state = "lobby-" + Guid.NewGuid().ToString("N") + ".state";
        var testRoot = "games/rta/room-tests/" + Path.GetFileNameWithoutExtension(state);
        var saves = Directory.CreateDirectory(Path.Combine(engine, testRoot)).FullName;
        if(expandedGame)Console.WriteLine($"Expanded test folder {saves}");
        if(soak>0 || args.Contains("--profile"))Console.WriteLine($"[stress] directory {saves}");
        using var artifacts = new GameTestArtifacts(saves, Path.Combine(engine, state), args.Contains("--keep-artifacts"));
        bool Eu(int seat) => (expandedGame || regression) && args.Contains("--mixed") ? seat%2==1 : allEditions ? seat is 1 or 3 : args.Contains(seat==0 ? "--eu-host" : "--eu-guest");
        string ConProfile(int seat) => ((expandedGame || regression) && args.Contains("--mixed") ? seat%4 is 1 or 2 : allEditions ? seat is 1 or 2 : args.Contains("--con-eu") || args.Contains(seat==0?"--con-eu-host":"--con-eu-guest"))
            ? "con-eu" : "con-us";
        string ConAssets(int seat){
            if(allEditions || expandedGame || regression){
                var cache=Path.Combine(engine,"build",(expandedGame || regression)?"native8-con/con-assets":"con-assets",Eu(seat)?"rta-eu-101":"rta",ConProfile(seat));
                var stamp=File.ReadAllText(Path.Combine(cache,"current")).Trim();
                if(!Guid.TryParseExact(stamp,"N",out _))throw new InvalidDataException("Invalid CON cache");
                return Path.Combine(cache,stamp);
            }
            // An RTA region alone cannot identify the assets for a mixed CON pair.
            var variable=seat==0?"RTA_TEST_CON_HOST":"RTA_TEST_CON_GUEST";
            var path=Environment.GetEnvironmentVariable(variable);
            if(path==null && ConProfile(0)==ConProfile(1))
                path=Environment.GetEnvironmentVariable(Eu(seat)?"RTA_TEST_CON_EU":"RTA_TEST_CON_US");
            return path??throw new ArgumentException($"Provide {ConProfile(seat)} assets in {variable}");
        }
        string Runner(bool eu) => eu ? Environment.GetEnvironmentVariable("RTA_TEST_EU_RUNNER") ?? "build/native-rta-eu-101/ps2run.exe" : runner;
        string Snapshot(bool eu) => eu ? testRoot+"/eu.state" : state;
        string Disc(bool eu){
            if(!eu)return "--disc games/rta/disc.iso --game-dir games/rta";
            var iso=Environment.GetEnvironmentVariable("RTA_TEST_EU_DISC") ??
                Directory.GetFiles(Path.Combine(root,"isos"),"*Arms*Europe*.iso").Single();
            return $"--disc \"{iso}\" --game-dir games/rta-eu-101";
        }
        void TrialLibrary(ProcessStartInfo p,bool eu,string path){
            p.Environment["RTA_LIBRARY_GAME"]=eu?"rta-eu-101":"rta";
            p.Environment["RTA_LIBRARY_SESSION"]=Guid.NewGuid().ToString("N");
            p.Environment["RTA_LIBRARY_BASE"]=File.Exists(Path.Combine(path,"current"))
                ?File.ReadAllText(Path.Combine(path,"current")).Trim():"";
            if(universalImport || worldFixture!=null)return; // Inherit the fixture's gameplay pack.
            StampBaseContent(p);
        }
        static void StampBaseContent(ProcessStartInfo p){
            p.Environment["RTA_CONTENT_V1"]="1|";
            p.Environment["RTA_CONTENT_HASH"]=Convert.ToHexString(
                System.Security.Cryptography.SHA256.HashData("1|"u8)).ToLowerInvariant();
        }
        string NativeSeed(bool eu)=>Path.Combine(saves,eu?"pal":"us","Universal");
        foreach(bool eu in Enumerable.Range(0,count).Select(Eu).Distinct()){
            string setupRoot=nativeWrite || smallWrite?Directory.CreateDirectory(NativeSeed(eu)).FullName:
                conSave && (joint || eu==Eu(1))?Directory.CreateDirectory(Path.Combine(saves,eu==Eu(1)?"peer1":"peer0","Universal")).FullName:
                eu ? Directory.CreateDirectory(Path.Combine(saves,"pal")).FullName : saves;
            string boot=eu ? "--press 250:cross --press 500:start --press 800:start --press 980:down" : "--press 300:start --press 600:down";
            int snapshotFrame=eu ? 1050 : 750;
            var start = new ProcessStartInfo(Path.Combine(engine, Runner(eu)))
            {
                WorkingDirectory = engine,
                UseShellExecute = false,
                CreateNoWindow = true,
                Arguments = $"{Disc(eu)} --no-record {boot} --save-state {snapshotFrame}:{Snapshot(eu)} --frames {snapshotFrame+10} --memcard {testRoot}/start"
            };
            start.Environment["RTA_SAVES"] = setupRoot;
            if(nativeWrite || smallWrite || rtaCheckpoint || conSave)TrialLibrary(start,eu,setupRoot);
            start.Environment["PS2_SCALE"] = "1";
            // The initial save-folder setup consumes the scripted title inputs.
            // Warm up only the isolated test directory, then capture on a normal boot.
            if (!File.Exists(Path.Combine(setupRoot, "current")))
            {
                start.RedirectStandardError = true;
                var argsWithSnapshot = start.Arguments;
                start.Arguments = eu ? start.Arguments.Replace(boot,"--press 250:cross --press 500:start --press 750:cross --press 995:cross --press 1100:cross")
                    .Replace("--frames 1060","--frames 1215").Replace($"--save-state {snapshotFrame}:{Snapshot(eu)}","")
                    : start.Arguments.Replace("--press 600:down", "--press 600:cross")
                    .Replace($"--save-state 750:{Snapshot(eu)}", "");
                using var warmup = Process.Start(start)!;
                var warmupLog = await warmup.StandardError.ReadToEndAsync();
                await warmup.WaitForExitAsync();
                start.RedirectStandardError = false;
                if (warmup.ExitCode != 0 || !File.Exists(Path.Combine(setupRoot, "current")))
                    throw new Exception($"Could not initialize the isolated saves ({warmup.ExitCode}) {warmupLog}");
                start.Arguments = argsWithSnapshot;
            }
            using (var setup = Process.Start(start)!)
            {
                await setup.WaitForExitAsync();
                if (setup.ExitCode != 0 || !File.Exists(Path.Combine(engine, Snapshot(eu)))) throw new Exception("Missing local lobby state");
            }
        }
        // Prepare the disposable guest installation before the host starts
        // consuming its scripted inputs. Copying a campaign can take minutes.
        if(conSave || resumeCon!=null)for(int seat=joint || resumeCon!=null?0:1;seat<=1;seat++){
            var trial=Directory.CreateDirectory(Path.Combine(saves,$"peer{seat}")).FullName;
            if(seat==0 && (resumeCon!=null || Eu(0)==Eu(1))){
                var initial=resumeCon!=null?Path.Combine(engine,"games/rta/room-tests","lobby-"+resumeCon,"peer0","Universal"):
                    Path.Combine(saves,"peer1","Universal");
                var target=Directory.CreateDirectory(Path.Combine(trial,"Universal")).FullName;
                var version=File.ReadAllText(Path.Combine(initial,"current")).Trim();
                if(!ulong.TryParse(version,out _))throw new Exception("Invalid test generation");
                Directory.CreateDirectory(Path.Combine(target,version));
                foreach(var file in Directory.EnumerateFiles(Path.Combine(initial,version)))
                    File.Copy(file,Path.Combine(target,version,Path.GetFileName(file)));
                File.WriteAllText(Path.Combine(target,"current"),version);
            }
            var source=ConAssets(seat);
            foreach(var file in Directory.EnumerateFiles(source))
                if(Path.GetExtension(file) is ".bin" or ".lmp" or ".caq" || Path.GetFileName(file)=="campaign.txt")
                    File.Copy(file,Path.Combine(trial,Path.GetFileName(file)));
        }
        bool lateGuest=args.Contains("--late-guest");
        if(lateGuest && (!pair || arena!=3 || !launcherDefaults))
            throw new Exception("--late-guest requires a competitive launcher-defaults pair");
        var modeSelected=new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        bool waitForLobby=expandedGame || (regression && count>1);
        var joinedClients=new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        var games = new List<(Process proc, GameLink link, Task<string> log)>();
        var firstPrivateSave=new string?[count];
        async Task WaitForLocalClients(){
            var elapsed=Stopwatch.StartNew();
            while(games.Any(g=>g.link.CurrentCode<=0)){
                if(games.Any(g=>g.proc.HasExited) || elapsed.Elapsed>TimeSpan.FromSeconds(90))
                    throw new TimeoutException($"Local startup stalled at {games.Count(g=>g.link.CurrentCode>0)}/{games.Count} clients");
                await Task.Delay(20);
            }
        }
        Environment.SetEnvironmentVariable("RTA_ROOM_URL", url.ToString());
        try
        {
            for (int i = 0; i < count; i++)
            {
                // Wait for all three clients to boot before pressing Start in the flexible lobby.
                string keys = i == 0 ? "--press 850:down --press 900:cross " +
                    string.Join(" ", Enumerable.Range(0, 10).Select(k => $"--press {3200 + 100 * k}:cross")) : "--press 850:cross --press 910:cross";
                if(frameTest && originalLoop){
                    keys=i==0 ? "--press 850:down --press 900:cross" : "--press 850:cross --press 910:cross";
                    if(loadCampaign && i==0){
                        // Host a room, then open Select Mode > Load Campaign > RTA.
                        keys+=" --press 1100:down --press 1150:down --press 1200:down --press 1300:cross --press 1350:down --press 1400:cross --press 1450:cross";
                        if(args.Contains("--switch-mode")){
                            // Replace the automatically selected hero via Import.
                            keys+=" --press 1750:cross --press 2200:down --press 2300:cross --press 2650:cross --press 2900:cross";
                        }else{
                            // Cancel the browser, reopen it and accept the saved hero.
                            keys+=" --press 1750:circle --press 1970:cross --press 2020:cross --press 2240:cross";
                        }
                    }
                    if(i!=0 || !loadCampaign){
                        if(i==0)keys+=" --press 1100:down";
                        if(importRun!=null && i==importer && !cancelImport){
                            keys+=" --press 1200:cross --press 1300:cross";
                        }else{
                            if(cancelImport && i==importer)
                                keys+=" --press 1000:cross --press 1230:circle --press 1340:down --press 1380:cross";
                            else keys+=" --press 1200:down --press 1250:cross";
                            if(mixedClasses){
                                // P2-P4 join in arbitrary order. Give P5 a larger
                                // armor bank than theirs.
                                // The fixed picker groups genders on a single race row.
                                int[] rows=varied ? [0,3,3,3,0,1,2,6] : [0,1,1,1,2,6,1,0];
                                for(int step=0;step<rows[i];step++)
                                    keys+=$" --press {1340+60*step}:down:5";
                                if(!varied && i==4)keys+=" --press 1460:right:5";
                            }else if(expandedGame && (i==4 || (i==0 && !args.Contains("--native-distinct"))))keys+=" --press 1350:down:5";
                            keys+=varied?" --press 1710:cross --press 1770:cross --press 1820:cross":mixedClasses?" --press 1530:cross --press 1630:cross --press 1730:cross":" --press 1450:cross --press 1550:cross --press 1650:cross";
                            keys+=" --press 2180:cross --press 2290:cross --press 2600:cross --press 2760:cross";
                            if(i>=5)keys+=" --press 2200:cross";
                            for(int k=0;k<i%5;k++)keys+=$" --press {2220+15*k}:right";
                            for(int k=0;k<25;k++)keys+=$" --press {1850+10*k}:right";
                            for(int k=0;k<6;k++)keys+=$" --press {2330+10*k}:down";
                            for(int k=0;k<5-i%5;k++)keys+=$" --press {2440+10*k}:right";
                        }
                    }
                    if(worldFixture!=null && i==0){
                        keys+=" --press 3200:down --press 3250:down --press 3300:down --press 3400:cross --press 3450:down --press 3500:cross";
                        if(nativeCon)keys+=" --press 3550:up";
                        keys+=" --press 3600:cross";
                        if(args.Contains("--second-page"))keys+=" --press 3700:right";
                        keys+=" --press 3750:cross";
                    }else if(nativeCon){
                        // Guests send no lobby input after character selection.
                        if(i==0)keys+=resumeCon!=null
                            ?" --press 3200:down --press 3250:down --press 3300:down --press 3400:cross --press 3450:down --press 3500:cross --press 3550:up --press 3600:cross --press 3650:cross --press 3700:cross"
                            :" --press 3200:down --press 3250:down --press 3300:down --press 3400:cross --press 3450:cross --press 3500:up --press 3550:cross";
                    }else if(i==0 && !loadCampaign && arena==0){
                        if(args.Contains("--campaign-picker")){
                            // Try unavailable CON, then select RTA and start with the default difficulty.
                            keys+=" --press 3200:down --press 3250:down --press 3300:down --press 3400:cross --press 3450:cross --press 3500:up --press 3550:cross --press 3600:down --press 3650:cross";
                        }else keys+=" --press 3200:down --press 3250:down --press 3300:down --press 3350:down --press 3400:cross --press 3500:cross";
                    }
                    if(i==0 && arena>0){
                        keys+=" --press 3200:down --press 3250:down --press 3300:down --press 3400:cross --press 3450:down --press 3500:down";
                        if(arena==3)keys+=" --press 3550:down";
                        keys+=" --press 3600:cross";
                    }
                    if(i==0)for(int k=0;k<54;k++)keys+=$" --press {(arena>0 || !loadCampaign?3800:3100)+100*k}:cross";
                }
                // PAL returns from the naming screen earlier. A spare confirmation
                // would reopen import for a guest or start a solo host early.
                if(Eu(i) && (i!=0 || lateGuest))keys=keys.Replace(" --press 2760:cross","");
                // P8 needs ten carousel steps. Delay the entire confirmation,
                // attributes and naming sequence together for that client.
                if(varied && i==7){
                    int confirm=keys.IndexOf(" --press 1710:cross",StringComparison.Ordinal);
                    keys=keys[..confirm]+System.Text.RegularExpressions.Regex.Replace(keys[confirm..],
                        @" --press (\d+):", m=>$" --press {int.Parse(m.Groups[1].Value)+240}:");
                }
                var p = new ProcessStartInfo(Path.Combine(engine, Runner(Eu(i))))
                {
                    WorkingDirectory = engine,
                    UseShellExecute = false,
                    CreateNoWindow = true,
                    RedirectStandardError = true,
                    Arguments = $"{Disc(Eu(i))} --no-record --load-state {Snapshot(Eu(i))} --press 800:cross {keys} --memcard {testRoot}/seat{i} --frames 4500"
                };
                if(Eu(i))p.Arguments=System.Text.RegularExpressions.Regex.Replace(p.Arguments,@"--press (\d+):",m=>$"--press {int.Parse(m.Groups[1].Value)+300}:");
                bool discLoop=frameTest && originalLoop;
                // Shift the approach relative to the enemy attack cycle.
                bool chestRoute=int.TryParse(Environment.GetEnvironmentVariable("RTA_DISC_LOOT"),out var shift) && shift!=0;
                int approach=chestRoute?shift:5;
                int speaker=Environment.GetEnvironmentVariable("RTA_DISC_GUEST")=="1"?1:0;
                bool travel=discLoop && Environment.GetEnvironmentVariable("RTA_DISC_TRAVEL")=="1";
                if(conSkip){
                    travel=true;
                    p.Environment["ROOM_LOOPBACK_ONLY"]="1";
                    p.Environment["RTA_DISC_TRAVEL"]="1";
                    p.Environment["RTA_CON_SKIP_REPLAY"]="1";
                }
                // Capturing screenshots must not change which peer exits first.
                // Keep guests alive to observe the original disconnect handler.
                // Leave time for the host to cancel and reopen the disc browser,
                // then wait for the guest to accept the campaign transfer.
                // Exercise both initial and rerolled idle speech timers past tick 6000.
                int frameLimit=1800+(arena>0?5000:loadCampaign?6200:travel?10500:Eu(0)!=Eu(1)?11000:8400)+1450*(count-2)+(i==0?0:300);
                if(expandedGame)frameLimit=(dialogueReplay?8100:nativeGate?11800:travel?9000:nativeCon?8000:nativeWrite?7400:7000)+(i==0?0:300);
                if(conSkip)frameLimit=7500+300*i;
                // The duel needs 3000 simulation ticks *after* travel.
                // Lobby/setup frames vary with the last client to join.
                if(expandedGame && authorityReplay && duel)frameLimit+=1500;
                frameLimit+=soakTicks+(wipe?2000:0);
                p.Environment["RTA_NATIVE_WIPE_REPLAY"]=wipe?"1":"0";
                if(wipe)p.Environment["ROOM_LOOPBACK_ONLY"]="1";
                p.Environment["RTA_NATIVE_INTERACTION_REPLAY"]=interaction?"1":"0";
                if(regression)frameLimit=8000+300*i;
                if(allMenus && regression)p.Environment["RTA_NATIVE_MENU_REPLAY"]="all";
                if(optionsMenu){
                    p.Environment["RTA_MENU_LOG"]="1";
                    p.Environment.Remove("PS2_KEYS");
                }
                if(trioExit)frameLimit=9200+(i==0?0:900);
                if(args.Contains("--item-collection"))frameLimit=8000;
                if(equipReplay)frameLimit=8000+300*i;
                if((nativeCon || worldFixture!=null) && args.Contains("--con-smoke") && !conSave && resumeCon==null)
                    frameLimit=8000+300*i;
                // The host has already completed character creation before the guest boots.
                if(lateGuest && i==0)frameLimit+=3800;
                // A saved guest skips creation and can otherwise hit its frame limit
                // before the host. Keep the guest alive for the disconnect assertion.
                if(importRun!=null && importer==1 && i==1 && !cancelImport)frameLimit+=2000;
                // Guests can render extra lobby frames before the shared
                // simulation starts. Keep them alive through P1's last serial.
                if(authorityReplay && i!=0)frameLimit+=1400;
                if (discLoop && (expandedGame || i==(importRun!=null?importer:Environment.GetEnvironmentVariable("RTA_DISC_BROWSER")=="1"?saver:args.Contains("--eu-guest")?1:0)) && Environment.GetEnvironmentVariable("RTA_DISC_SHOTS")=="1")
                {
                    artifacts.KeepShots = true;
                    var shots = $"{testRoot}/frames{i}";
                    Directory.CreateDirectory(Path.Combine(engine, shots));
                    p.Arguments = p.Arguments.Replace("--frames 4500", $"--frames {frameLimit} --frames-dir {shots} --frame-every {(expandedGame?900:300)}");
                }
                else if(discLoop)
                    p.Arguments=p.Arguments.Replace("--frames 4500", $"--frames {frameLimit}");
                if(pair && !discLoop && Environment.GetEnvironmentVariable("RTA_NATIVE_GAMEPLAY")=="1")
                    p.Environment["RTA_EVENT_FIXTURE"]="1";
                if(expandedGame){
                    if(i==0 || i==4)
                        p.Environment["PS2_DUMP"]=Path.Combine(saves,i==0?"host.ram":"guest.ram");
                    p.Environment.Remove("RTA_FRAME_TEST");
                    p.Environment["RTA_FIVE_REPLAY"]="1";
                    if(expandedGame && url.IsLoopback && !args.Contains("--service") &&
                       Environment.GetEnvironmentVariable("RTA_DISC_CHAT")=="1")
                        p.Environment["ROOM_LOOPBACK_ONLY"]="1";
                    p.Environment["RTA_NATIVE_LOOT_REPLAY"]=nativeLoot?"1":"0";
                    p.Environment["RTA_NATIVE_GATE_REPLAY"]=nativeGate?"1":"0";
                    p.Environment["RTA_NATIVE_SHOP_REPLAY"]=nativeShop?"1":"0";
                    p.Environment["RTA_NATIVE_MENU_REPLAY"]=menuReplay?"1":"0";
                    p.Environment["RTA_NATIVE_REVIVE_REPLAY"]=nativeRevive?"1":"0";
                    p.Environment["RTA_REVIVE_P5"]=reviveP5?"1":"0";
                    if(duel){
                        p.Environment["RTA_FIFTH_TRACE"]="1";
                        p.Environment["RTA_FIVE_DUEL"]="1";
                    }else p.Environment.Remove("RTA_FIVE_DUEL");
                    p.Environment.Remove("RTA_LOBBY_LIBRARY");
                    // New launcher instances default to Original rendering.
                    p.Environment["RTA_VISUAL"]=i==0?"65552":"16";
                    p.Environment["RTA_ENGINE_STATS"]="1";
                    p.Environment.Remove("RTA_NATIVE_SCENE");
                    p.Environment["RTA_TEXT"]="1";
                    p.Environment["PS2_NO_LOG_COPY"]="1";
                }else if(frameTest) p.Environment["RTA_FRAME_TEST"]="1";
                if(Environment.GetEnvironmentVariable("RTA_DISC_NOVA")=="1")p.Environment["RTA_SKILL_TRACE"]="1";
                if(args.Contains("--item-collection"))p.Environment["RTA_TEST_WEAPONS"]="1";
                if(verifyGameplay && loadCampaign)p.Environment["RTA_TEST_AREA_DROPS"]="1";
                if(Eu(i))p.Arguments=p.Arguments.Replace($"--frames {frameLimit}",$"--frames {frameLimit+300}");
                p.Environment["RTA_SAVES"] = pair || frameTest ? Directory.CreateDirectory(Path.Combine(saves, $"peer{i}")).FullName : saves;
                // Each peer has a unique temporary root in the browser test.
                bool browserTest=discLoop && Environment.GetEnvironmentVariable("RTA_DISC_BROWSER")=="1";
                if((browserTest && !conSave) || importRun!=null){
                    // The captured lobby has already initialized the card. Give each
                    // isolated peer its own copy of that empty, formatted generation.
                    bool importing=importRun!=null && i==importer;
                    string source=importing?Path.Combine(engine,"games/rta/room-tests","lobby-"+importRun,"peer1"):saves;
                    if(!importing && Eu(i))source=Path.Combine(saves,"pal");
                    string version=File.ReadAllText(Path.Combine(source,"current")).Trim();
                    if(!ulong.TryParse(version,out _))throw new Exception("Bad test generation");
                    string peer=Path.Combine(saves,$"peer{i}");
                    string generationPath=Path.Combine(source,version);
                    if(!(universalImport && importing) && File.ReadAllText(Path.Combine(generationPath,"index.json")).Contains("_slot")!=importing)
                        throw new Exception("Unexpected test generation contents");
                    if(importing && !universalImport && (importer==0 || verifyImport)){
                        using var index=System.Text.Json.JsonDocument.Parse(File.ReadAllText(Path.Combine(generationPath,"index.json")));
                        int file=index.RootElement.EnumerateArray().Select((row,n)=>(name:row[1].GetString(),n))
                            .Single(entry=>entry.name?.EndsWith($"_slot{campaignSlot}")==true).n;
                        var data=File.ReadAllBytes(Path.Combine(generationPath,$"{file:D3}.sav"));
                        if(data.Length!=0x4bc78 || BitConverter.ToUInt16(data,0x68)!=0x4c30 ||
                           BitConverter.ToUInt32(data,0x31c)!=1)throw new Exception("Expected one saved character in the selected slot");
                        var level=System.Text.Encoding.ASCII.GetString(data,0,Array.IndexOf(data,(byte)0));
                        expectedLoad=$"disc restored campaign {level} difficulty {BitConverter.ToInt32(data,0x6c)} players {count}";
                        expectedCharacter=data[0x32e..(0x32e+0x4c30)];
                        if(importer==0)leader=expectedCharacter;
                    }
                    Directory.CreateDirectory(Path.Combine(peer,version));
                    foreach(string file in Directory.GetFiles(generationPath))
                        File.Copy(file,Path.Combine(peer,version,Path.GetFileName(file)));
                    File.WriteAllText(Path.Combine(peer,"current"),version);
                    if(rtaCheckpoint)TrialLibrary(p,Eu(i),peer);
                    if(importing && universalImport){
                        TrialLibrary(p,Eu(i),peer);
                        // The scripted selection uses the first Universal row. A returning
                        // host's alignment and mission flags determine the expected hub.
                        var reader=new ProcessStartInfo(OperatingSystem.IsWindows()
                            ?Path.Combine(engine,"tools/portable/python/python.exe"):"python3",
                            "-B scripts/rta_saves.py import-roster"){
                            WorkingDirectory=engine,UseShellExecute=false,RedirectStandardOutput=true,CreateNoWindow=true
                        };
                        reader.Environment["RTA_SAVES"]=peer;
                        using var roster=Process.Start(reader)!;
                        using var data=new MemoryStream();
                        await roster.StandardOutput.BaseStream.CopyToAsync(data);
                        await roster.WaitForExitAsync();
                        if(roster.ExitCode!=0 || data.Length<4+0x4c30)
                            throw new Exception("Expected a Universal roster with matching RTA_CONTENT_HASH and RTA_CONTENT_V1");
                        expectedCharacter=data.GetBuffer().AsSpan(4,0x4c30).ToArray();
                        if(importer==0)leader=expectedCharacter;
                    }
                }
                p.Environment["RTA_READONLY"] = !expandedGame && (i==0 || browserTest)?"0":"1";
                if(browserTest){
                    // Isolated per-peer libraries model separate PCs.
                    p.Environment["RTA_INSTANCE"]="1";
                    p.Environment["RTA_READONLY"]=((i==1 && temporaryGuest) ||
                        Environment.GetEnvironmentVariable("RTA_DISC_WRITE")!="1")?"1":"0";
                }
                // A stock CON host needs its disposable writable library to
                // select the campaign. Only guests inject simulated drift.
                if(authorityReplay && i!=0){
                    p.Environment["RTA_READONLY"]="1";
                    p.Environment["ROOM_LOOPBACK_ONLY"]="1";
                    p.Environment["RTA_AUTHORITY_FAULT"]="1";
                    p.Environment["RTA_TEST_EVENT_REPAIR"]="1";
                }
                if(!browserTest)p.Environment["RTA_INSTANCE"] = (i+1).ToString();
                if(nativeWrite || smallWrite){
                    var rootPath=Directory.CreateDirectory(Path.Combine(saves,$"peer{i}","Universal")).FullName;
                    // A loaded title snapshot skips the first-run card setup. Give each
                    // client its own copy of the empty library from that exact boot.
                    var seed=NativeSeed(Eu(i));
                    var baseline=File.ReadAllText(Path.Combine(seed,"current")).Trim();
                    if(baseline.Length!=19 || !baseline.All(char.IsAsciiDigit))
                        throw new Exception("Bad native warmup generation");
                    Directory.CreateDirectory(Path.Combine(rootPath,baseline));
                    foreach(var file in Directory.GetFiles(Path.Combine(seed,baseline)))
                        File.Copy(file,Path.Combine(rootPath,baseline,Path.GetFileName(file)));
                    File.WriteAllText(Path.Combine(rootPath,"current"),baseline);
                    p.Environment["RTA_SAVES"]=rootPath;
                    TrialLibrary(p,Eu(i),rootPath);
                    p.Environment["RTA_INSTANCE"]="1";
                    if(smallWrite){
                        p.Environment["RTA_SMALL_SAVE_REPLAY"]="1";
                        p.Environment["ROOM_LOOPBACK_ONLY"]="1";
                    }else{
                        p.Environment["RTA_NATIVE_SAVE_REPLAY"]="1";
                    }
                    p.Environment["RTA_READONLY"]="0";
                }
                if(nativeCon){
                    p.Environment["RTA_VISUAL"]="65552";
                    p.Environment["RTA_ENGINE_STATS"]="1";
                    p.Environment["RTA_NATIVE_SCENE"]="1";
                    p.Environment["RTA_CON_ASSETS"]=ConAssets(i);
                    p.Environment["RTA_CON_PROFILE"]=ConProfile(i);
                    if(nativeWrite || smallWrite){
                        p.Environment["RTA_CON_LIBRARY"]=p.Environment["RTA_SAVES"];
                        p.Environment["RTA_CON_CHECKPOINTS"]="1";
                        p.Environment["RTA_CON_ROUTE_CHECKPOINTS"]="1";
                    }
                    if(worldFixture!=null)p.Environment["RTA_TEST_WORLD_PROBE"]="1";
                    if(conSave || resumeCon!=null){
                        if(worldFixture==null){
                            p.Environment["RTA_CONTENT_V1"]="1|";
                            p.Environment["RTA_CONTENT_HASH"]=Convert.ToHexString(
                                System.Security.Cryptography.SHA256.HashData("1|"u8)).ToLowerInvariant();
                        }
                        if(i==1 || joint || resumeCon!=null){
                            var trial=p.Environment["RTA_SAVES"]!;
                            p.Environment["RTA_CON_ASSETS"]=trial;
                            p.Environment["RTA_SAVES"]=Directory.CreateDirectory(Path.Combine(trial,"Universal")).FullName;
                            TrialLibrary(p,Eu(i),p.Environment["RTA_SAVES"]!);
                            p.Environment["RTA_CON_CHECKPOINTS"]="1";
                            p.Environment["RTA_CON_ROUTE_CHECKPOINTS"]="1";
                        }
                    }
                }
                p.Environment["PS2_SCALE"] = "1";
                if (i != 0) p.Environment["RTA_ROOM_CODE"] = games[0].link.CurrentCode.ToString();
                // A copied world and its guests need the same content fingerprint.
                // Keep explicit pack settings intact for compatibility checks.
                if(expandedGame && worldFixture!=null && !p.Environment.ContainsKey("RTA_CONTENT_V1") &&
                   !p.Environment.ContainsKey("RTA_CONTENT_HASH"))StampBaseContent(p);
                if(worldFixture!=null && i==0){
                    var target=Directory.CreateDirectory(Path.Combine(saves,"peer0","Universal")).FullName;
                    var version=File.ReadAllText(Path.Combine(worldFixture,"current")).Trim();
                    if(version.Length!=19 || !version.All(char.IsAsciiDigit))throw new Exception("Invalid fixture");
                    Directory.CreateDirectory(Path.Combine(target,version));
                    foreach(var file in Directory.EnumerateFiles(Path.Combine(worldFixture,version)))
                        File.Copy(file,Path.Combine(target,version,Path.GetFileName(file)));
                    File.WriteAllText(Path.Combine(target,"current"),version);
                    p.Environment["RTA_SAVES"]=target;
                    TrialLibrary(p,Eu(i),target);
                    if(expandedGame){
                        p.Environment["RTA_LIBRARY_BASE"]="";
                        p.Environment["RTA_TEST_WORLD_PROBE"]="1";
                        p.Environment["RTA_LOBBY_LIBRARY"]=target;
                        p.Environment["RTA_SAVES"]=Directory.CreateDirectory(Path.Combine(saves,"peer0","scratch")).FullName;
                    }
                    if(nativeCon && !expandedGame){
                        // Joint saves already use a disposable library directly under
                        // the copied asset directory. Never mark it as permanent.
                        if(joint)p.Environment.Remove("RTA_CON_LIBRARY");
                        else p.Environment["RTA_CON_LIBRARY"]=target;
                        p.Environment["RTA_CON_CHECKPOINTS"]="1";
                        p.Environment["RTA_CON_ROUTE_CHECKPOINTS"]="1";
                    }
                }
                // Exercise the normal launch contract even when the shell has old test options.
                p.Environment.Remove("RTA_NATIVE_PARTY");
                p.Environment.Remove("RTA_NATIVE_PARTY_SAVES");
                p.Environment.Remove("RTA_NATIVE_FIVE");
                var link = new GameLink(p, root, game:launcherDefaults ? (Eu(i)?"rta-eu-101":"rta") : null,
                    localRelay:(expandedGame || regression) && url.IsLoopback?url.AbsoluteUri:null);
                if(nativeCon && (regression || expandedGame) &&
                   (!p.Environment.TryGetValue("RTA_CON_ONLINE",out var online) || online!="native-v2")){
                    link.Dispose();
                    throw new InvalidDataException($"Incompatible local CON fixture: {ConAssets(i)}");
                }
                // A headless host can advance thousands of ticks while the
                // last client initializes. Hold only the first code response.
                if(waitForLobby)link.TestJoinBarrier=joinedClients.Task;
                int lastTick=0,area=0;
                bool battleground=false;
                if(discLoop) link.TestButtons = (seat, wire) => {
                    int frame=BitConverter.ToInt32(wire,4);
                    if(desyncGuest && seat==(expandedGame?crashSeat-1:1)){
                        // Corrupt only this guest's delayed checksum, leaving
                        // all gameplay, positions and commands unchanged.
                        int check=BitConverter.ToInt32(wire,36);
                        int first=expandedGame?620:1520;
                        if(check>=first && check<first+40)wire[44]^=1;
                    }
                    if(soak>0 && frame>=1200){
                        // Pace only the private host. Never manufacture extra inputs to catch up.
                        int elapsed=frame-1200;
                        if(seat==0 && elapsed<=soakTicks){
                            if(!paced.IsRunning)paced.Start();
                            long delay=elapsed*50L-paced.ElapsedMilliseconds;
                            if(delay>0)Thread.Sleep((int)delay);
                        }
                        // Stagger short opposing moves, interleaved with idle periods.
                        // Keep the original stationary sample at tick 1200 intact.
                        int phase=(elapsed+seat*60)%480;
                        if(elapsed>30 && (phase<18 || phase is >=240 and <258))
                            wire[28]=(byte)(phase<18?160:96);
                    }
                    if(frame<lastTick && lastTick>=1400)battleground=true;
                    if(frame<lastTick)area++;
                    lastTick=frame;
                    if(conSkip){
                        // Follow the southern road around the torch to we_scene1.
                        if(seat==0 && area>=2 && frame>=150 && frame<820){
                            // Wire values are byte differences from centred sticks.
                            wire[28]=128;
                            wire[29]=(byte)(frame>=530 && frame<568?128:127);
                        }
                        int voteAt=seat==0?900:1025;
                        wire[12]=0;
                        wire[13]=(byte)(frame>=voteAt && frame<voteAt+6?8:0);
                        return;
                    }
                    if(smallWrite){
                        wire[12]=wire[13]=0;
                        // No menu or overwrite input. The host drives both saves.
                        return;
                    }
                    if(menuReplay && frame>=1200){
                        wire[12]=wire[13]=0;
                        if(optionsMenu && frame>=1800){
                            if(frame%30<5)switch((frame-1800)/30){
                                case 0: case 6: wire[13]=8; break;
                                case 1: case 2: wire[13]=64; break;
                                case 3: wire[12]=64; break;
                                case 4: wire[13]=(byte)(seat%2==0?32:128); break;
                                case 5: wire[12]=32; break;
                            }
                            return;
                        }
                        if(frame>=1800 || frame%60>=6 || (!allMenus && seat<4))return;
                        switch(frame/60){
                            case 20: wire[13]=1; break; // Select
                            case >=21 and <=25: wire[12]=8; break; // R1 through Skills
                            case 26: wire[12]=4; break; // L1
                            case 27: wire[12]=32; break; // Circle
                            case 28: case 29: wire[13]=8; break; // Start
                        }
                        return;
                    }
                    if(expandedGame){
                        // After the campaign starts, move the two characters
                        // sharing native record 3 in different directions.
                        wire[12]=wire[13]=0;
                        if((duel || nativeGate) && battleground){
                            // Stagger Start so no two votes overlap, including P5-P8.
                            int voteAt=120+seat*8;
                            if(frame>=voteAt && frame<voteAt+6)wire[13]=8;
                            if(duel && seat==4){
                                if(frame>=260 && frame%25<6)wire[12]=64;
                            }
                            return;
                        }
                        if(dialogueReplay && seat==0 && frame>=1200){
                            // Let all movement and equipment probes finish before
                            // Firiona freezes the party during her conversation.
                            frame-=1200;
                            if(frame>=60 && frame<108){wire[29]=148;wire[28]=90;}
                            if(frame>=135 && frame<580 && frame%45<6)wire[12]=128;
                            if(frame>=600 && frame<1450 && frame%24<6)wire[12]=64;
                        }
                        if(seat==3 && frame>=360 && frame<390)wire[28]=160;
                        if(seat==4 && frame>=450 && frame<480)wire[29]=96;
                        if(seat>=5 && frame>=500+40*(seat-5) && frame<530+40*(seat-5))
                            wire[seat==6?29:28]=(byte)(seat==5?96:160);
                        return;
                    }
                    if(equipReplay && frame>=1050){
                        wire[12]=wire[13]=0;
                        if(seat==0){
                            if(frame>=1200 && frame<1206)wire[13]=1;
                            if(frame>=1800 && frame<1806)wire[12]=32;
                        }
                        return;
                    }
                    if(transferTarget!=null){
                        // Same Square interaction as the offline exit replay.
                        wire[12]=(byte)(seat==0 && frame>=700 && frame<1600 && frame%60<6 ? 128 : 0);
                        wire[13]=0;
                        return;
                    }
                    // Some staged hub saves still have their first-visit cinematic.
                    if(skipIntro && frame>=500 && frame<506){
                        wire[12]=0;
                        wire[13]=8;
                        return;
                    }
                    if(nativeCon && worldFixture!=null && Environment.GetEnvironmentVariable("RTA_DISC_DROP")=="1"){
                        wire[12]=wire[13]=0;
                        if(seat==0 && frame>=1340 && frame<1410)wire[28]=160;
                        if(seat==0 && frame>=1410 && frame<1550)wire[28]=96;
                        if(seat==0 && frame>=1550 && frame<1620)wire[28]=160;
                        if(seat==0 && frame>=1370 && frame<1670 && frame%25<6)wire[12]=128;
                        if(seat==0 && frame>=1830 && frame<2250 && frame%60<6)wire[12]=64;
                        return;
                    }
                    // Direct restores can start the first area without a tick wrap.
                    if(area>0 || (worldFixture!=null && conSave && frame>=1050)){
                        if(Environment.GetEnvironmentVariable("RTA_DISC_NOVA")=="1" && frame>=1750 && frame<2050){
                            wire[12]=(byte)(frame%120<36?32:0);
                            wire[13]=0;
                            return;
                        }
                        if(travel){
                            // The lobby retries Cross until all seats are ready.
                            // Do not mix those host-only presses into the scripted encounter.
                            wire[12]=wire[13]=0;
                            if(area==2 && frame>=120 && frame<126)wire[13]=8;
                            if(area==2 && frame>=240+approach && frame<390+approach)wire[29]=145;
                            if(area==2){
                                // Approach the chest to the right of the checkpoint.
                                if(frame>=310+approach && frame<395+approach)wire[28]=96;
                                if(frame>=230 && frame%25<6 && (seat==0 || frame<365))wire[12]=64;
                                if(chestRoute && frame>=875 && frame<1100 && seat==0)wire[12]=frame%20<8?(byte)128:(byte)0;
                                if(frame>=380 && seat==1){
                                    if(frame%16<6)wire[12]=128;
                                    if(frame>=475 && frame<515)wire[28]=148;
                                    if(frame>=515 && frame<595)wire[28]=108;
                                    if(frame>=595 && frame<635)wire[28]=148;
                                }
                            }
                            return;
                        }
                        if(args.Contains("--item-collection") || Environment.GetEnvironmentVariable("RTA_DISC_DROP")=="1"){
                            if(seat==1)return;
                            // Walk back from Firiona to the guest's side of the platform.
                            if(frame>=1120 && frame<1190){wire[28]=152;wire[29]=83;}
                            if(frame>=1400 && frame<1450)wire[28]=112;
                            if(frame>=1450 && frame<1540)wire[28]=144;
                            if(frame>=1370 && frame<1670 && frame%25<6)wire[12]=128;
                            if(frame>=1050)return;
                        }
                        if(frame>=1050 && Environment.GetEnvironmentVariable("RTA_DISC_MENU")=="1"){
                            if(seat==1 && frame>=1200 && frame<1206)wire[13]=1;
                            if(seat==1 && frame>=1510 && frame<1516)wire[12]=32;
                            if(!busyGuest || (seat==1 && frame<1550))return;
                        }
                        if(frame>=1050 && Environment.GetEnvironmentVariable("RTA_DISC_BROWSER")=="1"){
                            wire[12]=wire[13]=0;
                            return;
                        }
                        // Left stick residual, after the neutral predictor.
                        if(frame>=60 && frame<(seat==speaker?108:96)){
                            if(seat==speaker){
                                // Firiona is up and right in the starting camera.
                                wire[29]=148;
                                wire[28]=90;
                            }
                            else wire[28]=161;
                        }
                        if(seat==speaker && frame>=135 && frame<580 && frame%45<6)wire[12]=128;
                        if(seat==speaker && frame>=600 && frame<1450 && frame%34<6)wire[12]=64;
                        if(seat==speaker && frame>=1510 && frame<1580)wire[29]=108;
                        return;
                    }
                    // Campaign launch must require no confirmations after Start Game.
                    wire[12]=wire[13]=0;
                    if(arena>0 && seat==0 && frame>=88 && frame%100>=88 && frame%100<94)wire[12]=64;
                };
                var proc = Process.Start(p)!;
                if(expandedGame)Console.WriteLine($"Controller process {proc.Id}, screenshots frames{i}");
                async Task<string> ReadGameLog()
                {
                    var output = new System.Text.StringBuilder();
                    while(await proc.StandardError.ReadLineAsync() is string line)
                    {
                        output.AppendLine(line);
                        if(smallWrite && line.StartsWith("[mc] card file written:",StringComparison.Ordinal) &&
                           link.TestSlot>=0 && firstPrivateSave[link.TestSlot]==null){
                            var path=proc.StartInfo.Environment["RTA_SAVES"]!;
                            firstPrivateSave[link.TestSlot]=File.ReadAllText(Path.Combine(path,"current")).Trim();
                        }
                        if(expandedGame && crashGuest && !desyncGuest && link.TestSlot==crashSeat-1 && line.Contains("disc scheduler return 600 ")){
                            Console.WriteLine($"Force quitting P{crashSeat}");
                            proc.Kill();
                        }
                        if(trioExit && crashGuest && !desyncGuest && link.TestSlot==1 && line.Contains(
                           smallWrite && nativeCon ? "disc scheduler return 1800 " : "disc scheduler return 1500 ")){
                            Console.WriteLine("Force quitting P2");
                            proc.Kill();
                        }
                        if(trioExit && crashGuest && link.TestSlot==0 && line.Contains(
                           smallWrite && nativeCon ? "disc scheduler return 4200 " : "disc scheduler return 3600 ")){
                            Console.WriteLine("Force quitting host");
                            proc.Kill();
                        }
                        if(expandedGame && (line.Contains("native camera") || line.Contains("five ") || line.Contains("bridge rejected") || line.Contains("P5 strike") ||
                            line.Contains("native reward") || line.Contains("received damage=")))
                            Console.WriteLine($"[PID {proc.Id}] {line}");
                        if((scaled!=null || nativeCon || universalImport || worldFixture!=null || smallWrite) && (line.StartsWith("[worlds]") || line.StartsWith("[room]") || line.StartsWith("[campaign]") ||
                            line.Contains("library",StringComparison.OrdinalIgnoreCase) ||
                            line.StartsWith("[mc]") || line.Contains("Error:")))
                            Console.WriteLine($"[P{link.TestSlot+1}] {line}");
                        if(lateGuest && line.Contains("lobby selected mode 3 players 1"))
                            modeSelected.TrySetResult();
                        if(line.Contains("lobby ") || line.Contains("campaign browser") || line.Contains("halt"))Console.WriteLine(line);
                        if(line.StartsWith("[skills]") || line.StartsWith("[pets]"))Console.WriteLine($"[P{link.TestSlot+1}] {line}");
                        if(discLoop && (line.Contains("[room] gameplay ") || line.Contains("disc weapon rolls") || line.Contains("disc browser") || line.Contains("private save") || line.Contains("disc shop") || line.Contains("unsupported disc") || line.Contains("disc checksum mismatch") ||
                           line.Contains("controller error") || line.Contains("disc scheduler invalid")))
                            Console.WriteLine($"[P{link.TestSlot+1}] {line}");
                    }
                    return output.ToString();
                }
                games.Add((proc, link, ReadGameLog()));
                if(i==0 && waitForLobby)await WaitForLocalClients();
                else if(i==0)await Wait(() => link.CurrentCode > 0);
                // Reserve P5 for the duel class. The varied roster also needs
                // deterministic P6-P8 model order when loading shared assets.
                if(expandedGame && (i==3 || i==4 || (varied && i>=5)) && i<count-1)
                    await WaitForLocalClients();
                if(waitForLobby && i==count-1){
                    await WaitForLocalClients();
                    joinedClients.SetResult();
                }
                if(i==0 && lateGuest)await modeSelected.Task.WaitAsync(TimeSpan.FromMinutes(3));
            }
            using var metrics=soak>0 || args.Contains("--profile")
                ? new StressMetrics(games.Select(g=>g.proc),saves,()=>Interlocked.Read(ref OnlineRoom.TestWireBytes)) : null;
            var completed = 0;
            var verifiedSlots = new HashSet<int>();
            byte[]? importedCharacter = null;
            static void VerifyImport(byte[]? packet,byte[]? saved,int slot){
                if(packet==null || saved==null || packet.Length!=saved.Length)
                    throw new Exception("Missing imported character or source record");
                // Disc character packets start with four reserved bytes. A zero byte
                // is followed by the number of additional zeros in the run.
                var decoded=new byte[saved.Length];
                int input=4,output=0;
                while(output<decoded.Length){
                    if(input>=packet.Length)throw new Exception("Truncated character record");
                    byte value=packet[input++];
                    decoded[output++]=value;
                    if(value==0){
                        if(input>=packet.Length)throw new Exception("Truncated character zero run");
                        output+=packet[input++];
                    }
                }
                if(output!=decoded.Length || packet.AsSpan(input).ContainsAnyExcept((byte)0))
                    throw new Exception("Invalid character packet length or padding");
                if(!decoded.AsSpan().SequenceEqual(saved)){
                    var changed=Enumerable.Range(0,saved.Length).Where(i=>saved[i]!=decoded[i]).ToArray();
                    throw new Exception($"Imported character differs on P{slot+1} at {changed.Length} bytes: "+
                        string.Join(", ",changed.Take(20).Select(i=>i.ToString("x"))));
                }
                Console.WriteLine($"P{slot+1} matched all {saved.Length} imported character bytes at level {saved[88]}");
            }
            string? controllerDigest = null, merchantDigest = null, gameplayResults = null;
            var discChecks = new Dictionary<int,string>();
            foreach (var game in games)
            {
                await game.proc.WaitForExitAsync().WaitAsync(TimeSpan.FromMinutes(6+soak*2));
                var log = await game.log;
                File.WriteAllText(Path.Combine(saves,$"client-{game.proc.Id}.log"),log);
                if(authorityReplay){
                    uint last=game.link.TestAuthoritySerial,hostLast=games[0].link.TestAuthoritySerial;
                    Console.WriteLine($"[stress] final authority P{game.link.TestSlot+1} {last}/{hostLast}");
                    // Guests run a few extra display frames after P1 exits. A
                    // lost link then is expected. An earlier loss is a failure.
                    if(last==0 || last+4<hostLast || (game.link.TestSlot==0 && log.Contains("authority rejected")))
                        throw new Exception($"Authority stream ended early on P{game.link.TestSlot+1} at {last}/{hostLast}");
                }
                Console.WriteLine(string.Join("\n", log.Split('\n').Where(l => l.StartsWith("[room]") || l.StartsWith("[skills] cast"))));
                if(launcherDefaults && Eu(0)!=Eu(1) &&
                   (!log.Contains("US 2.00 simulation negotiated") ||
                    log.Contains("disc checksum mismatch") ||
                    log.Split('\n').Any(line=>line.Contains("character check mismatch mask ") &&
                        !line.TrimEnd().EndsWith("mask 0"))))
                    throw new Exception("Mixed simulation was not negotiated or diverged");
                if(verifyGameplay){
                    var results=string.Join("\n",log.Split('\n').Where(line=>line.StartsWith("[room] gameplay ")));
                    gameplayResults??=results;
                    if(results!=gameplayResults)throw new Exception("Gameplay results differ between peers");
                    string[] expected=loadCampaign
                        ? ["area blood1 Dawnstrike 203/1000"]
                        : ["area hub Dawnstrike 0/1000", "gear verified damage ",
                           "start gold 500 items 7", "purchase Dawnstrike gold 363 items 8",
                           "resale gold 376 items 7", "starting tonic count 2",
                           "tonic verified count 2 -> 1 hp 1 -> "];
                    foreach(string check in expected)
                        if(!log.Contains("[room] gameplay "+check))
                            throw new Exception($"Missing gameplay result on P{game.link.TestSlot+1} for {check}");
                }
                if(args.Contains("--item-collection")){
                    foreach(var weapon in new[]{"Briar","Emberfang","Frostbite",
                                                "Rimewood","Stormcleaver","Sunbrand",
                                                "Brightstone","Dawnstrike","Moon Charm","Rose Tonic",
                                                "Wardens Boots","Wardens Coat","Wardens Guard"})
                        if(!log.Contains($"disc weapon P2 {weapon} verified"))
                            throw new Exception($"Missing or damaged imported weapon {weapon}");
                    if(!log.Contains("disc guest equipment stamina 28 -> 34 dexterity 24 -> 26"))
                        throw new Exception("Missing imported Warden bonus or boot stat");
                    var stock=log.Split('\n').Where(line=>line.StartsWith("[room] disc shop verified ")).ToArray();
                    foreach(var title in new[]{"Emberfang","Brightstone","Dawnstrike","Moon Charm","Rose Tonic",
                                               "Wardens Boots","Wardens Coat","Wardens Guard"})
                        if(!stock.Any(line=>line.StartsWith($"[room] disc shop verified {title} slot ")))
                            throw new Exception($"Missing shop offer {title}");
                    if(stock.Length==0 || !log.Contains("disc shop RTA_SHOPS_V3 hub weapon stock "))
                        throw new Exception("Missing hub shop offer");
                    var signature=string.Join("\n",stock);
                    merchantDigest??=signature;
                    if(merchantDigest!=signature)throw new Exception("Shop slots or weapon data diverged");
                    if(!log.Contains("disc weapon after pickup P1 Emberfang") ||
                       log.Contains("disc weapon after pickup P2 Emberfang"))
                        throw new Exception("Emberfang did not transfer from guest to host");
                    if(!log.Contains("disc weapon rolls verified"))
                        throw new Exception("Missing merchant or loot variants");
                }
            }
            if(expandedGame){
                bool travel=Environment.GetEnvironmentVariable("RTA_DISC_TRAVEL")=="1";
                var host=games[0].link;
                if(host.TestSlot!=0 || host.TestSession==Guid.Empty ||
                    !games.Select(g=>g.link.TestSlot).Order().SequenceEqual(Enumerable.Range(0,count)))
                    throw new Exception("Did not assign independent party slots");
                var checkpoints=host.TestFiveFrames.Where(pair=>pair.Key.tick==1200).Select(pair=>pair.Key.revision).ToArray();
                if(checkpoints.Length==0)throw new Exception("No synchronized party frames through tick 1200");
                int revision=checkpoints.Where(id=>id>0).Min();
                string? nativeWorld=null, rescue=null;
                string[]? commonWorld=null;
                var savedPositions=new HashSet<(float,float,float)>();
                bool ValidSamples(int n)=>nativeGate?n>=2:wipe?n>=1:n==(travel?2:1);
                foreach(var game in games){
                    var log=await game.log;
                    var link=game.link;
                    int me=link.TestSlot+1,remote=me>=5?4:5;
                    if(expandedGame && url.IsLoopback && !args.Contains("--service") &&
                       Environment.GetEnvironmentVariable("RTA_DISC_CHAT")=="1")
                        for(int sender=1;sender<=count;sender++)
                            if(!log.Contains((sender<5?"party":"extra")+$" chat delivered 121 P{sender}"))
                                throw new Exception($"Missing chat from P{sender} on P{me}");
                    if(nativeWrite && (!crashGuest || me!=crashSeat)){
                        var signal=me==1?"host checkpoint requested":$"guest checkpoint started P{me}";
                        if(log.Split(signal).Length!=2 || log.Contains("private save P") || log.Contains("folder save failed"))
                            throw new Exception($"Expected a single automatic checkpoint on P{me}");
                        string path=game.proc.StartInfo.Environment["RTA_SAVES"]!;
                        if(!File.Exists(Path.Combine(path,"current")))
                            throw new Exception($"P{me} did not publish a Universal Save in {path}");
                        var generation=File.ReadAllText(Path.Combine(path,"current")).Trim();
                        if(generation==game.proc.StartInfo.Environment["RTA_LIBRARY_BASE"])
                            throw new Exception($"P{me} retained only the warmup generation");
                        if(generation.Length!=19 || !generation.All(char.IsAsciiDigit))throw new Exception("Invalid save generation");
                        using var saved=System.Text.Json.JsonDocument.Parse(File.ReadAllText(Path.Combine(path,generation,"library.json")));
                        var owner=saved.RootElement.GetProperty("native_write");
                        var run=saved.RootElement.GetProperty("runs").EnumerateObject().Single().Value;
                        var members=run.GetProperty("party");
                        var world=run.GetProperty("world").GetBytesFromBase64();
                        // The 14 bytes immediately before the hero are yaw + XYZ.
                        // The new-campaign fixture spawns each extra on a distinct tile.
                        if(me>=4){
                            float x=BitConverter.ToSingle(world,0x322),y=BitConverter.ToSingle(world,0x326),
                                  z=BitConverter.ToSingle(world,0x32a);
                            if(!float.IsFinite(x+y+z) || !savedPositions.Add((x,y,z)))
                                throw new Exception($"Missing independent checkpoint on P{me}: {x}, {y}, {z}");
                        }
                        if(owner.GetProperty("binding")[2].GetInt32()!=me ||
                           owner.GetProperty("binding")[3].GetBoolean()!=nativeCon ||
                           saved.RootElement.GetProperty("heroes").EnumerateObject().Count()!=1 ||
                           (me>=5 && !log.Split('\n').Any(l=>l.Contains($"native save snapshot P{me} ") && l.Contains("valid=1"))) ||
                           members.GetArrayLength()!=1 ||
                           members[0].GetString()!=owner.GetProperty("hero").GetString() ||
                           !log.Contains($"[mc] native owner P{me} "))throw new Exception($"Wrong owner P{me}");
                    }
                    else if(nativeWrite){
                        var path=game.proc.StartInfo.Environment["RTA_SAVES"]!;
                        if(File.ReadAllText(Path.Combine(path,"current")).Trim()!=game.proc.StartInfo.Environment["RTA_LIBRARY_BASE"])
                            throw new Exception($"Lost player P{me} wrote a save");
                    }
                    if(authorityReplay)VerifyAuthority(log,me,duel);
                    if(expandedGame && crashGuest){
                        if(desyncGuest && me==1 && !log.Contains($"isolating P{crashSeat} checksum tick="))
                            throw new Exception("Missing host checksum isolation");
                        if(me==crashSeat){
                            if((desyncGuest ? !log.Contains("connection ended at input") : game.proc.ExitCode==0) ||
                               !log.Contains("disc scheduler return 600 "))
                                throw new Exception("Expanded guest was not disconnected");
                            continue;
                        }
                        if(!log.Contains($"parked guest P{crashSeat} ") || !log.Contains($"mask={1<<(crashSeat-1):x} saves=pending") ||
                           !log.Contains($"[room] survivor saves verified P{me} ") || !log.Contains("disc world 2100 ") ||
                           !log.Contains($"heap verified P{me} tick=2100 ") || log.Contains("heap invalid") ||
                           log.Contains("disc checksum mismatch") || log.Contains("native wait ") ||
                           log.Contains("recovered animation wrap") || game.proc.ExitCode!=0)
                            throw new Exception($"P{me} failed to continue after losing P{crashSeat}");
                        var world=log.Split('\n').Last(line=>line.StartsWith("[room] disc world 2100 "));
                        nativeWorld??=world;
                        if(world!=nativeWorld)throw new Exception($"P{me} diverged after P{crashSeat} disconnected");
                        continue;
                    }
                    {
                        // Every simulation reports the same ordered series, even when
                        // an area restarts at tick zero. Compare the shared prefix
                        // because individual frame limits end the run asynchronously.
                        var samples=log.Split('\n').Where(s=>s.StartsWith("[room] disc world ")).ToArray();
                        if(samples.Length<4 || !log.Contains($"heap verified P{me} tick=300 ") ||
                           log.Contains("heap invalid") || log.Contains("native wait ") ||
                           !log.Contains($"disc checks verified {300*(count-1)} tick "))
                            throw new Exception($"P{me} stalled or missed world, heap or checksum coverage");
                        if(soak>0 && (paced.Elapsed<TimeSpan.FromMinutes(soak) ||
                           !log.Contains($"heap verified P{me} tick={1200+soakTicks} ") ||
                           !log.Contains($"disc world {1200+soakTicks} ")))
                            throw new Exception($"P{me} did not complete {soak} minutes of synchronized play");
                        if(wipe && (!log.Contains($"native wipe down={count}") ||
                           !log.Contains($"native wipe recovered={count} stable=300")))
                            throw new Exception($"P{me} did not recover the entire party after a wipe");
                        if(interaction)for(int seat=1;seat<=count;seat++)
                            if(!log.Contains($"native shop P{seat} buy=1 sale=1 isolated=1") ||
                               !log.Contains($"native concurrent P{seat} changed={count-1} restored={count-1}"))
                                throw new Exception($"P{me} missed concurrent inventory and shop replay for P{seat}");
                        if(menuReplay)VerifyMenus(log,me);
                        commonWorld??=samples;
                        for(int sample=0;sample<Math.Min(samples.Length,commonWorld.Length);sample++)
                            if(samples[sample]!=commonWorld[sample])
                                throw new Exception($"P{me} world sample {sample} differs: {samples[sample]} vs {commonWorld[sample]}");
                        if(samples.Length>commonWorld.Length)commonWorld=samples;
                        if(worldFixture!=null && me==1){
                            var copy=game.proc.StartInfo.Environment["RTA_LOBBY_LIBRARY"]!;
                            string version=File.ReadAllText(Path.Combine(worldFixture,"current")).Trim();
                            if(File.ReadAllText(Path.Combine(copy,"current")).Trim()!=version ||
                               Directory.GetDirectories(copy).Length!=1 ||
                               Directory.GetFiles(Path.Combine(worldFixture,version)).Any(file=>
                                   !File.ReadAllBytes(file).SequenceEqual(File.ReadAllBytes(Path.Combine(copy,version,Path.GetFileName(file))))))
                                throw new Exception("Read-only lobby modified its world library");
                        }
                        if(me>=5){
                            var views=log.Split('\n').Where(line=>line.StartsWith($"[room] native camera P{me} tick=600 ")).ToArray();
                            if(!ValidSamples(views.Length) || views.Any(line=>!line.Contains(" view=1 ") ||
                               line.Split("owner=")[1].Split(' ')[0]!=line.Split("clone=")[1].Trim()))
                                throw new Exception($"Local camera follow failed on P{me}");
                        }
                        for(int seat=5;seat<=count;seat++){
                            var other=seat==me?4:seat;
                            if(!log.Contains($"P{other} appearance race=") ||
                               !log.Contains($"five native P{seat} tick=1200 updates=1199 "))
                                throw new Exception($"P{me} missing appearance P{other} or actor P{seat}");
                        }
                        if(nativeCon && (!log.Contains("native CON commit ") ||
                            !log.Contains($"edition {game.proc.StartInfo.Environment["RTA_CON_PROFILE"]} protocol ") ||
                            !log.Contains("[campaign] Kelethin assets ready")))throw new Exception($"P{me} missing CON commit");
                        if(duel){
                            var world=log.Split('\n').LastOrDefault(line=>line.StartsWith("[room] disc world 2100 "));
                            var kills=log.Split('\n').Count(line=>line.StartsWith("[room] native reward P5 killer=4 xp="));
                            if(world==null || kills==0 || !world.Contains($" awards {count*kills} ") ||
                               !log.Contains("native P5 received damage=") || !log.Split('\n').Any(line=>line.StartsWith("[room] native target enemy=") && line.Contains(" P5 actor=")))
                                throw new Exception($"Incomplete native combat on P{me}: {world}");
                            nativeWorld??=world;
                            if(world!=nativeWorld)throw new Exception($"P{me} native combat diverged: {nativeWorld} vs {world}");
                        }
                        (float x,float y) NativePosition(int tick){
                            string marker=$"five native P5 tick={tick} updates={tick-1} ";
                            var matches=log.Split('\n').Where(s=>s.Contains(marker)).ToArray();
                            if(!ValidSamples(matches.Length))throw new Exception($"Missing native update {marker} on P{me}");
                            var line=matches[0];
                            var fields=line.Split(" xy=")[1].Split(' ')[0].Split(',');
                            var culture=System.Globalization.CultureInfo.InvariantCulture;
                            float x=float.Parse(fields[0],culture),y=float.Parse(fields[1],culture);
                            if(!float.IsFinite(x+y))throw new Exception("Invalid native position");
                            return (x,y);
                        }
                        static float Distance((float x,float y) a,(float x,float y) b)=>
                            MathF.Sqrt(MathF.Pow(a.x-b.x,2)+MathF.Pow(a.y-b.y,2));
                        var start=NativePosition(300);
                        var first=NativePosition(375);
                        var moving=NativePosition(465);
                        var second=NativePosition(600);
                        var end=NativePosition(1200);
                        if(log.Contains("five native stopped") || Distance(second,end)>1 ||
                           Distance(second,Position(4,600))>1 ||
                           Distance(first,start)>1 || Distance(moving,first)<5)
                            throw new Exception($"Wrong native movement on P{me} for P{remote}: {start}, {first}, {second}, {end}");
                    }
                    {
                        var checks=log.Split('\n').Where(line=>line.StartsWith("[room] character check mismatch mask ")).ToArray();
                        if(checks.Length==0 || checks.Any(line=>!line.TrimEnd().EndsWith(" mask 0")))
                            throw new Exception($"Missing or divergent native character checks on P{me}");
                        var inventory=log.Split('\n').Where(line=>line.StartsWith("[room] five native inventory P5 "));
                        if(!inventory.Any(line=>line.Contains("type=2 ") && line.Contains("worn=4 -> 3 ")) ||
                           !inventory.Any(line=>line.Contains("type=1 ") && line.Contains("worn=3 -> 4 ")) ||
                           !log.Contains("five native skill P5 remaining 0 rank 1"))
                            throw new Exception($"Missing native equipment or skill changes on P{me}");
                        for(int slot=6;slot<=count;slot++){
                            if(!log.Contains($"five native skill P{slot} remaining 0 rank 1") ||
                               !log.Contains($"five native inventory P{slot} type=1 ") ||
                               !log.Contains($"five native inventory P{slot} type=2 "))
                                throw new Exception($"P{me} missing equipment or skill changes from P{slot}");
                        }
                        if(nativeShop)
                            for(int seat=4;seat<=count;seat++)
                                if(!log.Contains($"native shop P{seat} buy=1 sale=1 isolated=1"))
                                    throw new Exception($"P{me} missing merchant verification for P{seat}");
                        if(varied && (!log.Contains("sizing shared equipment race=2 next=11 P5") ||
                           !log.Contains("five native assets P6 race=10") || !log.Contains("five native assets P7 race=0") ||
                           !log.Contains("five native assets P8 race=8")))
                            throw new Exception($"P{me} missed the varied P4-P8 roster");
                        if(expandedGame && log.Contains("recovered animation wrap"))
                            throw new Exception($"P{me} needed animation clock recovery");
                        if(mixedClasses && !varied && (!log.Contains("sizing shared equipment") ||
                           !log.Contains("five native assets P5 race=1")))
                            throw new Exception($"P{me} missing mixed equipment coverage");
                        if(dialogueReplay){
                            if(!log.Contains("P1 channel 2 type 0") || !log.Contains("P1 channel 2 type 1") ||
                               !log.Contains("synchronized 2400 inputs") || log.Contains("native inventory rejected"))
                                throw new Exception($"P{me} did not finish the Firiona skip replay");
                            for(int seat=1;seat<=count;seat++)
                                foreach(int kind in new[]{4,3})
                                    if(!log.Contains(seat<=4?$"P{seat} channel 2 type {kind}":$"dialogue ack P{seat} type={kind}"))
                                        throw new Exception($"P{me} missing dialogue acknowledgement {kind} from P{seat}");
                        }
                        if(nativeGate && (!log.Contains($"native gate replay P{count} outbound tick=2200") ||
                           !log.Contains($"host scene tick={120+8*(count-1)} event=3 value=1") ||
                           !log.Contains($"native gate replay P{count} return tick=400") ||
                           !log.Contains($"native gate replay P{count} arrived tick=100 anchors={count-4}") ||
                           log.Split("resumed area c4baac02").Length<3))
                            throw new Exception($"P{me} did not complete the gate round trip");
                        if(nativeRevive){
                            // Combat continues after the scripted death and can kill P5 again.
                            var pulse=string.Join(" | ",log.Split('\n').Where(line=>
                                line.StartsWith("[room] shared rescue tick=") && line.TrimEnd().EndsWith($" P{victimSeat}")));
                            rescue??=pulse;
                            if(pulse.Length==0 || pulse!=rescue)
                                throw new Exception($"P{me} disagreed on checkpoint or revival tick: {pulse} vs {rescue}");
                        }
                        if(nativeRevive && (!log.Contains($"native revive replay P{victimSeat} tick=850 down=1") ||
                           !log.Contains("native rescue point=") || !log.Contains($"native checkpoint revived P{victimSeat} actor=") ||
                           !log.Contains($"native revive replay P{victimSeat} tick=1250 down=0")))
                            throw new Exception($"P{me} missing death or checkpoint revival for P{victimSeat}");
                        if(nativeLoot){
                            for(int seat=4;seat<=count;seat++)
                                if(!log.Contains($"native loot P{seat} shared=0 despawn=3 verified=1"))
                                    throw new Exception($"P{me} missing private loot verification for P{seat}");
                            if(!log.Contains($"native loot P{count} shared=1 despawn=3 verified=1"))
                                throw new Exception($"P{me} missing shared loot verification");
                        }
                    }
                    if(duel && (!log.Contains("[room] native P5 strike enemy=") || log.Contains("P5 unmatched strike")))
                        throw new Exception($"Missing P5 strike or party kill rewards on P{me}");
                    if(game.proc.ExitCode!=0 || link.TestSession!=host.TestSession ||
                       !log.Contains($"lobby requested=8 capacity=8 seat=P{me}") ||
                       !log.Contains($"lobby installed {count} characters mode {(worldFixture!=null?1:0)}") ||
                       (worldFixture!=null && (!log.Contains("disc restored campaign ") ||
                         (me==1 && !log.Contains("[room] lobby world ")))) ||
                       !log.Contains($"five seats P{me} native={Math.Min(me,4)} remote=P{remote}") ||
                       !log.Contains($"five snapshot P{me} sees P{remote}") ||
                       !log.Contains($"P{remote} appearance race=") ||
                       (travel && !log.Contains("resumed area c4baac02")) ||
                       (me==5 && (!log.Contains("five P5 equipment request tick=700 return=100000") ||
                                  !log.Contains("five P5 equipment request tick=970 return=100000"))) ||
                       log.Contains("disc checksum mismatch") || log.Contains("five input mismatch") ||
                       log.Contains("divergent character mask") ||
                       log.Contains("native controller error"))
                        throw new Exception($"Expanded game failed on P{me}");
                    for(int i=0;i<count;i++)
                        if(link.TestCharacters[i] is not byte[] row || host.TestCharacters[i] is not byte[] expected || !row.SequenceEqual(expected))
                            throw new Exception($"P{me} missing P{i+1}'s character");
                    foreach(int at in new[]{300,370,460,600,900,1200}){
                        if(!host.TestFiveFrames.TryGetValue((revision,at),out var expected) ||
                           !link.TestFiveFrames.TryGetValue((revision,at),out var actual) ||
                           !actual.SequenceEqual(expected) || Enumerable.Range(0,count).Any(i=>actual[i*370+8]!=0xf0+i))
                            throw new Exception($"Different controller or actor data on P{me} at tick {at}");
                    }
                    Console.WriteLine($"Verified live {(nativeCon?"CON":"RTA")} P{me}, remote P{remote}, {count} characters and shared frames through tick 1200");
                }
                if(host.TestCharacters[3]!.SequenceEqual(host.TestCharacters[4]!) ||
                   host.TestClasses[3]==host.TestClasses[4] || host.TestClasses.Take(count).Contains((byte)0) ||
                   games.Any(g=>!g.link.TestClasses.SequenceEqual(host.TestClasses)))
                    throw new Exception("P4 and P5 did not receive independent classes");
                if(expandedGame && crashGuest){
                    if(nativeWorld==null)throw new Exception("Missing survivor world");
                    Console.WriteLine($"Verified {count-1} survivors after losing P{crashSeat}: {nativeWorld}");
                    artifacts.Passed=true;
                    return;
                }
                // Compare the positions actually returned by the two game
                // processes, not just the controller requests injected above.
                (float x,float y) Position(int slot,int at){
                    var packet=host.TestFiveFrames[(revision,at)];
                    int start=370*slot+178;
                    return (BitConverter.ToSingle(packet,start),BitConverter.ToSingle(packet,start+4));
                }
                for(int seat=5;seat<count;seat++){
                    var before=Position(seat,300);
                    var afterMove=Position(seat,900);
                    if(!float.IsFinite(before.x+before.y+afterMove.x+afterMove.y) ||
                       MathF.Abs(before.x-afterMove.x)+MathF.Abs(before.y-afterMove.y)<5)
                        throw new Exception($"P{seat+1} failed to move {before} -> {afterMove}");
                    Console.WriteLine($"P{seat+1} moved from {before} to {afterMove}");
                }
                var a=Position(3,600);
                var b=Position(4,600);
                var spawn4=Position(3,300);
                var spawn5=Position(4,300);
                if(!float.IsFinite(spawn4.x+spawn4.y+spawn5.x+spawn5.y) ||
                   MathF.Pow(spawn4.x-spawn5.x,2)+MathF.Pow(spawn4.y-spawn5.y,2)<32*32)
                    throw new Exception($"Overlapping P4/P5 spawn before input: {spawn4} / {spawn5}");
                if(a==b || a==Position(3,300) || b==Position(4,300) ||
                   !float.IsFinite(a.x+a.y+b.x+b.y))
                    throw new Exception("The fourth and fifth hero did not move independently");
                Console.WriteLine($"P4 moved to {a} and P5 to {b}");
                File.WriteAllBytes(Path.Combine(saves,"party.bin"),host.TestCharacters.Take(count).SelectMany(row=>row!).ToArray());
                if(travel){
                    int second=nativeGate?checkpoints.Where(id=>id>revision).DefaultIfEmpty(0).Min():checkpoints.Max();
                    if(second<=revision || !host.TestFiveFrames.TryGetValue((second,2100),out var after) ||
                       games.Any(g=>!g.link.TestFiveFrames.TryGetValue((second,2100),out var frame) ||
                                    !frame.SequenceEqual(after)))
                        throw new Exception("Missing or mismatched party frames after travel");
                    revision=second;
                    var p4=Position(3,2100);
                    var p5=Position(4,2100);
                    Console.WriteLine($"After travel P4 at {p4}, P5 at {p5}");
                    if(p4==p5 || !float.IsFinite(p4.x+p4.y+p5.x+p5.y))
                        throw new Exception("P4 and P5 overlapped after travel");
                }
                artifacts.Passed=true;
                return;
            }
            if(count==1){
                var host=games[0];
                var log=await host.log;
                if(host.proc.ExitCode!=0 || host.link.TestSession==Guid.Empty ||
                   !log.Contains("lobby installed 1 characters") || !log.Contains("resumed area ") ||
                   !log.Contains("disc scheduler return 600 ") || log.Contains("connection ended"))
                    throw new Exception("One-player campaign failed");
                if(loadCampaign && (expectedLoad==null || !log.Contains(expectedLoad)))
                    throw new Exception("Solo campaign did not restore the selected world");
                if(log.Contains("local solo start confirmed")!=(legacyRoom!=null))
                    throw new Exception("Unexpected solo start path");
                Console.WriteLine(legacyRoom==null?"Online host-only campaign verified":"Confirmed offline fallback verified");
                artifacts.Passed = true;
                return;
            }
            string talker=Environment.GetEnvironmentVariable("RTA_DISC_GUEST")=="1"?"P2":"P1";
            string? worldTrace=null, confirmedControls=null, leaderDialogue=null;
            string VerifyWorld(string areaLog)
            {
                // The hub has no combat actors. Compare counters and RNG even there.
                var lines=areaLog.Split('\n');
                var trace=lines.First(l=>l.StartsWith("[room] disc world 600 "));
                var scheduler=lines.First(l=>l.StartsWith("[room] disc scheduler return 600 "));
                var signature=trace+scheduler[scheduler.IndexOf(" seed ",StringComparison.Ordinal)..];
                worldTrace??=signature;
                if(signature!=worldTrace)throw new Exception("Loaded worlds differ");
                return trace;
            }
            bool firstMissionDone=leader!=null && (leader[0x4bcd]&2)!=0;
            string resumedHub=firstMissionDone && (leader![0x4c1a]&leader[0x4c1b]&2)!=0
                ? "resumed area a895c97a" : "resumed area e48d64ec";
            foreach (var game in games)
            {
                var log=await game.log;
                if(frameTest){
                    // Concurrent guest processes can join in a different order.
                    // Compare the native seat to the room assignment, never the PID order.
                    int slot = game.link.TestSlot;
                    if(Environment.GetEnvironmentVariable("RTA_DISC_SPEC")=="1" &&
                       (!log.Contains("verified P2 specialization and lockout") ||
                        !log.Contains("disc checks verified 600 ") || log.Contains("unsupported disc command")))
                        throw new Exception($"Specialization synchronization incomplete P{slot+1}");
                    if(equipReplay &&
                       ((slot==1 && !log.Contains("equipment padding ignored P2")) ||
                        !log.Contains($"verified overlapping dialogue input P{slot+1}") ||
                        !log.Contains("equipment identity verified") ||
                        !log.Contains("stable stock identity verified") ||
                        !log.Contains("disc upgrade references verified") ||
                        log.Split('\n').Count(l=>l.TrimEnd().EndsWith("P1 channel 5 type 1"))!=4 ||
                        !log.Contains("disc checks verified 2100 ") || log.Contains("unsupported disc command")))
                        throw new Exception($"Equipment replay incomplete P{slot+1}");
                    if(slot<0 || slot>=count || !verifiedSlots.Add(slot) ||
                       (slot==0)!=(game.proc==games[0].proc) ||
                       !log.Contains($"P{slot+1} of {count}, 0 direct") ||
                       !log.Contains($"native roster {count} local P{slot+1} verified"))
                        throw new Exception($"Incorrect or duplicate room assignment {slot}");
                    if(authorityReplay)VerifyAuthority(log,slot+1,false);
                    if(menuReplay)VerifyMenus(log,slot+1);
                    if(regression && !trioExit){
                        if(game.proc.ExitCode!=0 || game.link.TestSession==Guid.Empty ||
                           game.link.TestSession!=games[0].link.TestSession ||
                           !log.Contains("disc scheduler return 1200 ") ||
                           !log.Contains("disc checks verified 600 tick") ||
                           log.Contains("disc checksum mismatch") || log.Contains("native controller error") ||
                           log.Contains("divergent character mask") || log.Contains("disc scheduler invalid"))
                            throw new Exception($"Small-party synchronization failed on P{slot+1}");
                        if(!nativeCon){
                            Console.WriteLine($"Verified RTA P{slot+1}, {VerifyWorld(log)}");
                            completed++;
                            continue;
                        }
                    }
                    if(worldFixture!=null){
                        if((slot==0 && !log.Contains("[room] lobby world ")) ||
                           log.Contains("folder save failed") || !log.Contains("disc restored campaign ") || !log.Contains("disc checks verified 600 tick") ||
                           log.Contains("disc checksum mismatch"))throw new Exception("Universal lobby load failed");
                        if(!nativeCon){
                            Console.WriteLine($"Verified RTA P{slot+1}, {VerifyWorld(log)}");
                            completed++;
                            continue;
                        }
                    }
                    if(trioExit){
                        if(desyncGuest && slot==0 && !log.Contains("isolating P2 checksum tick="))
                            throw new Exception("Missing host checksum isolation");
                        if(crashGuest && slot==1){
                            if((desyncGuest ? !log.Contains("connection ended at input") : game.proc.ExitCode==0) ||
                               !log.Contains("disc scheduler return 1500 "))throw new Exception("Guest was not disconnected");
                            completed++;
                            continue;
                        }
                        if(crashGuest && (!log.Contains("lost guest P2 exit tick") || (log.Contains("host authority negotiated") && !log.Contains($"[room] survivor saves verified P{slot+1} "))))throw new Exception("Missing crash recovery");
                        if(nativeCon && !log.Contains($"native CON selected P{slot+1} "))throw new Exception("CON was not selected");
                        if(smallWrite){
                            string library=game.proc.StartInfo.Environment["RTA_SAVES"]!;
                            var version=File.ReadAllText(Path.Combine(library,"current")).Trim();
                            var confirmation=$"[mc] {(slot==0?"authority":"native")} P{slot+1} browser confirmed ";
                            int first=log.IndexOf(confirmation,StringComparison.Ordinal);
                            int loss=log.IndexOf("lost guest P2 exit tick",StringComparison.Ordinal);
                            int recovered=log.IndexOf($"survivor saves verified P{slot+1} ",StringComparison.Ordinal);
                            if(first<0 || first>=loss || loss>=recovered ||
                               recovered>=log.LastIndexOf(confirmation,StringComparison.Ordinal) ||
                               log.LastIndexOf("[mc] card file written:",StringComparison.Ordinal)<recovered ||
                               !log.Contains("tick=2400 mode=") || log.Contains("folder save failed") ||
                               version==game.proc.StartInfo.Environment["RTA_LIBRARY_BASE"])
                                throw new Exception($"Missing confirmed save or overwrite on P{slot+1}");
                            using var saved=System.Text.Json.JsonDocument.Parse(File.ReadAllText(Path.Combine(library,version,"library.json")));
                            var hero=saved.RootElement.GetProperty("heroes").EnumerateObject().Single();
                            var entry=saved.RootElement.GetProperty("runs").EnumerateObject().Single();
                            var run=entry.Value;
                            string prior=firstPrivateSave[slot]??throw new Exception("Missing initial save generation");
                            if(slot!=0 && saved.RootElement.GetProperty("native_write").GetProperty("binding")[2].GetInt32()!=slot+1)
                                throw new Exception($"Unverified survivor checkpoint P{slot+1}");
                            using var before=System.Text.Json.JsonDocument.Parse(File.ReadAllText(Path.Combine(library,prior,"library.json")));
                            var record=hero.Value.GetProperty("record").GetBytesFromBase64();
                            if(before.RootElement.GetProperty("runs").EnumerateObject().Single().Name!=entry.Name ||
                               before.RootElement.GetProperty("heroes").EnumerateObject().Single().Name!=hero.Name ||
                               run.GetProperty("party").GetArrayLength()!=1 || run.GetProperty("party")[0].GetString()!=hero.Name ||
                               record[0]!='a'+games.IndexOf(game) || record[1]!=0 ||
                               (nativeCon && run.GetProperty("checkpoint").GetString()!="kelethin"))
                                throw new Exception($"Survivor overwrite changed ownership on P{slot+1}");
                            Console.WriteLine($"Verified isolated overwrite on P{slot+1} after P2 loss");
                        }
                        var firstExit=log.Split('\n').FirstOrDefault(line=>line.Contains(" channel 3 type 6"));
                        if(firstExit?.Contains(" P2 channel 3 type 6")!=true ||
                           log.Contains("disc checksum mismatch") || log.Contains("disc scheduler invalid") ||
                           !log.Contains("P1 channel 3 type 4") ||
                           (crashGuest && slot==0 ? game.proc.ExitCode==0 || !log.Contains("disc scheduler return 3600 ") : game.proc.ExitCode!=0))
                            throw new Exception($"Invalid {count}-player departure on P{slot+1}");
                        if(slot==1){
                            if(!log.Contains("disc exit P2 returning to intro") || log.Contains("connection ended"))
                                throw new Exception("P2 did not exit cleanly");
                        }else{
                            if(!log.Contains($"P{slot+1} retired guests 2 at tick ") ||
                               !log.Contains($"disc scheduler return 3000 tick 3000 -> 3001 pads {count-1} ") ||
                               (slot==0 ? log.Contains("connection ended") :
                                !log.Contains("disconnected guest returning to title")))
                                throw new Exception($"Survivor P{slot+1} did not follow the remaining party");
                        }
                        completed++;
                        continue;
                    }
                    if(nativeCon){
                        if(conSkip){
                            int arrival=log.IndexOf("resumed area 417acdf6",StringComparison.Ordinal);
                            if(arrival<0)throw new Exception("Did not reach Lesser Faydark");
                            var scene=log[arrival..];
                            int verified=scene.IndexOf("disc checks verified 1500 tick 1501",StringComparison.Ordinal);
                            if(verified<0)throw new Exception($"Missing post-skip frames for P{slot+1}");
                            // The guest deliberately outlives the host's frame limit.
                            // Compare both simulations while the room is still running.
                            scene=scene[..verified];
                            var trace=scene.Split('\n').Single(line=>line.StartsWith("[room] disc world 1500 "));
                            worldTrace??=trace;
                            if(trace!=worldTrace)throw new Exception("Post-skip worlds differ");
                            if(!scene.Contains("host scene tick=1025 event=3 value=1") ||
                               scene.Split("event=3 value=1").Length!=2 ||
                               !scene.Contains("event=4 value=0") ||
                               scene.Contains("outcome rejected") || scene.Contains("Input sync failed"))
                                throw new Exception($"Lesser Faydark skip failed for P{slot+1}");
                            Console.WriteLine($"Verified unanimous Lesser Faydark skip P{slot+1}");
                            completed++;
                            continue;
                        }
                        if(resumeCon!=null && !log.Contains("disc restored campaign hub difficulty "))
                            throw new Exception($"Native CON resume failed P{slot+1}");
                        var edition=game.proc.StartInfo.Environment["RTA_CON_PROFILE"];
                        if(!log.Contains($"native CON selected P{slot+1} edition {edition} protocol {OnlineRoom.NativeConProtocol}") ||
                           !log.Contains($"verified overlapping dialogue input P{slot+1}") ||
                           log.Contains("online CON simulation ready")!=(edition=="con-eu") ||
                           !log.Contains($"[campaign] {(worldFixture==null ? "Kelethin" : Environment.GetEnvironmentVariable("RTA_TEST_CON_SCENE") ?? "Kelethin")} meshes=") ||
                           !log.Contains("disc checks verified 600 tick") || log.Contains("disc checksum mismatch") ||
                           log.Contains("divergent character mask") || log.Contains("native controller error"))
                            throw new Exception($"Native CON start failed P{slot+1}");
                        Console.WriteLine($"Verified {edition} P{slot+1}, {VerifyWorld(log)}");
                        if(transferTarget!=null){
                            var arrival=log.LastIndexOf($"[campaign] {transferTarget} meshes=",StringComparison.Ordinal);
                            if(arrival<0 || !log[..arrival].Contains("resumed area ") ||
                               !log[arrival..].Contains("resumed area ") || !log[arrival..].Contains("disc checks verified 600 tick"))
                                throw new Exception($"Unverified CON transfer to {transferTarget} on P{slot+1}");
                        }
                        if(worldFixture!=null && Environment.GetEnvironmentVariable("RTA_DISC_DROP")=="1" &&
                           (!log.Contains("disc drop 1310 P2 count 4 last 3fd050 pickups 0") ||
                            !log.Contains("disc drop 1330 P2 count 3 ") ||
                            !log.Contains("disc drop 1700 P1 count 4 last 3fd050 pickups 1") ||
                            !log.Contains("disc drop 1700 P2 count 3 ")))
                            throw new Exception($"Unverified CON pickup on P{slot+1}");
                        if(UpgradeFailed(log))throw new Exception($"Incomplete CON socket upgrade on P{slot+1}");
                        if(joint && !(temporaryGuest && slot==1) && !log.Contains(slot==0?"host checkpoint requested":"guest checkpoint started P2"))
                            throw new Exception($"No joint checkpoint signal on P{slot+1}");
                        if(busyGuest && !temporaryGuest && slot==1 &&
                           (!log.Contains("disc menu 1400 owners 1 -1 ") ||
                            !log.Contains("disc menu 1500 owners 1 -1 ") ||
                            !log.Contains("disc menu 1550 owners -1 -1 ") ||
                            log.IndexOf("guest checkpoint started P2",StringComparison.Ordinal) <
                            log.IndexOf("disc menu 1500 owners 1 -1 ",StringComparison.Ordinal)))
                            throw new Exception("Guest save interrupted the inventory");
                        if(Environment.GetEnvironmentVariable("RTA_DISC_CHAT")=="1" && !log.Contains("disc chat delivered 121 P2"))
                            throw new Exception($"Incomplete CON chat delivery on P{slot+1}");
                        if(conSave && (joint || slot==1)){
                            var library=game.proc.StartInfo.Environment["RTA_SAVES"]!;
                            if(temporaryGuest && slot==1){
                                var pointer=Path.Combine(library,"current");
                                var current=File.Exists(pointer)?File.ReadAllText(pointer).Trim():"";
                                var continued=log.Contains("disc checks verified 1800 ") && !log.Contains("guest checkpoint started");
                                if(current!=game.proc.StartInfo.Environment["RTA_LIBRARY_BASE"] ||
                                   !continued || log.Contains("folder save failed"))
                                    throw new Exception("Temporary checkpoint changed the guest library or interrupted play");
                                completed++;
                                continue;
                            }
                            var version=File.ReadAllText(Path.Combine(library,"current")).Trim();
                            if(!ulong.TryParse(version,out _))throw new Exception("Bad CON generation");
                            using var json=System.Text.Json.JsonDocument.Parse(File.ReadAllText(Path.Combine(library,version,"library.json")));
                            var book=json.RootElement;
                            var checkpoint=worldFixture==null?"kelethin":Environment.GetEnvironmentVariable("RTA_TEST_CON_CHECKPOINT")
                                ?? throw new Exception("Supply RTA_TEST_CON_CHECKPOINT for a saved world");
                            var runs=book.GetProperty("runs").EnumerateObject().Select(row=>row.Value).ToArray();
                            if(slot==0 && worldFixture!=null){
                                if(version==game.proc.StartInfo.Environment["RTA_LIBRARY_BASE"] ||
                                   !runs.Any(row=>row.GetProperty("checkpoint").GetString()==checkpoint) ||
                                   log.Contains("folder save failed"))throw new Exception("Host world checkpoint failed");
                                completed++;
                                continue;
                            }
                            var run=runs.Single();
                            var owner=book.GetProperty("heroes").EnumerateObject().Single().Name;
                            if((slot==1 && owner!=book.GetProperty("native_write").GetProperty("hero").GetString()) ||
                               owner!=run.GetProperty("party")[0].GetString() ||
                               run.GetProperty("party").GetArrayLength()!=1 || run.GetProperty("checkpoint").GetString()!=checkpoint ||
                               !log.Contains("disc checks verified 1800 ") || log.Contains("folder save failed"))
                                throw new Exception("Guest CON checkpoint failed");
                        }
                        completed++;
                        continue;
                    }
                    if(arena>0){
                        if(!log.Contains($"lobby installed {count} characters mode {arena}") ||
                           !log.Contains("disc campaign launch ") || log.Contains("disc campaign launch hub") ||
                           !log.Contains("resumed area ") || !log.Contains("disc checks verified 600 tick") ||
                           log.Contains("disc checksum mismatch"))throw new Exception($"Arena start failed P{slot+1}");
                        Console.WriteLine($"Verified P{slot+1} arena, {VerifyWorld(log)}");
                        completed++;
                        continue;
                    }
                    if(verifyImport || (universalImport && !cancelImport))VerifyImport(game.link.TestCharacters[importer],expectedCharacter,slot);
                    if(loadCampaign){
                        if(slot==0 && !log.Contains($"campaign browser row 0 slot {campaignSlot}"))throw new Exception("Missing host slot selection");
                        if(slot==0 && args.Contains("--switch-mode") && log.Split("lobby character selected").Length!=3)
                            throw new Exception("Missing manual character import");
                        int resume=log.IndexOf("resumed area ",StringComparison.Ordinal);
                        if(!originalLoop || expectedLoad==null || !log.Contains(expectedLoad) ||
                           resume<0 || !log[resume..].Contains("disc checks verified 600 tick") ||
                           !log.Contains("disc loop negotiated") || !log.Contains("disc character unpacked ") ||
                           !log.Contains($"lobby installed {count} characters mode 1") || game.link.TestImportOwner!=count-1 ||
                           log.Contains("disc checksum mismatch") || log.Contains("unsupported disc") ||
                           log.Contains("campaign launch failed"))
                            throw new Exception($"Incomplete campaign restore P{slot+1}");
                        var trace=VerifyWorld(log[resume..]);
                        if(trace.Contains("actors 0 ") && !expectedLoad.StartsWith("disc restored campaign hub "))
                            throw new Exception("Campaign combat fixture has no actors");
                        Console.WriteLine($"Verified P{slot+1} {expectedLoad}, {trace}");
                        completed++;
                        continue;
                    }
                    if(originalLoop){
                        if(Environment.GetEnvironmentVariable("RTA_DISC_VIEW")=="1" &&
                           (log.Split("predicted sticks ").Length!=4 ||
                            log.Split("predicted sticks neutral=1 ").Length!=4))
                            throw new Exception($"Prediction moved centred sticks on P{slot+1}");
                        if(Environment.GetEnvironmentVariable("RTA_DISC_VIEW")=="1"){
                            var controls=log.Split('\n').Single(l=>l.StartsWith("[room] confirmed controls "));
                            confirmedControls??=controls;
                            if(confirmedControls!=controls)throw new Exception($"Confirmed sticks or camera differ on P{slot+1}");
                        }
                        if(!log.Contains($"disc session roster initialized {count} P{slot+1}") ||
                           !log.Contains("disc arena co-op and 10 versus launches verified") ||
                           !log.Contains("disc mission availability and completion verified") ||
                           !log.Contains("disc leader difficulty 1 ") ||
                           !log.Contains("disc campaign hub and hub2 verified") || !log.Contains("disc campaign launch hub"))
                            throw new Exception($"Incomplete original launch on P{slot+1}");
                        if(Environment.GetEnvironmentVariable("RTA_DISC_CHAT")=="1" && !log.Contains("disc chat delivered 121 P2"))
                            throw new Exception($"Incomplete original chat delivery on P{slot+1}");
                        if(Environment.GetEnvironmentVariable("RTA_DISC_POTION")=="1" &&
                           Enumerable.Range(1,count).Any(p=>!log.Contains($"P{p} channel 5 type 10")))
                            throw new Exception($"Missing potion command on P{slot+1}");
                        if(Environment.GetEnvironmentVariable("RTA_DISC_EXIT")=="1"){
                            int initiator=Environment.GetEnvironmentVariable("RTA_DISC_HOST_EXIT")=="1"?1:2;
                            var firstExit=log.Split('\n').FirstOrDefault(line=>line.Contains(" channel 3 type 6"));
                            if(count!=2 || firstExit?.Contains($" P{initiator} channel 3 type 6")!=true ||
                               Enumerable.Range(1,2).Any(p=>!log.Contains($"P{p} channel 3 type 6") ||
                                                             !log.Contains($"P{p} channel 3 type 4")) ||
                               log.Contains("requesting area 2e3d90b1") || log.Contains("connection ended") ||
                               log.Contains("operation 11 failed") || log.Contains("disconnected local pad") ||
                               !log.Contains($"disc last peer retired P{slot+1} countdown ") ||
                               !log.Contains($"disc exit P{slot+1} returning to intro"))
                                throw new Exception($"Incomplete native exit on P{slot+1}");
                        }
                        if(Environment.GetEnvironmentVariable("RTA_DISC_SUMS")=="1" &&
                           (!log.Contains("P1 channel 3 type 9") ||
                            Enumerable.Range(1,count).Any(player=>!log.Contains($"P{player} channel 3 type 10")) ||
                            !log.Contains($"disc sums 1050 received {count} error 0") || log.Contains($"received {count} error 1")))
                            throw new Exception($"Incomplete native character checks on P{slot+1}");
                        if(Environment.GetEnvironmentVariable("RTA_DISC_DROP")=="1" &&
                           (!log.Contains("disc drop 1310 P2 count 4 last 3fd050 pickups 0") ||
                            !log.Contains("tick 1324 P2 channel 5 type 0") ||
                            !log.Contains("disc drop 1330 P2 count 3 ") ||
                            !log.Contains("disc drop 1700 P1 count 4 last 3fd050 pickups 1") ||
                            !log.Contains("disc drop 1700 P2 count 3 ")))
                            throw new Exception($"Incomplete native drop and pickup on P{slot+1}");
                        if(Environment.GetEnvironmentVariable("RTA_DISC_MENU")=="1"){
                            var pane=slot==1?"1":"-1";
                            if(!log.Contains($"disc menu 1250 owners {pane} -1 ") ||
                               !log.Contains("disc menu 1550 owners -1 -1 active 0 pause 0") ||
                               !log.Contains("tick 1205 P2 channel 3 type 2") ||
                               !log.Contains("tick 1516 P2 channel 3 type 2") ||
                               !log.Contains("tick 1516 P2 channel 5 type 5") ||
                               !log.Contains("disc checks verified 2100 "))
                                throw new Exception($"Incomplete inventory cycle on P{slot+1}");
                        }
                        if(!log.Contains($"lobby installed {count} characters mode 0") ||
                           game.link.TestCharacters.Take(count).Any(x=>x==null))
                            throw new Exception("Incomplete lobby party");
                        if(cancelImport && slot==importer && !log.Contains("lobby creation ready"))
                            throw new Exception("Import cancellation failed");
                        if(importRun!=null && !cancelImport){
                            var selected=game.link.TestCharacters[importer];
                            if(selected==null || selected.Length!=0x4c30 ||
                               !log.Contains("disc character unpacked ") ||
                               selected[0]!=0 || (!universalImport && !verifyImport && importer==1 && (selected[4]!='b' || selected[5]!=0)) ||
                               (universalImport && slot==importer && !log.Contains("lobby character selected")) ||
                               (importedCharacter!=null && !selected.AsSpan().SequenceEqual(importedCharacter)))
                                throw new Exception($"Unexpected P{importer+1} import on P{slot+1}");
                            if(leader!=null){
                                // The scripted picker chooses difficulty 1. Compare each peer's
                                // native queries to the original, uncompressed fixture.
                                int available=0,complete=0;
                                for(int j=0;j<13;j++){
                                    int flags=leader[0x4bbf+13+j];
                                    available|=(flags&1)<<j;
                                    complete|=((flags>>1)&1)<<j;
                                }
                                string side=(leader[0x4c1b]&2)==0?"neither":(leader[0x4c1a]&2)!=0?"evil":"good";
                                string hub=side=="evil" && (complete&2)!=0?"hub2":"hub";
                                if(!log.Contains($"disc leader difficulty 1 alignment {side} available {available:x4} complete {complete:x4}") ||
                                   !log.Contains($"disc campaign launch {hub} difficulty 1 "))
                                    throw new Exception($"Leader progression changed on P{slot+1}");
                            }
                            importedCharacter=selected;
                            Console.WriteLine($"Verified P{importer+1} character on P{slot+1}");
                        }
                        if(Environment.GetEnvironmentVariable("RTA_DISC_BROWSER")=="1"){
                            bool writing=Environment.GetEnvironmentVariable("RTA_DISC_WRITE")=="1";
                            var opened=log.Split("disc browser tick 1100 mode ").Last();
                            if(!opened.StartsWith(slot==saver?$"3 owner {saver}":"-1 owner ") ||
                               log.Contains("private save P") || opened.Contains("channel 3 type 9") ||
                               (writing && !opened.Contains(slot==0?"host checkpoint requested":$"guest checkpoint started P{slot+1}")) ||
                               !opened.Contains("disc browser tick 1700 mode -1 ") ||
                               !opened.Contains("disc checks verified 1800 "))
                                throw new Exception($"Private browser did not resume on P{slot+1}");
                            string peer=game.proc.StartInfo.Environment["RTA_SAVES"]!;
                            var generation=File.ReadAllText(Path.Combine(peer,"current")).Trim();
                            if(!ulong.TryParse(generation,out _))throw new Exception("Invalid generation");
                            string directory=Path.Combine(peer,generation);
                            using var manifest=System.Text.Json.JsonDocument.Parse(File.ReadAllText(Path.Combine(directory,"index.json")));
                            int files=0,index=0;
                            foreach(var entry in manifest.RootElement.EnumerateArray()){
                                if(entry[1].GetString()!.Contains("_slot")){
                                    byte[] data=File.ReadAllBytes(Path.Combine(directory,$"{index:000}.sav"));
                                    // Online serializes just the saving character. Check the
                                    // same two counts and stride that the importer reads.
                                    if(data.Length!=0x4bc78 || BitConverter.ToUInt16(data,0x68)!=0x4c30 ||
                                       BitConverter.ToUInt16(data,0x6a)!=1 || BitConverter.ToUInt32(data,0x31c)!=1 ||
                                       (verifyImport && slot==importer
                                         ? !data.AsSpan(0x32e,32).SequenceEqual(expectedCharacter!.AsSpan(0,32)) ||
                                           !data.AsSpan(0x32e + 0x50,9).SequenceEqual(expectedCharacter.AsSpan(0x50,9))
                                         : data[0x32e]!='a'+slot || data[0x32f]!=0))
                                        throw new Exception($"Invalid saved party P{slot+1}");
                                    files++;
                                }
                                index++;
                            }
                            int existing=slot==importer && importRun!=null?1:0;
                            if(files!=existing+(writing?1:0))
                                throw new Exception($"Unexpected save count {files} for P{slot+1}");
                            Console.WriteLine($"Verified isolated browser P{slot+1} slots {files}");
                            if(slot==1 && files==1)
                            {
                                artifacts.KeepFixture = true;
                                Console.WriteLine($"Guest import fixture {Path.GetFileNameWithoutExtension(state)[6..]}");
                            }
                        }
                        if(Environment.GetEnvironmentVariable("RTA_DISC_TRAVEL")=="1"){
                            // Party death can reload blood1. Compare the first visit.
                            var battle=log.Split("resumed area c4baac02").ElementAtOrDefault(1)??"";
                            var samples=battle.Split('\n').Where(l=>l.StartsWith("[room] disc world ")).Take(10).ToArray();
                            string? world=samples.Length==10?samples[9]:null;
                            bool loot=int.TryParse(Environment.GetEnvironmentVariable("RTA_DISC_LOOT"),out int offset) && offset!=0;
                            // Both routes use the same approach. Check the pickup
                            // for the chest route and XP awards for combat.
                            if(world==null || world.Contains(" hits 0 ") || world.Contains(" gold 0 ") ||
                               (loot ? world.Contains(" items 0 ") || world.Contains(" pickups 0 ") : world.Contains(" awards 0 ")) ||
                               !battle.Contains("disc checks verified 3000 "))
                                throw new Exception($"Missing gameplay evidence on seat {slot+1}");
                            world=string.Join("\n",samples);
                            worldTrace??=world;
                            if(worldTrace!=world)throw new Exception("Combat and loot traces differ");
                        }
                        // A returning host can get a shorter conversation. Require both
                        // peers to dispatch the same dialogue commands at the same ticks.
                        if(firstMissionDone){
                            string dialogue=string.Join("\n",log.Split('\n').Where(l=>
                                l.StartsWith("[room] disc dispatch tick ") && l.Contains(" channel 2 type ")));
                            leaderDialogue??=dialogue;
                            if(leaderDialogue!=dialogue || !log.Contains(resumedHub) ||
                               !log.Split(resumedHub).Last().Contains("disc checks verified 1800 ") ||
                               log.Contains("unsupported disc command"))
                                throw new Exception($"Returning campaign diverged on P{slot+1}");
                        }
                        // The native frame test injects inventory, checkpoint and skill
                        // commands only in the first hub (area 0xe48d64ec).
                        bool firstHub=resumedHub=="resumed area e48d64ec";
                        if(!log.Contains("disc loop negotiated") || !log.Contains($"disc scheduler started P{slot+1} ") ||
                           log.Contains("disc scheduler invalid") || log.Contains("disc checksum mismatch") ||
                           (firstHub && !log.Contains($"disc save handler verified P{slot+1}")) ||
                           !log.Contains("disc clock initialized epoch ") ||
                           !log.Contains("disc mismatch flag verified") ||
                           UpgradeFailed(log) ||
                           (Environment.GetEnvironmentVariable("RTA_DISC_PANE")=="1" &&
                               (!log.Contains("disc pane bounds verified") ||
                                !log.Contains("tick 1604 P2 channel 5 type 4") ||
                                !log.Contains("disc pane 1601 owner -1 state 2") ||
                                !log.Contains("disc pane 1610 owner 1 state 0"))) ||
                           (firstHub && (
                           !log.Contains($"disc inventory reference verified P{slot+1}") ||
                           !log.Contains($"disc checkpoint activation verified P{slot+1}") ||
                           (Environment.GetEnvironmentVariable("RTA_DISC_CHECKPOINT")=="1" &&
                               (!log.Contains("tick 84 P2 channel 3 type 5") ||
                                !log.Contains("disc checkpoint state eb3c53cd 1\n") &&
                                !log.Contains("disc checkpoint state eb3c53cd 1\r\n"))) ||
                           !log.Contains($"disc upgrade references verified P{slot+1}") ||
                           (Environment.GetEnvironmentVariable("RTA_DISC_NOVA")=="1" &&
                               (!log.Contains("Flame Nova learned and assigned P1") ||
                                !log.Contains("Flame Nova learned and assigned P2") ||
                                !log.Contains("[skills] cast 102 seat 0 ") ||
                                !log.Contains("[skills] cast 102 seat 1 "))) ||
                           !log.Contains($"disc skill producer verified P{slot+1}") ||
                           !log.Contains("tick 44 P1 channel 5 type 7") ||
                           !log.Contains("tick 44 P2 channel 5 type 7") ||
                           (Environment.GetEnvironmentVariable("RTA_DISC_SKILLS")=="1" &&
                               (!log.Contains("disc skill P1 remaining 0 rank 1") ||
                                !log.Contains("disc skill P2 remaining 0 rank 1") ||
                                !log.Contains("tick 58 P1 channel 3 type 1") ||
                                !log.Contains("tick 58 P2 channel 3 type 1"))) ||
                           log.Split("disc dispatch tick 34 P1 channel 5 type 9").Length!=3 ||
                           log.Split("disc dispatch tick 34 P2 channel 5 type 9").Length!=3)) ||
                           !log.Contains("disc checks verified 1200 ") ||
                           !log.Contains(resumedHub) ||
                           !(Environment.GetEnvironmentVariable("RTA_DISC_TRAVEL")=="1" ?
                               log.Contains("P1 channel 3 type 7") &&
                               log.Contains("resumed area c4baac02") :
                               resumedHub=="resumed area a895c97a" ||
                               log.Contains($"{talker} channel 2 type 0") && log.Contains($"{talker} channel 2 type 1") &&
                               log.Contains("P2 channel 3 type 2") &&
                               (firstMissionDone || log.Contains("P1 channel 2 type 4") && log.Contains("P2 channel 2 type 4")) &&
                               log.Contains("P1 channel 2 type 3") && log.Contains("P2 channel 2 type 3") &&
                               !log.Contains("unsupported disc command") &&
                               log.Split("resumed area e48d64ec").Last().Contains("disc checks verified 1800 ")))
                            throw new Exception($"Incomplete online frame on seat {slot+1}");
                        bool extendedHub=launcherDefaults && Eu(0)!=Eu(1) && count==2 && arena==0 &&
                            importRun==null && Environment.GetEnvironmentVariable("RTA_DISC_TRAVEL")!="1" &&
                            Environment.GetEnvironmentVariable("RTA_DISC_BROWSER")!="1";
                        int[] checkpoints=extendedHub ? [1,2,3,4,300,600,900,1200,6000,7200] : [1,2,3,4,300,600,900,1200];
                        foreach(int t in checkpoints){
                            string schedulerPrefix=$"[room] disc scheduler return {t} tick {t} -> {t+1} pads {count} ";
                            var matches=log.Split('\n').Where(l=>l.StartsWith(schedulerPrefix));
                            string row=extendedHub ? matches.Last() : matches.First();
                            string check=row.Substring(row.IndexOf("seed "));
                            if(!discChecks.TryAdd(t,check) && discChecks[t]!=check)
                                throw new Exception($"Online frame {t} diverged on seat {slot+1}");
                        }
                    }
                    string prefix=$"[room] synchronized 1200 inputs, {count} players pads=";
                    var line=log.Split('\n').Single(l=>l.StartsWith(prefix));
                    var digest=line.Substring(prefix.Length,8);
                    controllerDigest??=digest;
                    if(controllerDigest!=digest || log.Contains("native controller error"))
                        throw new Exception("Controller divergence");
                }
                if (pair)
                {
                    var link = game.link;
                    Console.WriteLine($"Game slot {link.TestSlot}, distinct pad frames {link.TestDistinctFrames}");
                    var mode = Environment.GetEnvironmentVariable("RTA_NATIVE_PROBE");
                    bool live = Environment.GetEnvironmentVariable("RTA_NATIVE_LIVE") == "1";
                    bool extended = live && Environment.GetEnvironmentVariable("RTA_NATIVE_GAMEPLAY")=="1" &&
                        Environment.GetEnvironmentVariable("RTA_NATIVE_EXTENDED")=="1";
                    if(frameTest && originalLoop){
                        if(log.Contains("host events enabled") || log.Contains("host combat enabled") ||
                           log.Contains("host item sync enabled") || log.Contains("restored host checkpoint") ||
                           !log.Contains("native save exit verified") || !log.Contains("original controller codec enabled") ||
                           !log.Contains("native frame 1200 ready for 2 seats") ||
                           (Environment.GetEnvironmentVariable("RTA_DISC_PREDICT")!="0" &&
                            !log.Contains($"disc prediction P{link.TestSlot+1} ")) ||
                           game.proc.ExitCode!=0 || link.TestSession==Guid.Empty ||
                           link.TestSession!=games[0].link.TestSession || link.TestDistinctFrames==0 ||
                           (link.TestSlot!=0 && Environment.GetEnvironmentVariable("RTA_DISC_EXIT")!="1" &&
                            (!log.Contains("disc disconnect retained P2") ||
                                                !log.Contains("disconnected guest returning to title"))))
                            throw new Exception($"Incomplete original gameplay session P{link.TestSlot+1}");
                        completed++;
                        continue;
                    }
                    bool hostMode = extended && Environment.GetEnvironmentVariable("RTA_HOST_EVENTS")=="1";
                    bool probe = !live && mode is ("1" or "save");
                    bool saveExit = log.Contains("[room] native save exit verified");
                    bool roster = log.Contains($"[room] native roster 2 local P{link.TestSlot + 1} verified");
                    bool verified = log.Contains($"[room] native channel 3 P{link.TestSlot + 1} handler verified");
                    bool packets=hostMode && Environment.GetEnvironmentVariable("RTA_DATAGRAMS")=="1";
                    bool controllers=packets && Environment.GetEnvironmentVariable("RTA_FRAME_SYNC")=="1";
                    if (log.Contains("lethal host hit verified 1")==controllers &&
                        log.Contains("combat XP 122 235")==controllers &&
                        log.Contains("container gold 124 verified 1")==controllers &&
                        log.Contains("combat fixture hp 42960000 player 42480000 verified 1")==controllers &&
                        log.Contains("world rolls and named item verified")==controllers &&
                        log.Contains("native loot and prompt ownership verified")==controllers &&
                        log.Contains("resting item and pickup intent verified")==controllers &&
                        log.Contains("descriptor and pickup ID verified")==controllers &&
                        log.Contains("item roll and pickup verified")==controllers &&
                        log.Contains("pickup wallets 512 777")==controllers &&
                        log.Contains("queued P2 gold 12")==controllers &&
                        log.Contains("pickup wallets 500 789")==controllers &&
                        log.Contains("native frame 1200 ready for 2 seats")==controllers &&
                        log.Contains("BD3F relay enabled")==packets &&
                        (!packets || (log.Contains(link.TestSlot==0?"BD3F sent channel 2":"BD3F parsed channel 2") &&
                         log.Contains(link.TestSlot==0?"BD3F sent channel 5":"BD3F parsed channel 5") &&
                         !log.Contains("BD3F build failed"))) &&
                        roster == (probe || live) && verified == probe && saveExit == (live || mode == "save") &&
                        (!extended || log.Contains("character check mismatch mask")) &&
                        log.Contains("host events enabled") == hostMode &&
                        (!hostMode || (log.Contains("merchant bounds and identity 1") && log.Contains("travel recovery catalog 1") &&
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
                if(frameTest){
                    if(originalLoop){
                        if(game.proc.ExitCode==0 && game.link.TestSession!=Guid.Empty &&
                           game.link.TestSession==games[0].link.TestSession &&
                           Enumerable.Range(1,count).All(n=>log.Contains($"tick 44 P{n} channel 5 type 7")))
                            completed++;
                        continue;
                    }
                    if(log.Contains("native frame 1200 ready for 4 seats") &&
                       log.Contains("world rolls and named item verified") &&
                       log.Contains("native loot and prompt ownership verified") &&
                       log.Contains("resting item and pickup intent verified") &&
                       log.Contains("descriptor and pickup ID verified") &&
                       log.Contains("combat XP 122 235") &&
                       log.Contains("container gold 124 verified 1") &&
                       log.Contains("combat fixture hp 42960000 player 42480000 verified 1") &&
                       log.Contains("lethal host hit verified 1") &&
                       log.Contains("character check mismatch mask 0") &&
                       !log.Contains("native controller error") &&
                       game.proc.ExitCode==0 &&
                       game.link.TestSession!=Guid.Empty && game.link.TestSession==games[0].link.TestSession)
                        completed++;
                    continue;
                }
                var expected = game.proc == games[0].proc ? "published local checkpoint at 32" : "restored host checkpoint at 32";
                if (log.Contains("synchronized 300 inputs, 4 players") && log.Contains(expected)) completed++;
            }
            if(frameTest && controllerDigest!=null && completed==count) Console.WriteLine($"Verified {count} relay seats with matching controller digest {controllerDigest}");
            if (completed != count) throw new Exception(frameTest ? $"Native controller test passed for {completed}/{count} players" : pair ? "Pair ownership test failed" : "Not all games reached 300 input frames");
            artifacts.Passed = true;
        }
        finally
        {
            foreach (var g in games) { g.link.Dispose(); if (!g.proc.HasExited) g.proc.Kill(); g.proc.WaitForExit(); g.proc.Dispose(); }
        }
    }
    else foreach (var (n, relay) in new[] { (2, 0), (3, 0), (4, 0), (4, 1), (4, 4) })
    {
        OnlineRoom[] peers = Enumerable.Range(0, n).Select(i => new OnlineRoom(i < relay)).ToArray();
        try
        {
            for (int i = 0; i < n; i++)
            {
                _ = peers[i].Run(url, i == 0 ? 0 : peers[0].Code, 4, $"Friend {i}");
                await Wait(() => peers[i].Code != 0);
            }
            await Wait(() => peers[0].Joined == n);
            if(peers[0].Code is <1000 or >9999)throw new Exception("Expected four digits");
            foreach(var peer in peers){
                await Wait(()=>peer.Joined==n);
                for(int j=0;j<n;j++){
                    var roster=new byte[33];
                    peer.Status(roster);
                    if(roster[9]!=j+1 || System.Text.Encoding.ASCII.GetString(roster,10,8)!=$"Friend {j}")
                        throw new Exception("Incorrect lobby name");
                }
            }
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
            // Same relay path as character import, with independent consent.
            var world = new byte[OnlineRoom.WorldBytes];
            // Keep ordinary transfers in the default smoke test. Exercise
            // the worst case with all four clients on the WebSocket relay.
            bool large = args.Contains("--large-campaign") && relay==4;
            new Random(42).NextBytes(world.AsSpan(0, large ? world.Length : 15173));
            var delivery = Task.WhenAll(peers.Select((peer,i) =>
                peer.Campaign(i==0 ? world : new byte[world.Length])));
            if(large){
                await Wait(()=>peers.All(p=>p.CampaignProgress()>0));
                Console.WriteLine($"Four-seat campaign progress observed for {world.Length} random bytes");
            }
            var copies = await delivery.WaitAsync(TimeSpan.FromSeconds(100));
            if (copies.Any(copy=>!copy.SequenceEqual(world)))throw new Exception("Campaign changed in transit");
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
                    command[5]=(byte)(args.Contains("--datagrams") || i==0 ? 1 : 0);
                    sample.CopyTo(command,8);
                    return p.FirstLiveSample(command,outputs[i]);
                }));
                bool packets = args.Contains("--datagrams");
                bool native = (n == 3 || relay == 4) && Environment.GetEnvironmentVariable("RTA_PARTY_V1") != "0";
                if (tick == 0 && outputs.Any(o => o[0] != (native ? (relay==4 ? (packets?0xd8:0xd7) : 0xd5) : 0)))
                    throw new Exception("Native mode negotiation mismatch");
                if(native && relay==4 && tick==25) {
                    foreach(byte type in new byte[]{1,2,3,4}){
                        byte[] record=new byte[55];
                        record[0]=2; record[1]=1; record[2]=type;
                        if(packets && type!=3){
                            var wire=new byte[82];
                            wire[0]=0x3f;wire[1]=0xbd;wire[29]=52;wire[31]=50;
                            wire[32]=wire[81]=type;
                            await peers[0].HostCommand(4,wire);
                        }else await peers[0].HostCommand(1,record);
                        if((await peers[1].HostCommand(1,record))[1]!=0)
                            throw new Exception("Guest published a host event");
                    }
                }
                if(native && relay==4 && tick==50) {
                    foreach(var guest in peers.Skip(1))
                        foreach(byte expected in new byte[]{1,2,3,4,0}){
                            var item=packets ? await guest.HostCommand(5,new byte[82]) : await guest.HostCommand(2,new byte[55]);
                            if(packets){
                                if(expected==3 ? item[0]!=0 || item[3]!=3 : item[32]!=expected || item[81]!=expected)
                                    throw new Exception("Fragmented event or fallback record mismatch");
                                continue;
                            }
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
            if(relay==4 && Environment.GetEnvironmentVariable("RTA_PARTY_V1")!="0")
            {
                // Reproduce guest P2 reaching blood1 while the host is still polling.
                const uint blood = 0xc4baac02;
                var arrivals = peers.Select((p,i)=>Task.Run(async ()=>{
                    if(i!=1){
                        for(int j=0;j<80;j++){
                            await p.Sample(new byte[8],new byte[32]);
                            uint area=BitConverter.ToUInt32(await p.HostCommand(3,new byte[55]));
                            if(area==0) continue;
                            if(area!=blood || j<11 || (i!=0 && j<22))
                                throw new Exception("Premature or wrong area recovery");
                            if(BitConverter.ToUInt32(await p.HostCommand(3,new byte[55]))!=0)
                                throw new Exception("Replayed recovery");
                            await p.BeginArea(area);
                            return;
                        }
                        throw new Exception("No area recovery");
                    }
                    await p.BeginArea(blood);
                })).ToArray();
                await Task.WhenAll(arrivals).WaitAsync(TimeSpan.FromSeconds(12));
                await Task.WhenAll(peers.Select(p=>Task.Run(()=>p.FinishArea(blood))));
                VerifyParty(3,blood);
                await Task.WhenAll(peers.Select(p=>p.Sample(new byte[8],new byte[32])));
                Console.WriteLine("Guest-first blood1 travel, host approval and four-seat resume passed");
            }
            if (n == 2)
            {
                var host = Task.Run(() => peers[0].BeginArea(42));
                try { await peers[1].BeginArea(43); throw new Exception("Accepted wrong destination"); }
                catch (IOException) { peers[1].Dispose(); }
                try { await host; throw new Exception("Host continued on mismatch"); }
                catch (IOException) { }
            }
            else {
                var mixed=peers.Select((peer,i)=>i==1
                    ? peer.Import(0,new byte[OnlineRoom.CharacterBytes]) : peer.Campaign(world)).ToArray();
                foreach(var attempt in mixed){
                    try { await attempt; throw new Exception("Ordinary join accepted a campaign"); }
                    catch(IOException ex) when(ex.Message.Contains("incompatible import modes")) {}
                }
                peers[^1].Dispose();
            }
            await Wait(() => peers.All(p => p.Failed));
        }
        finally { foreach (var p in peers) p.Dispose(); }
    }
}
finally {
    if (!server.HasExited) {
        if(args.Contains("--profile") || args.Contains("--network-stress")){
            server.Refresh();
            Console.WriteLine($"[relay] received={OnlineRoom.TestRelayBytes} messages={OnlineRoom.TestRelayMessages} state={OnlineRoom.TestStateBytes} cpu_ms={server.TotalProcessorTime.TotalMilliseconds:F0} peak_ws={server.PeakWorkingSet64}");
        }
        server.Kill();
    }
}

// Loopback only. No native packet decoder is exposed in either player build.
sealed partial class OnlineRoom
{
    const int TestDatagram = -18;
    System.Threading.Channels.Channel<(int Sender, byte[] Data)>? testInbox;
    internal async Task<byte[]> TestRelay(OnlineRoom peer, int sequence, byte[] original)
    {
        const int header = 12, chunk = Payload-header;
        if (original.Length is < 1 or > 1984 || !relayOnly || !peer.relayOnly)
            throw new InvalidDataException();
        var inbox = peer.testInbox ??= System.Threading.Channels.Channel.CreateBounded<(int,byte[])>(36);
        for (int at=0; at<original.Length; at+=chunk)
        {
            byte[] frame = new byte[Payload];
            BitConverter.TryWriteBytes(frame, TestDatagram);
            BitConverter.TryWriteBytes(frame.AsSpan(4),sequence);
            BitConverter.TryWriteBytes(frame.AsSpan(8),(ushort)original.Length);
            BitConverter.TryWriteBytes(frame.AsSpan(10),(ushort)at);
            original.AsSpan(at,Math.Min(chunk,original.Length-at)).CopyTo(frame.AsSpan(header));
            await Send(Encode(peer.Seat,frame));
        }
        using var deadline = new CancellationTokenSource(TimeSpan.FromSeconds(5));
        byte[] output = new byte[original.Length];
        for (int at=0; at<output.Length; at+=chunk)
        {
            var (sender,frame) = await inbox.Reader.ReadAsync(deadline.Token);
            if (sender!=Seat || BitConverter.ToInt32(frame,4)!=sequence ||
                BitConverter.ToUInt16(frame,8)!=output.Length || BitConverter.ToUInt16(frame,10)!=at)
                throw new InvalidDataException("Invalid packet fragment");
            frame.AsSpan(header, Math.Min(chunk,output.Length-at)).CopyTo(output.AsSpan(at));
        }
        if (!output.SequenceEqual(original)) throw new IOException("Datagram changed in transit");
        return output;
    }
}


sealed class GameTestArtifacts(string root, string state, bool keep) : IDisposable
{
    public bool Passed { get; set; }
    public bool KeepFixture { get; set; }
    public bool KeepShots { get; set; }

    public void Dispose()
    {
        try
        {
            if (!Passed) {
                Console.Error.WriteLine($"Failed test retained in {root}");
                return;
            }
            File.Delete(state);
            File.Delete(Path.Combine(root,"eu.state"));
            if (keep || KeepShots) Console.WriteLine($"Test artifacts in {root}");
            if (keep || !Directory.Exists(root) || File.GetAttributes(root).HasFlag(FileAttributes.ReparsePoint)) return;
            // Only this run's GUID directory belongs to us. Imports read older runs.
            if (!KeepFixture && !KeepShots)
            {
                Directory.Delete(root, true);
                return;
            }
            foreach (var entry in new DirectoryInfo(root).GetFileSystemInfos())
            {
                if (KeepFixture && entry.Name == "peer1") continue;
                if (KeepShots && entry.Name.StartsWith("frames", StringComparison.Ordinal)) continue;
                if (entry is DirectoryInfo dir) dir.Delete(true);
                else entry.Delete();
            }
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            Console.Error.WriteLine($"Could not clean test files for {root}: {ex.Message}");
        }
    }
}
