using System.Net;
using System.Net.Sockets;
using System.Net.WebSockets;
using System.Security.Cryptography;
using System.Text;
using System.IO.Pipes;

using System.Text.Json;
using System.Text.RegularExpressions;

sealed record ProjectSettings(string Id, string Repository)
{
    internal static ProjectSettings? Read(string root)
    {
        try {
            using var json=JsonDocument.Parse(File.ReadAllText(Path.Combine(root,"project.json")));
            var obj=json.RootElement;
            if(obj.EnumerateObject().Count()!=3)return null;
            var id=obj.GetProperty("projectId").GetString();
            var name=obj.GetProperty("projectName").GetString();
            var repo=obj.GetProperty("updateRepository").GetString();
            if(string.IsNullOrWhiteSpace(name) || name.Length>80 || id==null || repo==null ||
               !Regex.IsMatch(id,@"\A[a-z0-9][a-z0-9-]{0,62}\z"))return null;
            if(repo.Length>0 && (!Regex.IsMatch(repo,@"\A[A-Za-z0-9][A-Za-z0-9-]{0,38}/[A-Za-z0-9_][A-Za-z0-9_.-]{0,99}\z") ||
                (id=="champions-reborn")!=repo.Equals("RecompStation/ChampionsReborn",StringComparison.OrdinalIgnoreCase)))return null;
            return new(id,repo);
        }catch(Exception e) when(e is IOException or UnauthorizedAccessException or JsonException or InvalidOperationException or KeyNotFoundException){
            return null;
        }
    }
    internal static ProjectSettings? UpdateSource(string root,string active)
    {
        if(Path.Exists(Path.Combine(root,".git")))return null;
        var project=Read(root);
        return project is {Repository.Length:>0} && Read(active)==project ? project : null;
    }
    internal static string Endpoint(string root)
    {
        try {
            var url=Environment.GetEnvironmentVariable("RTA_ROOM_URL") ?? File.ReadAllText(Path.Combine(root,"rooms.url.txt")).Trim();
            return Uri.TryCreate(url,UriKind.Absolute,out var uri) && uri.AbsolutePath=="/rooms" &&
                uri.UserInfo=="" && uri.Query=="" && uri.Fragment=="" &&
                (uri.Scheme=="wss" || (uri.IsLoopback && uri.Scheme=="ws")) ? url : "";
        }catch(Exception e) when(e is IOException or UnauthorizedAccessException){return "";}
    }
}

// Last byte of the launcher reply. Older runners already reject any nonzero status.
sealed class RoomFailure(byte status,string detail) : IOException(detail)
{
    public byte Status { get; } = status;
}

sealed partial class OnlineRoom : IDisposable
{
    // Each encrypted packet carries the most recent eight controller samples.
    const int History = 8, Delay = 3, Payload = 4 + 8 * History, Size = 30 + Payload;
    volatile ClientWebSocket ws = new();
    readonly SemaphoreSlim writer = new(1);
    readonly CancellationTokenSource stop = new();
    readonly object gate = new();
    internal const int MaxSeats=8;
    internal const int PartyVersionBase=5100;
    internal const int FlexiblePartyVersion=5109;
    internal volatile int LobbyLimit;
    bool adjustable;
    readonly byte[][][] frames = Enumerable.Range(0, MaxSeats).Select(_ => new byte[32][]).ToArray();
    readonly Link?[] links = new Link?[MaxSeats];
    volatile byte[]? latest;
    readonly byte[] history = new byte[Payload];
    readonly bool relayOnly, localCheckpoints, fiveCapable;
    internal int PipeSeats => live ? Math.Max(players,4) : 4;
    UdpClient? udp;
    volatile int code, seat, players, joined;
    volatile bool live;
    bool canonicalSimulation;
    int tick;
    public int Direct => links.Count(p => p?.Direct == true);
    public int Seat => seat;
    public int Joined => joined;
    public bool Live => live;
    public int Code => code;
    // Bump for simulation, content or balance changes, independently of VERSION.
    internal const int GameplayVersion=1;
    string fingerprint="";
    int ExtensionSize => fingerprint.Length==0 ? 0 : 33;
    int MaxOffer => MaxCompressed + ExtensionSize;
    public volatile bool EditionMismatch, GameplayMismatch;
    public bool Failed => stop.IsCancellationRequested;
    readonly bool canPark, offerAuthority;
    public OnlineRoom(bool forceRelay = false, bool localCheckpoints = true, bool fiveCapable = false, bool canPark = false,
                      bool offerAuthority = false)
    {
        relayOnly = forceRelay;
        this.localCheckpoints = localCheckpoints;
        this.fiveCapable = fiveCapable;
        this.canPark = canPark;
        this.offerAuthority=offerAuthority && forceRelay && authority;
    }
    sealed class Link(byte[] key, IPEndPoint? endpoint)
    {
        public readonly byte[] Key = key;
        public readonly IPEndPoint? Endpoint = endpoint;
        public volatile bool Direct;
        public volatile bool RelayRequired;
        public void FallBack() { RelayRequired = true; Direct = false; }
    }
    // WebSockets deliver complete messages in order. Resume offsets count
    // messages, not bytes: outbound includes the initial hello; inbound
    // starts after GO. Replay uses the original encrypted bytes unchanged.
    readonly Queue<byte[]> recentWrites=new();
    byte[]? resumeTicket;
    long sentPackets,receivedPackets;
    int retainedBytes;
    static bool TransportFault(Exception e)=>e is WebSocketException or OperationCanceledException or IOException or ObjectDisposedException;
    void Remember(byte[] bytes){
        sentPackets++;
        if(!HostAuthority)return;
        recentWrites.Enqueue(bytes);
        retainedBytes+=bytes.Length;
        while(recentWrites.Count>512 || retainedBytes>4194304)retainedBytes-=recentWrites.Dequeue().Length;
    }
    static async ValueTask<int> ReadMessage(ClientWebSocket socket,byte[] buffer,CancellationToken token){
        int n=0;
        ValueWebSocketReceiveResult r;
        do{
            if(n>=buffer.Length)throw new InvalidDataException("Relay message too large");
            r=await socket.ReceiveAsync(buffer.AsMemory(n),token);
            if(r.MessageType!=WebSocketMessageType.Binary)return -1;
            n+=r.Count;
        }while(!r.EndOfMessage);
        return n;
    }
    async Task Reconnect(Uri uri,string projectId,string rules){
        using var deadline=CancellationTokenSource.CreateLinkedTokenSource(stop.Token);
        deadline.CancelAfter(3600);
        var ct=deadline.Token;
        await writer.WaitAsync(ct);
        try{
            var old=ws;
            if(resumeTicket==null || !HostAuthority)throw new IOException("Connection not resumable");
            byte[] request=new byte[38];
            request[0]=249;
            request[1]=(byte)seat;
            BitConverter.TryWriteBytes(request.AsSpan(2),code);
            BitConverter.TryWriteBytes(request.AsSpan(6),receivedPackets);
            resumeTicket.CopyTo(request,14);
            for(int attempt=1;;attempt++){
                if(attempt>1)await Task.Delay(Math.Min(600,attempt*100),ct);
                var replacement=new ClientWebSocket();
                try{
                    replacement.Options.SetRequestHeader("X-Champions-Project",projectId);
                    replacement.Options.SetRequestHeader("X-Champions-Characters","1");
                    replacement.Options.SetRequestHeader("X-Champions-Hero-Names","1");
                    replacement.Options.SetRequestHeader("X-Champions-Authority","3");
                    replacement.Options.SetRequestHeader("X-Champions-Resume","1");
                    if(expanded)replacement.Options.SetRequestHeader("X-Champions-RTA-Seats",(adjustable?MaxSeats:players).ToString());
                    replacement.Options.AddSubProtocol(rules);
                    replacement.Options.KeepAliveInterval=TimeSpan.FromSeconds(10);
                    replacement.Options.KeepAliveTimeout=TimeSpan.FromSeconds(15);
                    await replacement.ConnectAsync(uri,ct);
                    if(replacement.SubProtocol!=rules)throw new InvalidDataException("Relay declined simulation revision");
                    await replacement.SendAsync(request.AsMemory(),WebSocketMessageType.Binary,true,ct);
                    byte[] ready=new byte[9];
                    if(await ReadMessage(replacement,ready,ct)!=9 || ready[0]!=249)
                        throw new InvalidDataException("Relay declined session resume");
                    long ack=BitConverter.ToInt64(ready,1);
                    if(ack<sentPackets-recentWrites.Count || ack>sentPackets)
                        throw new InvalidDataException("Relay resume exceeds replay window");
                    foreach(var data in recentWrites.Skip((int)(ack-(sentPackets-recentWrites.Count))))
                        await replacement.SendAsync(data.AsMemory(),WebSocketMessageType.Binary,true,ct);
                    ws=replacement;
                    old.Dispose();
                    if(Failed){replacement.Dispose();return;}
                    Interlocked.Exchange(ref refreshAfterResume,1);
                    Console.Error.WriteLine($"[room] resumed P{seat+1} generation={generation} input={tick} replayed={sentPackets-ack} attempts={attempt}");
#if ROOM_TESTS
                    Interlocked.Increment(ref TestReconnections);
#endif
                    return;
                }
                catch(Exception e) when(TransportFault(e) && !ct.IsCancellationRequested){ }
                finally {if(ws!=replacement)replacement.Dispose();}
            }
        }finally{writer.Release();}
    }
    // Bound queueing and the write together, including if a peer still
    // answers keepalives while the reliable stream is backpressured.
    async Task Send(byte[] bytes, int timeoutMs=10000)
    {
        using var deadline=CancellationTokenSource.CreateLinkedTokenSource(stop.Token);
        deadline.CancelAfter(timeoutMs);
        bool acquired=false;
        try {
            await writer.WaitAsync(deadline.Token);
            acquired=true;
            if(offerAuthority)Remember(bytes);
            var current=ws;
            try {await current.SendAsync(bytes.AsMemory(), WebSocketMessageType.Binary, true, deadline.Token);}
            catch(Exception e) when(HostAuthority && TransportFault(e) && !deadline.IsCancellationRequested){
                // Only the receive loop reconnects. Let it take the writer
                // and replay this frame iff the relay did not process it.
                current.Abort();
                writer.Release();
                acquired=false;
                while(current==ws)await Task.Delay(10,deadline.Token);
                if(Failed)throw;
            }
#if ROOM_TESTS
            Interlocked.Add(ref TestWireBytes,bytes.Length);
            if(bytes.Length==2 && bytes[0]==255)Interlocked.Increment(ref TestRetries);
#endif
        }
        catch(OperationCanceledException) when(deadline.IsCancellationRequested && !Failed){
            var detail=$"P{seat+1} relay {(acquired?"write":"queue")} timed out at input {tick}";
            Console.Error.WriteLine($"[room] {detail}");
            Dispose();
            throw new RoomFailure(2,detail);
        }
        finally { if(acquired)writer.Release(); }
    }
    public async Task Start()
    {
        try { await Send([1]); } catch { Dispose(); }
    }
    readonly string[] names = new string[MaxSeats];
    int nextName;
    bool heroNames;
    byte[] rosterNames=new byte[4*15];
    bool expanded;
    public static bool ValidName(string name) => name.Length is >=1 and <=10 && name.Trim()==name &&
        name.All(c=>char.IsAsciiLetterOrDigit(c) || " _-".Contains(c));
    public async Task Run(Uri uri, int room, int capacity, string profile="Player",bool staging=false,bool pal=false,bool usSimulation=false, int gameplay=GameplayVersion, string content="",string? projectId=null,int initialLimit=MaxSeats)
    {
        try
        {
#if ROOM_TESTS
            testReconnect=uri.IsLoopback && Environment.GetEnvironmentVariable("RTA_TEST_RECONNECT")=="1";
#endif
            adjustable=gameplay==FlexiblePartyVersion;
            expanded=adjustable || gameplay is >=PartyVersionBase+5 and <=PartyVersionBase+MaxSeats;
            if(expanded && (capacity!=(adjustable?MaxSeats:gameplay-PartyVersionBase) || !fiveCapable))
                throw new InvalidDataException("Native party size mismatch");
            if (uri.Scheme != "wss" && !(uri.IsLoopback && uri.Scheme == "ws")) throw new InvalidDataException();
#if ROOM_TESTS
            projectId??="test-project";
#endif
            if(string.IsNullOrEmpty(projectId))throw new InvalidDataException("Missing project ID");
            ws.Options.SetRequestHeader("X-Champions-Project",projectId);
            stop.CancelAfter(10000);
            ws.Options.KeepAliveInterval = TimeSpan.FromSeconds(10);
            ws.Options.KeepAliveTimeout = TimeSpan.FromSeconds(15);
            // Older servers require every seat to be filled. They ignore the
            // extension and see a two-seat request, so a pair can still start.
            if(fiveCapable){
                if((!expanded && capacity!=5) || !relayOnly || !staging || !usSimulation || !authority)
                    throw new InvalidDataException("Larger parties require the native RTA relay");
                ws.Options.SetRequestHeader("X-Champions-RTA-Seats",capacity.ToString());
                if(offerAuthority && offerCompact)
                    ws.Options.SetRequestHeader("X-Champions-Compact","1");
            }
            bool flexible = room == 0 && (capacity == 4 || fiveCapable);
            if(staging){
                if(offerAuthority && usSimulation)ws.Options.SetRequestHeader("X-Champions-Authority","3");
                if(offerAuthority && usSimulation && offerTransport)ws.Options.SetRequestHeader("X-Champions-Transport","1");
                if(!expanded)ws.Options.SetRequestHeader("X-Champions-Recovery","1");
                if(!expanded || canPark)ws.Options.SetRequestHeader("X-Champions-Isolation","1");
                ws.Options.SetRequestHeader("X-Champions-Characters","1");
                ws.Options.SetRequestHeader("X-Champions-Hero-Names","1");
            }
            if (flexible) ws.Options.SetRequestHeader("X-Champions-Lobby", "flex4");
            if(!ValidName(profile))throw new InvalidDataException();
            ws.Options.SetRequestHeader("X-Champions-Profile", profile);
            const string protocol="champions.us200.v1";
            string rules=$"{protocol}.g{gameplay}";
            if(content.Length!=0){
                if(content.Length!=64 || content.Any(c=>!"0123456789abcdef".Contains(c))){
                    GameplayMismatch=true;
                    return;
                }
                fingerprint=content;
                rules+=".c"+content;
            }
            bool strict=gameplay!=1 || content.Length!=0;
            if(gameplay<1 || (strict && !(usSimulation && staging))){
                GameplayMismatch=true;
                return;
            }
            if(usSimulation && staging){
                ws.Options.AddSubProtocol(rules);
                // Pre-versioned servers and clients implement only the base rules.
                if(!strict)ws.Options.AddSubProtocol(protocol);
            }
            await ws.ConnectAsync(uri, stop.Token);
            // An older service can still run matching, native-rate editions.
            bool versioned=ws.SubProtocol==rules;
            if(strict && !versioned){GameplayMismatch=true;return;}
            canonicalSimulation=usSimulation && staging && (versioned || ws.SubProtocol==protocol);
            byte[] hello = (canonicalSimulation ? "CR60....."u8 : pal && staging ? "CR50....."u8 : "CR03....."u8).ToArray();
            BitConverter.TryWriteBytes(hello.AsSpan(4), room);
            hello[8] = (byte)(adjustable ? Math.Clamp(initialLimit,2,MaxSeats) : flexible ? 2 : capacity);
            await Send(hello);
            stop.CancelAfter(Timeout.Infinite);
            byte[] buffer = new byte[offerAuthority ? AuthorityLimit+AuthorityHeader+31 : FivePacket];
            while (!Failed)
            {
                int n;
                try {n=await ReadMessage(ws,buffer,stop.Token);}
                catch(Exception ex) when(HostAuthority && !Failed && TransportFault(ex)){
                    await Reconnect(uri,projectId,rules);
                    continue;
                }
                if(n<0)return;
#if ROOM_TESTS
                Interlocked.Add(ref TestWireBytes,n);
                Interlocked.Add(ref TestRelayBytes,n);
                Interlocked.Increment(ref TestRelayMessages);
                if(n>0 && buffer[0]==250)Interlocked.Add(ref TestStateBytes,n);
#endif
                if(n>0 && buffer[0]==246){
                    if(!efficient)throw new InvalidDataException("Unnegotiated controller bundle");
                    ReceiveBundle(buffer.AsSpan(1,n-1));
                    continue;
                }
                if(HostAuthority)receivedPackets++;
                if(n>0 && buffer[0]==250){
                    ReceiveAuthority(buffer.AsSpan(1,n-1));
                    continue;
                }
                if (n == 2 && buffer[0] == 255 && buffer[1] < players && links[buffer[1]] is Link retry)
                {
                    retry.FallBack();
                    // A reliable controller batch must never be split by a
                    // concurrent fallback request for just one recipient.
                    if (!BatchControllerFrames && latest is byte[] copy) await Send(Encode(buffer[1], copy));
                    continue;
                }
                if ((n == Size || (n==FivePacket && fiveCapable && PipeSeats>4) ||
                     (compact && n==CompactPacket)) && buffer[0] < links.Length) {
                    Receive(buffer.AsSpan(0,n), null); continue;
                }
                var fields = Encoding.ASCII.GetString(buffer, 0, n).Split(' ');
                switch (fields[0])
                {
                    case "GAMEPLAY":
                        GameplayMismatch=true;
                        return;
                    case "SEAT":
                        if(!versioned || live || seat==0 || fields.Length!=2 ||
                           !int.TryParse(fields[1],out int nextSeat) || nextSeat<1 || nextSeat>=seat)
                            throw new InvalidDataException();
                        lock(gate){
                            seat=nextSeat;
                            pending=accepted=0;
                            rosterSeen=false;
                            connectedAt=Environment.TickCount64;
                        }
                        break;
                    case "EDITION":
                        EditionMismatch=true;
                        return;
                    case "HELLO":
                        heroNames=staging && fields.Length==7 && fields[6]=="HERO15";
                        seat = int.Parse(fields[2]); players = int.Parse(fields[3]);
                        if (code!=0 || players < 2 || players > links.Length || seat < 0 || seat >= players) throw new InvalidDataException();
                        if(expanded && players!=capacity){
                            GameplayMismatch=true;
                            return;
                        }
                        if(players>4){
                            if(players!=capacity || !(fiveCapable && heroNames && versioned))throw new InvalidDataException();
                            snapshot=new byte[1+7*players];
                            rosterNames=new byte[15*players];
                        }
                        connectedAt=Environment.TickCount64;code = int.Parse(fields[1]);
                        if (!relayOnly) _ = Discover(uri.Host, int.Parse(fields[5]), Convert.FromHexString(fields[4]));
                        break;
                    case "NAME":
                        if(fields.Length<3 || !int.TryParse(fields[1],out int slot) || (uint)slot>=players)throw new InvalidDataException();
                        string name=string.Join(" ",fields.Skip(2));
                        if(!ValidName(name))throw new InvalidDataException();
                        Volatile.Write(ref names[slot],name);
                        break;
                    case "LIMIT":
                        if(!adjustable || live || fields.Length!=2 || !int.TryParse(fields[1],out var limit) ||
                           limit<2 || limit>MaxSeats)throw new InvalidDataException();
                        LobbyLimit=limit;
                        break;
                    case "COUNT":
                        lock(gate){
                            joined=int.Parse(fields[1]);
                            if(joined<1 || joined>players)throw new InvalidDataException();
                            // A pre-game departure shifts the surviving names
                            // down. Do not display the old last seat again.
                            Array.Clear(names,joined,players-joined);
                            soloDeadline=0;
                        }
                        break;
                    case "ROSTER":{
                        if(!staging || live || fields.Length!=2)throw new InvalidDataException();
                        var data=Convert.FromHexString(fields[1]);
                        if(data.Length!=snapshot.Length+(heroNames?rosterNames.Length:0) || data[0]>3)throw new InvalidDataException();
                        for(int j=1;j<snapshot.Length;j+=7)
                            if(data[j]>7 || data[j+2]>=12 || (data[j]!=0 && data[j+1]==0))throw new InvalidDataException();
                        lock(gate){
                            soloDeadline=0;
                            Array.Copy(data,snapshot,snapshot.Length);
                            if(heroNames)Array.Copy(data,snapshot.Length,rosterNames,0,rosterNames.Length);
                            pending=0;
                            rosterSeen=true;
                        }
                        break;
                    }
                    case "PREPARE":
                        if(!staging || live || fields.Length!=2 || !int.TryParse(fields[1],out int id) || id<=0)
                            throw new InvalidDataException();
                        lock(gate){pending=id;soloDeadline=0;}
                        break;
                    case "LINK":
                        IPEndPoint.TryParse(fields[2], out var endpoint);
                        links[int.Parse(fields[1])] = new Link(Convert.FromHexString(fields[3]), endpoint);
                        break;
                    case "GO":
                        efficient=fields.Length>=5 && fields[^1]=="TRANSPORT1";
                        compact=fields.Length>=5 && fields[4]=="COMPACT1";
                        HostAuthority=fields.Length==4+(compact?1:0)+(efficient?1:0) &&
                            fields[1]=="ISOLATION" && fields[2]=="AUTH3";
                        if(efficient && (!offerTransport || !HostAuthority))
                            throw new InvalidDataException("Invalid transport negotiation");
                        if(compact && (!HostAuthority || !offerCompact || !fiveCapable || joined<=4))
                            throw new InvalidDataException("Invalid compact controller negotiation");
                        if(live || (HostAuthority && (!offerAuthority || !canonicalSimulation || !versioned)))
                            throw new InvalidDataException("Invalid authority negotiation");
                        if(HostAuthority){
                            resumeTicket=Convert.FromHexString(fields[3]);
                            if(resumeTicket.Length!=24)throw new InvalidDataException("Invalid session ticket");
                        }
                        isolation=HostAuthority || fields.Length==2 && fields[1]=="ISOLATION";
                        recovery=isolation || fields.Length==2 && fields[1]=="RECOVERY";
                        if ((expanded && !adjustable && joined!=capacity) || (joined>4 && recovery && !(isolation && expanded && canPark)) ||
                            joined < 1 || joined > players || seat >= joined) throw new InvalidDataException();
                        players = joined;
                        for (int i = 0; i < links.Length; i++)
                            if ((links[i] != null) != (i < players && i != seat)) throw new InvalidDataException();
                        _ = Punch(); live = true; break;
                    case "LOST":
                        if(!live || !recovery || fields.Length!=2 || !int.TryParse(fields[1],out int lost) ||
                           lost<=0 || lost>=players || lost==seat)throw new InvalidDataException();
                        lock(gate){
                            disconnected|=1<<lost;
                            Monitor.PulseAll(gate);
                        }
                        Console.Error.WriteLine($"[room] P{lost+1} lost connection");
                        break;
                    default: throw new InvalidDataException();
                }
            }
        }
        catch (Exception ex) {
            if(HostAuthority && !Failed)Console.Error.WriteLine($"[room] authority link P{seat+1} input={tick} failed: {ex.Message}");
            System.Diagnostics.Debug.WriteLine(ex.Message);
        }
        finally { Dispose(); }
    }
    async Task Discover(string host, int port, byte[] token)
    {
        try
        {
            var ip = (await Dns.GetHostAddressesAsync(host, AddressFamily.InterNetwork, stop.Token)).First();
            var server = new IPEndPoint(ip, port);
            using var socket = new UdpClient(0);
            udp = socket;
            async Task Register()
            {
                while (!Failed && !live)
                {
                    await socket.SendAsync(token, server, stop.Token);
#if ROOM_TESTS
                    Interlocked.Add(ref TestWireBytes,token.Length);
#endif
                    await Task.Delay(3000, stop.Token);
                }
            }
            var registering = Register();
            while (!Failed)
            {
                var msg = await socket.ReceiveAsync(stop.Token);
                #if ROOM_TESTS
                Interlocked.Add(ref TestWireBytes,msg.Buffer.Length);
                if (dropIncoming) continue;
#endif
                if (msg.Buffer.Length == Size) Receive(msg.Buffer, msg.RemoteEndPoint);
                if (registering.IsFaulted) break;
            }
        }
        catch (Exception ex) when (ex is SocketException or InvalidOperationException or OperationCanceledException) { }
        finally
        {
            udp = null;
            foreach (var link in links) link?.FallBack();
        }
    }
    byte[] Encode(int target, byte[] payload)
    {
        var data = new byte[30+payload.Length];
        EncodeInto(target,payload,data);
        return data;
    }
    void EncodeInto(int target,ReadOnlySpan<byte> payload,Span<byte> data)
    {
        data[0] = (byte)seat; data[1] = (byte)target;
        RandomNumberGenerator.Fill(data.Slice(2, 12));
        using var aes = new AesGcm(links[target]!.Key, 16);
        aes.Encrypt(data.Slice(2,12),payload,data[30..],data.Slice(14,16),data[..2]);
    }
    // Ordered broadcasts of commands, state and outcomes. The outer discriminator
    // avoids collisions with fixed-size input packets; the authenticated inner
    // header binds the data to its generation, area and room-lifetime serial.
    internal const int AuthorityLimit=65536;
    const int AuthorityHeader=20, AuthorityMagic=-2201, StateRequest=-2202;
    internal const uint RequestMagic=0x32515243;
    int refreshAfterResume;
    readonly (int Revision,uint Area,uint Serial,uint Reasons,uint Bags)[] requests=new (int,uint,uint,uint,uint)[MaxSeats];

    // A guest can request a fresh snapshot, never upload replacement state.
    // The host supplies every value, including those in a requested bag.
    async Task RequestRefresh(uint area,uint serial,byte[] local){
        uint reasons=0,bags=0;
        if(local.Length==12 && BitConverter.ToUInt32(local)==RequestMagic){
            reasons=BitConverter.ToUInt32(local,4);
            bags=BitConverter.ToUInt32(local,8);
            if(reasons>7 || (bags>>(players*3))!=0)throw new InvalidDataException("Impossible refresh flags");
        }
        if(Interlocked.Exchange(ref refreshAfterResume,0)!=0)reasons|=8;
        if(reasons==0)return;
        var request=new byte[Payload];
        BitConverter.TryWriteBytes(request,StateRequest);
        BitConverter.TryWriteBytes(request.AsSpan(4),generation);
        BitConverter.TryWriteBytes(request.AsSpan(8),area);
        BitConverter.TryWriteBytes(request.AsSpan(12),serial);
        BitConverter.TryWriteBytes(request.AsSpan(16),reasons);
        BitConverter.TryWriteBytes(request.AsSpan(20),bags);
        await Send(Encode(0,request));
    }
    internal (uint Reasons,uint Bags) TakeRefresh(uint area){
        if(seat!=0 || !HostAuthority)return default;
        uint reasons=Interlocked.Exchange(ref refreshAfterResume,0)!=0?8u:0u,bags=0;
        lock(gate){
            for(int i=1;i<players;i++){
                ref var entry=ref requests[i];
                if(entry.Revision==generation && entry.Area==area && !Disconnected(i)){
                    reasons|=entry.Reasons;
                    bags|=entry.Bags;
                }
                entry.Reasons=entry.Bags=0;
            }
        }
        return (reasons,bags);
    }
    internal bool HostAuthority { get; private set; }
    bool compact,efficient;
#if ROOM_TESTS
    internal bool offerTransport=true;
    internal bool TestEfficient=>efficient;
    internal bool offerCompact=true;
    internal int TestControllerPacketSize;
#else
    const bool offerTransport=true;
    const bool offerCompact=true;
#endif
    uint authoritySent,authorityReceived;
    // A missing ordered record may contain a one-shot action. Keep following
    // records private until the exact encrypted original has been replayed.
    readonly Dictionary<uint,(int Revision,uint Area,uint Serial,byte[] State,bool Delta)> heldStates=new();
    // rta_authority.inc: opening header followed by authorityHeroes::State.
    // Keep the base private: the native caller owns the returned array.
    const int DeltaMagic=-2203, OpeningHeader=64, HeroBytes=784;
    readonly byte[] previousHeroes=new byte[HeroBytes];
    int heroRevision=-1;
    uint heroArea;
    static bool Opening(ReadOnlySpan<byte> state,uint serial,uint area) =>
        state.Length>=OpeningHeader+HeroBytes && BitConverter.ToUInt32(state)==0x32415243 &&
        BitConverter.ToUInt32(state[4..])==serial && BitConverter.ToUInt32(state[8..])==area;
    void RememberHeroes(ReadOnlySpan<byte> state,int revision,uint area){
        state.Slice(OpeningHeader,HeroBytes).CopyTo(previousHeroes);
        heroRevision=revision;
        heroArea=area;
    }
    void ToggleHeroes(Span<byte> state){
        var heroes=state.Slice(OpeningHeader,HeroBytes);
        for(int i=0;i<heroes.Length;i++)heroes[i]^=previousHeroes[i];
    }
    // Never delta a full checkpoint or refresh. Choose the smaller encoding
    // after compression, keeping the original payload available on failure.
    int PackHeroes(byte[] local,uint serial,uint area,byte[] payload,int length){
        if(!efficient || !Opening(local,serial,area))return length;
        if(heroRevision==generation && heroArea==area &&
           BitConverter.ToUInt32(local,44)==HeroBytes && BitConverter.ToUInt32(local,52)==0){
            var pool=System.Buffers.ArrayPool<byte>.Shared;
            var scratch=pool.Rent(local.Length+length);
            try{
                var delta=scratch.AsSpan(0,local.Length);
                local.CopyTo(delta);
                ToggleHeroes(delta);
                var compressed=scratch.AsSpan(local.Length,length);
                if(System.IO.Compression.BrotliEncoder.TryCompress(delta,compressed,out int used,1,16) && used<length){
                    BitConverter.TryWriteBytes(payload,DeltaMagic);
                    compressed[..used].CopyTo(payload.AsSpan(AuthorityHeader));
#if ROOM_TESTS
                    TestDeltaSavings+=(length-used)*(players-1);
#endif
                    length=used;
                }
            }finally{pool.Return(scratch,clearArray:true);}
        }
        RememberHeroes(local,generation,area);
        return length;
    }
#if ROOM_TESTS
    internal long TestDeltaSavings;
    internal uint TestSkipSerial;
    internal int TestStateReplays;
#endif
    readonly System.Threading.Channels.Channel<(int Revision,uint Area,uint Serial,byte[] State)> authoritative =
        System.Threading.Channels.Channel.CreateBounded<(int,uint,uint,byte[])>(32);
    void ReceiveAuthority(ReadOnlySpan<byte> data)
    {
        if(!live || !HostAuthority || seat==0 || data.Length<30+AuthorityHeader ||
           data[0]!=0 || data[1]!=seat || links[0] is not Link host)
            throw new InvalidDataException("Unnegotiated state or incorrect sender");
        var plain=new byte[data.Length-30];
        using(var aes=new AesGcm(host.Key,16))
            aes.Decrypt(data.Slice(2,12),data[30..],data.Slice(14,16),plain,data[..2]);
        int revision=BitConverter.ToInt32(plain,4), size=BitConverter.ToInt32(plain,16);
        uint area=BitConverter.ToUInt32(plain,8),serial=BitConverter.ToUInt32(plain,12);
        int magic=BitConverter.ToInt32(plain);
        bool delta=efficient && magic==DeltaMagic;
        if((!delta && magic!=AuthorityMagic) || size is <0 or >AuthorityLimit ||
           revision<0 || serial==0)throw new InvalidDataException("Malformed host state");
        if(serial<=authorityReceived)return; // replayed after an interrupted connection
        if(serial-authorityReceived>32)throw new InvalidDataException($"Host state outside replay window {authorityReceived} -> {serial}");
#if ROOM_TESTS
        if(serial==TestSkipSerial){ TestSkipSerial=0;return; }
#endif
        var payload=plain.AsSpan(AuthorityHeader);
        byte[] state=new byte[size];
        if(payload.Length==size)payload.CopyTo(state);
        else if(payload.Length>size || !System.IO.Compression.BrotliDecoder.TryDecompress(payload,state,out int written) ||
                written!=size)throw new InvalidDataException("Bad compressed host state");
        heldStates.TryAdd(serial,(revision,area,serial,state,delta));
        while(heldStates.Remove(authorityReceived+1,out var record)){
            // Apply only in serial order: a replay may fill an earlier gap.
            bool opening=efficient && Opening(record.State,record.Serial,record.Area);
            if(record.Delta){
                if(!opening || heroRevision!=record.Revision || heroArea!=record.Area ||
                   BitConverter.ToUInt32(record.State,44)!=HeroBytes)
                    throw new InvalidDataException("Missing character delta base");
                ToggleHeroes(record.State);
            }
            if(opening)RememberHeroes(record.State,record.Revision,record.Area);
            if(!authoritative.Writer.TryWrite((record.Revision,record.Area,record.Serial,record.State)))
                throw new IOException("Host state window exceeded");
            authorityReceived=record.Serial;
        }
    }
    internal async Task<byte[]> ExchangeAuthority(uint area,uint serial,byte[] local)
    {
        if(!HostAuthority || !live || Failed || !discLoop || Revision!=generation ||
           local.Length>AuthorityLimit || serial==0 || serial!=authoritySent+1)
            throw new InvalidDataException($"Unexpected authority exchange {serial}, last {authoritySent}, generation {generation}");
#if ROOM_TESTS
        if(testReconnect && ((serial==300 && seat==players-1) || (serial==600 && seat==0))){
            int previous=Volatile.Read(ref TestReconnections);
            TestDropWebSocket();
            long until=Environment.TickCount64+4000;
            while(Volatile.Read(ref TestReconnections)==previous && !Failed && Environment.TickCount64<until)
                await Task.Delay(5);
            if(Failed || Volatile.Read(ref TestReconnections)==previous)
                throw new IOException($"Failed forced reconnect P{seat+1} serial={serial}");
            Console.Error.WriteLine($"[room] forced reconnect resumed P{seat+1} serial={serial} generation={generation}");
        }
#endif
        if(seat==0){
            var payload=new byte[AuthorityHeader+local.Length];
            BitConverter.TryWriteBytes(payload,AuthorityMagic);
            BitConverter.TryWriteBytes(payload.AsSpan(4),generation);
            BitConverter.TryWriteBytes(payload.AsSpan(8),area);
            BitConverter.TryWriteBytes(payload.AsSpan(12),serial);
            BitConverter.TryWriteBytes(payload.AsSpan(16),local.Length);
            int length=local.Length;
            if(local.Length>=256 && System.IO.Compression.BrotliEncoder.TryCompress(local,payload.AsSpan(AuthorityHeader),
               out int packed,quality:1,window:16) && packed<length)length=packed;
            else local.CopyTo(payload,AuthorityHeader);
            length=PackHeroes(local,serial,area,payload,length);
            // Single socket write, individual encrypted copies for each seat.
            int stride=30+AuthorityHeader+length;
            var batch=new byte[1+stride*(players-1)];
            batch[0]=250;
            for(int i=1;i<players;i++){
                var data=batch.AsSpan(1+stride*(i-1),stride);
                EncodeInto(i,payload.AsSpan(0,length+AuthorityHeader),data);
            }
            await Send(batch);
            authoritySent=serial;
            return local;
        }
        using var deadline=CancellationTokenSource.CreateLinkedTokenSource(stop.Token);
        deadline.CancelAfter(29000);
        try {
            await RequestRefresh(area,serial,local);
            using var probe=CancellationTokenSource.CreateLinkedTokenSource(deadline.Token);
            probe.CancelAfter(650);
            try {await authoritative.Reader.WaitToReadAsync(probe.Token);}
            catch(OperationCanceledException) when(!deadline.IsCancellationRequested){
                // A late host may still be computing this record. The relay
                // only replays an existing encrypted copy for this same seat.
                var replay=new byte[5];
                replay[0]=248;
                BitConverter.TryWriteBytes(replay.AsSpan(1),serial);
                await Send(replay);
#if ROOM_TESTS
                ++TestStateReplays;
#endif
            }
            var next=await authoritative.Reader.ReadAsync(deadline.Token);
            if(next.Serial!=serial || next.Revision!=generation || next.Area!=area)
                throw new RoomFailure(3,$"Host state expected {generation}/{area:X8}/{serial}, got {next.Revision}/{next.Area:X8}/{next.Serial}");
            authoritySent=serial;
            return next.State;
        }
        catch(OperationCanceledException){
            throw new RoomFailure(Failed?(byte)4:(byte)2,$"P{seat+1} lost host state at {generation}/{area:X8}/{serial}");
        }
    }
    bool Datagram(Link link, byte[] bytes)
    {
        if (link.Endpoint == null || udp == null) return false;
        try {
            if(udp?.Send(bytes, bytes.Length, link.Endpoint)!=bytes.Length)return false;
#if ROOM_TESTS
            Interlocked.Add(ref TestWireBytes,bytes.Length);
#endif
            return true;
        }
        catch (Exception ex) when (ex is SocketException or ObjectDisposedException) { return false; }
    }
    void Probe(int target, int kind)
    {
        byte[] payload = new byte[Payload];
        BitConverter.TryWriteBytes(payload, kind);
        Datagram(links[target]!, Encode(target, payload));
    }
#if ROOM_TESTS
    internal static async Task TestBlockedWriter()
    {
        using var room=new OnlineRoom();
        await room.writer.WaitAsync();
        try {
            await room.Send([1],40).WaitAsync(TimeSpan.FromSeconds(3));
            throw new Exception("Blocked writer did not time out");
        }
        catch(RoomFailure failure) when(failure.Status==2 && room.Failed && room.writer.CurrentCount==0) {}
        finally { room.writer.Release(); }
    }
    internal static long TestWireBytes;
    internal static long TestRelayBytes,TestRelayMessages,TestStateBytes;
    internal int TestReconnections;
    bool testReconnect;
    internal void TestDropWebSocket()=>ws.Abort();
    internal int TestRetries;
    internal int TestInputTimeoutMs = 30000;
    // Simulate a NAT silently dropping inbound UDP without a local socket error.
    volatile bool dropIncoming;
    internal void LoseUdp() => dropIncoming = true;
#endif
    async Task Punch()
    {
        for (int pass = 0; pass < 10 && !Failed; pass++)
        {
            for (int i = 0; i < players; i++) if (links[i] is { Direct: false, RelayRequired: false }) Probe(i, -1);
            await Task.Delay(100);
        }
    }
    void ReceiveBundle(ReadOnlySpan<byte> bytes)
    {
        int count=0;
        while(!bytes.IsEmpty){
            if(++count>8 || bytes.Length<2)throw new InvalidDataException("Invalid controller bundle");
            int n=System.Buffers.Binary.BinaryPrimitives.ReadUInt16LittleEndian(bytes);
            bytes=bytes[2..];
            if(bytes.Length<n || !(PipeSeats>4 ? n==FivePacket || (compact && n==CompactPacket) : n==Size))
                throw new InvalidDataException("Invalid bundled controller size");
            Receive(bytes[..n],null);
            ++receivedPackets;
            bytes=bytes[n..];
        }
        if(count<2)throw new InvalidDataException("Incomplete controller bundle");
    }
    void Receive(ReadOnlySpan<byte> data, IPEndPoint? from)
    {
        int sender = data[0];
        if (sender >= players || data[1] != seat || links[sender] is not Link link) return;
        if (from != null && !from.Equals(link.Endpoint)) return;
        Span<byte> payload = stackalloc byte[data.Length-30];
        try
        {
            using var aes = new AesGcm(link.Key, 16);
            aes.Decrypt(data.Slice(2,12),data[30..],data.Slice(14,16),payload,data[..2]);
        }
        catch (CryptographicException) { return; }
        int index = BitConverter.ToInt32(payload);
        if(data.Length==CompactPacket && index!=ControllerFrame)return;
        if(index==ImportData){
            if(payload.Length!=16+Chunk)return;
        }else if(payload.Length!=Payload && index!=ControllerFrame)return;
        if(index==ConPacket){
            if(from==null && live && players<=4 && snapshot[7] is >=193 and <=196 &&
               !conInbox[sender].Writer.TryWrite(payload.ToArray()))stop.Cancel();
            return;
        }
#if ROOM_TESTS
        if (index == TestDatagram && from == null && testInbox != null)
        {
            testInbox.Writer.TryWrite((sender, payload.ToArray()));
            return;
        }
#endif
        if (index == -1 && from != null) { Probe(sender, -2); return; }
        if (index == -2 && from != null) { if (!link.RelayRequired) link.Direct = true; return; }
        lock (gate)
        {
            if(index==StateRequest){
                if(from!=null || !HostAuthority || seat!=0 || sender==0 || Disconnected(sender) ||
                   BitConverter.ToInt32(payload[4..])!=generation)return;
                var serial=BitConverter.ToUInt32(payload[12..]);
                var area=BitConverter.ToUInt32(payload[8..]);
                var reasons=BitConverter.ToUInt32(payload[16..]);
                var bags=BitConverter.ToUInt32(payload[20..]);
                ref var entry=ref requests[sender];
                if(serial<=entry.Serial || reasons is 0 or >15 || (bags>>(players*3))!=0)return;
                if(entry.Revision!=generation || entry.Area!=area)entry=default;
                entry=(generation,area,serial,entry.Reasons|reasons,entry.Bags|bags);
                return;
            }
            if(index==CharacterCheck && from==null && extended &&
               BitConverter.ToInt32(payload[4..])==generation){
                int frame=BitConverter.ToInt32(payload[8..]);
                if(frame>inputBase && (frame-inputBase)%300==0 && frame>=tick-300 && frame<=tick+History)
                    RegisterCheck(frame,sender,payload.Slice(12,players*4));
                return;
            }
            if(index==LootRoll){
                if(from!=null || sender!=0 || seat==0 || !wantsLoot ||
                   BitConverter.ToInt32(payload[4..])!=generation)return;
                int number=BitConverter.ToInt32(payload[8..]);
                if(number<=rollNumber)return;
                if(number!=rollNumber+1 || rolls.Count>=128)throw new IOException("Item roll sequence mismatch");
                rollNumber=number;
                rolls.Add((BitConverter.ToInt32(payload[12..]),payload.Slice(16,items?52:worldLoot?32:20).ToArray()));
                Monitor.PulseAll(gate);
                return;
            }
            if(index is HostEvent or DatagramStart or DatagramEnd && from == null && sender == 0 && seat != 0)
            {
                if(!hostEvents || BitConverter.ToInt32(payload[4..]) != generation) return;
                int number=BitConverter.ToInt32(payload[8..]);
                if(number <= receivedEvent) return;
                if(number != receivedEvent+1 || pendingEvents.Count >= 64)
                    throw new IOException("Host gameplay event stream interrupted");
                byte[] record;
                if(index==HostEvent) {
                    if(firstFragment!=null) throw new IOException("Incomplete gameplay packet");
                    record=payload[16..].ToArray();
                    if(datagrams) record=[0,..record];
                } else {
                    if(!datagrams) throw new IOException("Unexpected gameplay packet");
                    if(index==DatagramStart) {
                        if(firstFragment!=null) throw new IOException("Duplicate gameplay fragment");
                        firstFragment=payload.ToArray();
                        return;
                    }
                    if(firstFragment==null || !payload[4..16].SequenceEqual(firstFragment.AsSpan(4,12)))
                        throw new IOException("Unmatched gameplay fragment");
                    record=[..firstFragment.AsSpan(16),..payload[16..46]];
                    firstFragment=null;
                    if(record[0]!=0x3f || record[1]!=0xbd || record[29] is <3 or >52 ||
                        record[31]+2!=record[29]) throw new IOException("Invalid gameplay packet");
                }
                receivedEvent=number;
                pendingEvents.Enqueue((BitConverter.ToInt32(payload[12..]),record));
                return;
            }
            if (index == NativeEvent && from == null && sender == 0 && seat != 0)
            {
                int frame = BitConverter.ToInt32(payload[8..]);
                if (gameplay && BitConverter.ToInt32(payload[4..]) == generation &&
                    frame >= tick-8 && frame <= tick+8 && events.Count < 32 &&
                    events.TryAdd((frame,payload[12]),payload[13..].ToArray()))
                    Monitor.PulseAll(gate);
                return;
            }
            if (index is ImportReady or ImportData or ImportDone && from == null)
            {
                ReceiveImport(index, sender, payload);
                return;
            }
            if (index is PartyOffer or PartyAck or PartyCommit && from == null)
            {
                ReceiveParty(index, sender, payload);
                return;
            }
            if (index == EndInput && from == null)
            {
                int next = BitConverter.ToInt32(payload[4..]);
                int cutoff = BitConverter.ToInt32(payload[12..]);
                if (next == generation + 1 && cutoff >= inputBase && cutoff >= tick - Delay &&
                    cutoff <= tick + History && stoppedAt[sender] < 0)
                {
                    stoppedAt[sender] = cutoff;
                    stoppedArea[sender] = BitConverter.ToUInt32(payload[8..]);
                    Monitor.PulseAll(gate);
                }
                return;
            }
            if (index is >= Resume and <= Travel && from == null)
            {
                ReceiveTravel(index, sender, payload);
                return;
            }
            if(index is ControllerFrame or CommandTail){
                if(from!=null)return;
                // The relay counts committed batches for the whole session.
                // Count even the last few old-area packets that can arrive
                // after BeginArea advances the local generation. Buffered
                // early frames must only contribute once.
                if(index==ControllerFrame && isolation && seat==0)++committed[sender];
                // PartyCommit is received on this thread, but validated by
                // the waiting game thread. Keep the wire bytes until the
                // negotiated frame size and command format are both known.
                if(party==null && wantsControllers){
                    if(earlyControllers.Count < MaxSeats * History * 4)
                        earlyControllers.Add((sender,payload.ToArray()));
                }else if(controllers)ReceiveController(index,sender,payload);
                return;
            }
            if(controllers && index>=0)return;
            if (index < inputBase || index < tick - Delay || index > tick + History) return;
            for (int j = 0; j < History && index - j >= Math.Max(inputBase, tick - Delay); j++)
                frames[sender][(index - j) % 32] ??= payload.Slice(4 + 8 * j, 8).ToArray();
            Monitor.PulseAll(gate);
        }
    }
    // Publish only a small preview before GO. Full records use the existing
    // encrypted character exchange after every client accepts the roster.
    byte[] snapshot=new byte[29];
    internal bool WideRoster=>snapshot.Length>29;
    byte[]? published;
    int pending,accepted;
    bool rosterSeen;
    long connectedAt, soloDeadline;
    // Earlier character servers silently ignore a one-seat start. Never
    // abandon the room on timeout alone. Require a second, explicit choice
    // and check membership and the exact advertised card again under gate.
    bool CanStartSolo(byte[] command) =>
        (!expanded || adjustable) && !Failed && !live && rosterSeen && pending==0 && seat==0 && joined==1 &&
        snapshot[0]<3 && snapshot[1]!=0 && command.AsSpan(8,8).SequenceEqual(snapshot.AsSpan(0,8));

    internal OnlineRoom? ConfirmOffline(byte[] command)
    {
        lock(gate){
            if(command[1]!=2 || !CanStartSolo(command) || soloDeadline==0 ||
               Environment.TickCount64<soloDeadline)return null;
            soloDeadline=0;
            var local=new OnlineRoom(true,localCheckpoints){
                players=1,joined=1,live=true,rosterSeen=true
            };
            Array.Copy(snapshot,local.snapshot,local.snapshot.Length);
            return local;
        }
    }
    internal async Task Stage(byte[] command,byte[] reply,byte[]? hero=null,byte[]? namesOut=null)
    {
        if(Failed || command[8]>3)throw new IOException("Lobby unavailable");
        byte[]? outgoing=null;
        lock(gate){
            if(!rosterSeen){
                if(Environment.TickCount64-connectedAt>5000)throw new IOException("Character lobby requires an updated room service");
                reply[0]=3;
                return;
            }
            var card=command[8..16];
            if(seat!=0)card[0]=0;
            byte[] listing=heroNames && hero!=null?[..card,..hero]:card;
            if(adjustable && seat==0 && !live && pending==0 && command[3] is >=2 and <=8){
                outgoing=[4,command[3]];
            }else if(!live && (published==null || !listing.SequenceEqual(published))){
                soloDeadline=0;
                published=listing;
                outgoing=[2,..listing];
            }else if(!live && pending!=0 && accepted!=pending &&
                    (snapshot[7]==0 || CampaignReady() && card[7]==snapshot[7]) &&
                    card.AsSpan(1).SequenceEqual(snapshot.AsSpan(1+7*seat,7)) &&
                    (seat!=0 || card[0]==snapshot[0])){
                accepted=pending;
                outgoing=[3,..BitConverter.GetBytes(pending)];
            }else if(!live && pending==0 && seat==0 && command[1]==1 &&
                     (snapshot[7]==0 || CampaignReady())){
                if(soloDeadline==0){
                    outgoing=[1,(byte)joined,..snapshot];
                    if(CanStartSolo(command))soloDeadline=Environment.TickCount64+2000;
                }
            }
            reply[0]=(byte)(live?2:pending!=0 && accepted==pending?1:0);
            snapshot.CopyTo(reply,1);
            if(namesOut!=null)rosterNames.CopyTo(namesOut,0);
            int soloStatus=1+snapshot.Length;
            reply[soloStatus]=0;
            if(soloDeadline!=0 && CanStartSolo(command))
                reply[soloStatus]=(byte)(Environment.TickCount64<soloDeadline?1:2);
        }
        if(outgoing!=null)await Send(outgoing);
    }

    readonly List<(int sender,byte[] packet)> earlyControllers = new();
    // CON uses only ordered relay delivery. No host file paths or assets on the wire.
    const int ConPacket=-8101;
    readonly System.Threading.Channels.Channel<byte[]>[] conInbox=Enumerable.Range(0,4)
        .Select(_=>System.Threading.Channels.Channel.CreateBounded<byte[]>(8)).ToArray();
    int conTick;
    // Native campaigns stay in the normal controller stream. Older preview
    // clients cannot acknowledge these codes and must never start a peer.
    internal const byte NativeConProtocol=201; // Matches Lobby::conProtocol in the game.
    bool CampaignReady()=>snapshot[7]==NativeConProtocol
        ? snapshot[0]<=1 && joined>=1 && joined<=(expanded ? players : 4) && snapshot[5] is >=2 and <=4 &&
          Enumerable.Range(0,joined).All(i=>snapshot[7*i+7]==snapshot[7] && snapshot[7*i+1]!=0)
        : ConReady();
    bool ConReady()=>snapshot[0]==0 && snapshot[7] is >=193 and <=196 && joined is >=2 and <=4 &&
        snapshot[5] is >=2 and <=4 && Enumerable.Range(0,joined).All(i=>
            snapshot[7*i+7]==snapshot[7] && snapshot[7*i+1] is >=1 and <=7 &&
            snapshot[7*i+2] is >=1 and <=60 && snapshot[7*i+3]<12 && snapshot[7*i+4]==0);

    internal async Task<byte[]> ConRound(byte[] input){
        if(!live || !ConReady() || input.Length is 0 or >60)throw new InvalidDataException("Incompatible CON party");
        var packet=new byte[Payload];
        BitConverter.TryWriteBytes(packet.AsSpan(),ConPacket);
        BitConverter.TryWriteBytes(packet.AsSpan(4),conTick++);
        input.CopyTo(packet,8);
        for(int i=0;i<players;i++)if(i!=seat)await Send(Encode(i,packet));
        using var timeout=CancellationTokenSource.CreateLinkedTokenSource(stop.Token);
        timeout.CancelAfter(conTick<=3?180000:20000);
        var result=new byte[input.Length*players];
        for(int i=0;i<players;i++){
            var peer=i==seat?packet:await conInbox[i].Reader.ReadAsync(timeout.Token);
            if(!packet.AsSpan(0,8).SequenceEqual(peer.AsSpan(0,8)))
                throw new InvalidDataException("Different CON simulation tick");
            Array.Copy(peer,8,result,i*input.Length,input.Length);
        }
        return result;
    }

    internal async Task RunCon(System.Diagnostics.ProcessStartInfo start){
        if(!ConReady() || !live)throw new InvalidDataException("Incompatible CON roster");
        start.ArgumentList.Add(seat.ToString());
        start.ArgumentList.Add(Convert.ToHexString(snapshot.AsSpan(0,1+7*players)));
        start.RedirectStandardInput=start.RedirectStandardOutput=true;
        start.UseShellExecute=false;
        start.CreateNoWindow=true;
        using var child=System.Diagnostics.Process.Start(start)??throw new IOException("CON helper unavailable");
        try{
            bool sentWorld=false;
            while(await child.StandardOutput.ReadLineAsync(stop.Token) is string line){
                if(line=="done"){
                    await child.WaitForExitAsync().WaitAsync(TimeSpan.FromSeconds(10));
                    if(child.ExitCode!=0)throw new IOException("CON save failed");
                    return;
                }
                byte[] reply;
                if(line.StartsWith("world ") && !sentWorld && conTick==1){
                    sentWorld=true;
                    byte[] world=new byte[WorldBytes];
                    var data=Convert.FromHexString(line[6..]);
                    if(data.Length>world.Length || (seat!=0 && data.Length!=0))throw new InvalidDataException();
                    data.CopyTo(world,0);
                    reply=await Campaign(world);
                }else if(line.StartsWith("sync ") && line.Length<=125){
                    reply=await ConRound(Convert.FromHexString(line[5..]));
                }else throw new InvalidDataException("Invalid CON helper message");
                await child.StandardInput.WriteLineAsync(Convert.ToHexString(reply));
            }
            throw new IOException("CON helper closed");
        }finally{
            // Let the helper shut down its viewer and remove local scene files on disconnect.
            if(!child.HasExited){
                try{
                    child.StandardInput.Close();
                    await child.WaitForExitAsync().WaitAsync(TimeSpan.FromSeconds(3));
                }catch(Exception e) when(e is IOException or TimeoutException){
                    if(!child.HasExited)child.Kill(true);
                }
            }
        }
    }
    // Called under gate. Each frame has at most three preceding command tails.
    void ReceiveController(int index,int sender,ReadOnlySpan<byte> payload)
    {
        // Reliable relay delivery is ordered per sender. A variable-sized
        // BD3F tail must arrive before its controller frame.
        if(index==CommandTail && discLoop && PipeSeats==4){
            int at=BitConverter.ToInt32(payload[8..]);
            if(wantsControllers && BitConverter.ToInt32(payload[4..])==generation &&
               at>=inputBase && at>=tick-Delay && at<=tick+History && payload[13] is >=2 and <=CommandBytes)
            {
                // Bound incomplete records even when a sender omits the frame.
                foreach(var key in tails.Keys.Where(k=>k.tick<tick-Delay).ToArray())
                    tails.Remove(key);
                int offset=payload[12], length=payload[13];
                if(offset>=length || offset%PartBytes!=0)return;
                if(offset==0)tails.TryAdd((sender,at),new byte[length+2]);
                if(!tails.TryGetValue((sender,at),out var part) || part.Length!=length+2 || part[0]!=offset)return;
                int size=Math.Min(PartBytes,length-offset);
                payload.Slice(14,size).CopyTo(part.AsSpan(offset+2));
                part[0]=(byte)(offset+size);
                part[1]=(byte)length;
            }
            return;
        }
        if(index==ControllerFrame){
            if(BitConverter.ToInt32(payload[4..])!=generation)return;
            int at=BitConverter.ToInt32(payload[8..]);
            if(at<inputBase || at<tick-Delay || at>tick+History)return;

            if(!wantsControllers || frames[sender][at%32]!=null)return;
            var controller=new byte[FrameSize];
            if(FrameSize==FiveStride){
                if(payload.Length==12+FiveStride)payload[12..].CopyTo(controller);
                else if(compact && payload.Length==CompactPacket-30){
                    // The fresh array restores both omitted zero ranges before
                    // validation and the native whole-frame history digest.
                    payload.Slice(12,48).CopyTo(controller);
                    payload.Slice(60,64).CopyTo(controller.AsSpan(OwnerOffset));
                    payload[^8..].CopyTo(controller.AsSpan(FiveStride-8));
                }else return;
            }else{
                if(payload.Length!=Payload)return;
                payload.Slice(12,Math.Min(FrameSize,48)).CopyTo(controller);
            }
            if(discLoop && PipeSeats==4 && payload[60]!=0){
                if(!tails.Remove((sender,at),out var tail) || tail[1]!=payload[60] || tail[0]!=tail[1])return;
                tail[0]=0;
                tail.CopyTo(controller,48);
            }
            if(!ValidFrame(controller,sender,at))return;
            frames[sender][at%32]=controller;
            Monitor.PulseAll(gate);
            return;
        }
    }

    // An ordinary host starts with PartyOffer (or a legacy pad). A loaded
    // host sends only a length announcement until every guest consents.
    long checkingSince;
    internal byte CampaignOffer()
    {
        lock(gate){
            if(seat==0 || !authority || !live || party!=null)return 0;
            if(importOwners[0]>PipeSeats)return 2;
            if(pendingParty.ContainsKey((PartyOffer,0)) || frames[0][0]!=null)return 0;
            checkingSince=checkingSince==0 ? Environment.TickCount64 : checkingSince;
            return (byte)(Environment.TickCount64-checkingSince<6000 ? 1 : 0);
        }
    }

    internal const int WorldBytes = 0x4bc78;
    // The fixed-size world can be incompressible. Bound both the offer and
    // the receiver by Brotli's worst case for this exact save format.
    internal static readonly int MaxCompressed = System.IO.Compression.BrotliEncoder.GetMaxCompressedLength(WorldBytes);
    int sentCampaign;
    internal byte CampaignProgress()
    {
        lock (gate)
        {
            int size = importOwners[0] - PipeSeats;
            if (!receivingCampaign || size <= 0 || size > MaxOffer) return 0;
            int done = seat == 0 ? sentCampaign : received;
            // The final poll still has to pass the digest and decode checks.
            return (byte)Math.Min(99, 100 * done / size);
        }
    }
    // Campaign consent is one above the highest valid zero-based seat.
    // Preserve the old sentinel 4 except when all five have committed.
    internal async Task<byte[]> Campaign(byte[] world)
    {
        if (world.Length != WorldBytes) throw new IOException("Invalid campaign size");
        byte[] block = new byte[MaxCompressed];
        if (seat == 0)
        {
            if (!System.IO.Compression.BrotliEncoder.TryCompress(world, block, out int length, 5, 20))
                throw new IOException("Unable to compress campaign");
            Array.Resize(ref block, length);
        }
        var restored = DecodeCampaign(await TransferRecord(0, block, true));
        if (seat == 0 && !world.SequenceEqual(restored))
            throw new IOException("Campaign round trip failed");
        return restored;
    }

    internal static byte[] DecodeCampaign(ReadOnlySpan<byte> compressed)
    {
        if (compressed.IsEmpty || compressed.Length > MaxCompressed)
            throw new IOException("Invalid campaign length");
        byte[] restored = new byte[WorldBytes];
        using var decoder = new System.IO.Compression.BrotliDecoder();
        if (decoder.Decompress(compressed, restored, out int consumed, out int written) != System.Buffers.OperationStatus.Done ||
            consumed != compressed.Length || written != WorldBytes)
            throw new IOException("Invalid campaign data");
        return restored;
    }

    internal const int CharacterBytes = 0x4c30;
    const int ImportReady = -12, ImportData = -13, ImportDone = -14;
    // Use the already negotiated full relay envelope for character and
    // campaign data. Small fragments can exceed the world transfer deadline
    // at eight seats because the owner sends a separate copy to each peer.
    int Chunk => (expanded && PipeSeats>4 ? FivePacket-30 : Payload)-16;
    readonly int[] importOwners = Enumerable.Repeat(-1,MaxSeats).ToArray();
    readonly int[] nextOwners = Enumerable.Repeat(-1,MaxSeats).ToArray();
    readonly byte[]?[] importHashes = new byte[MaxSeats][];
    int importId = 1, importing = -1, received;
    byte[]? incoming;
    bool receivingCampaign;

    void ReceiveImport(int kind, int sender, ReadOnlySpan<byte> packet)
    {
        if(sender==seat || BitConverter.ToInt32(packet[8..])!=generation)return;
        int id=BitConverter.ToInt32(packet[4..]);
        int field=BitConverter.ToInt32(packet[12..]);
        // A peer can finish the digest barrier and announce the next hero
        // before the local waiter wakes. Keep one ordered announcement only.
        if(id!=importId){
            if(id==importId+1 && kind==ImportReady && importHashes[sender]!=null &&
                field>=0 && field<players && nextOwners[sender]<0)nextOwners[sender]=field;
            return;
        }
        if (kind == ImportReady && field >= 0 && field <= PipeSeats + MaxOffer && importOwners[sender] < 0)
            importOwners[sender] = field;
        if (kind == ImportData && incoming != null && sender == importing &&
            field == received && received < incoming.Length)
        {
            int total = receivingCampaign ? importOwners[0] - PipeSeats : incoming.Length;
            if (total <= received || total > incoming.Length) return;
            int length = Math.Min(Chunk, total - received);
            packet.Slice(16, length).CopyTo(incoming.AsSpan(received));
            received += length;
        }
        if (kind == ImportDone && field == importing && importing >= 0)
            importHashes[sender] = packet.Slice(16, 32).ToArray();
    }

    internal Task<byte[]> Import(int owner, byte[] local) => TransferRecord(owner, local, false);

    async Task<byte[]> TransferRecord(int owner, byte[] local, bool campaign)
    {
        int purpose = campaign ? PipeSeats + (seat == 0 ? local.Length : 0) : owner;
        if (!live || owner < 0 || owner >= players || (!campaign && local.Length != CharacterBytes))
            throw new IOException("Invalid character import");
        // Reborn schema 1 has only the ruleset identity. Include it inside
        // the existing encrypted record and digest barrier for both transfers.
        if(ExtensionSize!=0){
            local=[1, ..Convert.FromHexString(fingerprint), ..local];
            if(campaign && seat==0)purpose+=ExtensionSize;
        }
        long deadline = Environment.TickCount64 + (campaign ? 90000 : 20000);
        async Task Until(Func<bool> ready)
        {
            for (;;)
            {
                lock (gate) if (ready()) return;
                if (Environment.TickCount64 >= deadline) throw new IOException(campaign ? "Campaign transfer timed out" : "Character import timed out");
                await Task.Delay(5, stop.Token);
            }
        }
        async Task Broadcast(int kind, int field, ReadOnlyMemory<byte> body)
        {
            var packet = new byte[kind==ImportData ? 16+Chunk : Payload];
            BitConverter.TryWriteBytes(packet.AsSpan(), kind);
            BitConverter.TryWriteBytes(packet.AsSpan(4), importId);
            BitConverter.TryWriteBytes(packet.AsSpan(8), generation);
            BitConverter.TryWriteBytes(packet.AsSpan(12), field);
            body.CopyTo(packet.AsMemory(16));
            for (int i=0; i<players; ++i)
                if (i != seat) await Send(Encode(i, packet));
        }
        // Campaign allocates its own guest buffer. Character imports must
        // still leave the caller's local character untouched.
        var result = seat == owner || campaign ? local : new byte[local.Length];
        lock (gate)
        {
            receivingCampaign = campaign;
            sentCampaign = 0;
            importing = owner;
            importOwners[seat] = purpose;
            incoming = seat == owner ? null : result;
        }
        await Broadcast(ImportReady, purpose, ReadOnlyMemory<byte>.Empty);
        await Until(() => importOwners.Take(players).All(x => x >= 0));
        // A late consent must leave time for the full paced four-seat transfer.
        if (campaign) deadline = Environment.TickCount64 + 90000;
        int size;
        lock (gate)
        {
            size = campaign ? importOwners[0] - PipeSeats : CharacterBytes + ExtensionSize;
            if (size < 1 || size > local.Length ||
                importOwners.Take(players).Skip(campaign ? 1 : 0).Any(x => x != (campaign ? PipeSeats : owner)))
                throw new IOException("Room members chose incompatible import modes");
        }
        if (seat == owner)
        {
            for (int offset=0; offset<size; offset+=Chunk)
            {
                await Broadcast(ImportData, offset, local.AsMemory(offset, Math.Min(Chunk, size-offset)));
                if (campaign) lock (gate) sentCampaign = Math.Min(size, offset + Chunk);
                // Leave headroom under the room service's 600 packets/second.
                if (offset / Chunk % 10 == 9) await Task.Delay(28 * (players-1), stop.Token);
            }
        }
        else
        {
            await Until(() => received >= size);
            lock (gate)
            {
                incoming = null;
                if (received != size) throw new IOException("Invalid import length");
                Array.Resize(ref result, size);
            }
        }
        if(ExtensionSize!=0 && (result.Length<=ExtensionSize || result[0]!=1 ||
            !result.AsSpan(1,32).SequenceEqual(Convert.FromHexString(fingerprint))))
            throw new IOException("Incompatible content extension");
        var digest = SHA256.HashData(result);
        lock (gate) importHashes[seat] = digest;
        await Broadcast(ImportDone, owner, digest);
        await Until(() => importHashes.Take(players).All(x => x != null));
        lock (gate)
        {
            if (importHashes.Take(players).Any(x => !digest.SequenceEqual(x!)))
                throw new IOException(campaign ? "Campaign digest mismatch" : "Character digest mismatch");
            nextOwners.CopyTo(importOwners,0);
            Array.Fill(nextOwners,-1);
            Array.Clear(importHashes);
            incoming = null;
            importing = -1;
            received = 0;
            importId++;
        }
        return ExtensionSize==0 ? result : result[ExtensionSize..];
    }

    const int PartyOffer = -9, PartyAck = -10, PartyCommit = -11;
    readonly bool authority = Environment.GetEnvironmentVariable("RTA_PARTY_V1") != "0";
    sealed record Party(Guid Session, int Revision, uint Area, int[] Slots);
    Party? party;
    readonly Dictionary<(int kind, int sender), byte[]> pendingParty = new();
    internal int PartySlot => party?.Slots[seat] ?? -1;
    internal Guid SessionId => party?.Session ?? Guid.Empty;
    internal uint CommittedArea => party?.Area ?? 0;
    internal int Revision => party?.Revision ?? -1;

    void ReceiveParty(int kind, int sender, ReadOnlySpan<byte> packet)
    {
        if (!authority || (kind == PartyAck ? seat != 0 || sender == 0 : seat == 0 || sender != 0)) return;
        if (BitConverter.ToInt32(packet[4..]) != generation || generation <= Revision) return;
        if (pendingParty.TryAdd((kind, sender), packet[4..].ToArray()))
            Monitor.PulseAll(gate);
    }

    byte[] WaitParty(int kind, int sender, long deadline)
    {
        lock (gate)
        {
            while (true)
            {
                if (Failed)
                    throw new IOException($"Party connection lost on P{seat+1} waiting for P{sender+1} message {kind}, generation {generation}");
                if (pendingParty.Remove((kind, sender), out var body)) return body;
                if(kind==PartyAck && Disconnected(sender))return [];
                if (Environment.TickCount64 >= deadline)
                    throw new IOException($"Party handshake timed out on P{seat+1} waiting for P{sender+1} message {kind}, generation {generation}");
                Monitor.Wait(gate, 50);
            }
        }
    }

    // Optional native record in reserved bytes of the initial encrypted
    // party offer. Older peers already echo the whole offer unchanged.
    byte[]? nativeOffer;
    bool liveRequested, liveCommitted, wantsGameplay, gameplay, wantsExtended, extended;
    // Ordered WebSocket messages, independent of the guest's local producers.
    const int HostEvent = -17;
    bool wantsHostEvents, hostEvents, wantsDatagrams, datagrams;
    const int DatagramStart=-19, DatagramEnd=-20, ControllerFrame=-21;
    bool wantsControllers, controllers, wantsGold, gold, wantsLoot, loot, wantsCombat, combat, wantsDrops, drops, wantsWorldLoot, worldLoot, wantsItems, items, wantsIntent, pickupIntent;
    bool wantsDisc, discLoop;
    // 31DE70 permits 121 text bytes plus five bytes of metadata
    // and a two-byte record header. Preserve that command atomically.
    const int CommandBytes=128, PartBytes=Payload-14;
    // Each additional player sends its controller, command and actor update in
    // one relay packet. The one-byte pipe command uses a format identifier.
    const int FiveStride=370, FivePacket=30+12+FiveStride;
    // rta_room.cpp: 48 pad bytes, command tail, projection::Extension
    // (64-byte owner, 120 reserved bytes, tick and digest).
    const int OwnerOffset=50+CommandBytes, CompactPacket=30+12+48+64+8;
    internal int FrameSize => !discLoop ? 36 : PipeSeats>4 ? FiveStride : 50+CommandBytes;
    internal int FrameFormat => FrameSize switch { 36=>0, FiveStride=>242, _=>FrameSize };
    const int CommandTail=-103;
    readonly Dictionary<(int seat,int tick),byte[]> tails=new();
    byte[]? firstFragment;
    int sentEvent, receivedEvent;
    readonly Queue<(int Frame, byte[] Record)> pendingEvents = new();
    const int NativeEvent = -15, CharacterCheck = -16;
    // Compare like ticks only. No barrier or wait on the simulation thread.
    readonly Dictionary<int,byte[][]> checks = new();
    int checkedTick;
    int checkResult;
#if ROOM_TESTS
    internal int TestCheckResult {get {lock(gate)return checkResult;}}
#endif
    void RegisterCheck(int frame,int sender,ReadOnlySpan<byte> data)
    {
        if(frame<=checkedTick || sender<0 || sender>=players)return;
        if(!checks.TryGetValue(frame,out var rows))
            checks[frame]=rows=new byte[players][];
        rows[sender]??=data.ToArray();
        for(int i=0;i<players;i++)if(!Retired(i) && !Disconnected(i) && rows[i]==null)return;
        checkedTick=frame;
        int mismatch=0;
        for(int i=0;i<players;i++){
            for(int peer=1;peer<players;peer++)
                if(!Retired(peer) && !Disconnected(peer) && !rows[peer].AsSpan(i*4,4).SequenceEqual(rows[0].AsSpan(i*4,4)))
                    mismatch|=1<<i;
        }
        checkResult=1|(mismatch<<1);
        checks.Remove(frame);
        Console.Error.WriteLine($"[party] character check {frame} mask {mismatch}");
    }
    internal async Task<int> CheckCharacters(byte[] data)
    {
        if(!extended || tick<=inputBase || (tick-inputBase)%300!=0)return 0;
        var packet=new byte[Payload];
        BitConverter.TryWriteBytes(packet,CharacterCheck);
        BitConverter.TryWriteBytes(packet.AsSpan(4),generation);
        BitConverter.TryWriteBytes(packet.AsSpan(8),tick);
        data.AsSpan(0,players*4).CopyTo(packet.AsSpan(12));
        lock(gate){
            foreach(int key in checks.Keys.Where(k=>k<tick-300).ToArray()) checks.Remove(key);
            RegisterCheck(tick,seat,data.AsSpan(0,players*4));
        }
        for(int i=0;i<players;i++)if(i!=seat)await Send(Encode(i,packet));
        lock(gate)return checkedTick>=tick-300?checkResult:0;
    }
    readonly Dictionary<(int frame,byte order),byte[]> events = new();
    int eventTick = -1, ordinal;
    // One host event per original dispatch. Match by area, input tick and
    // order, never by the next available packet after a missed interaction.
    // The original drop function needs its roll before it allocates objects.
    // Keep these separate from the pad-hook queue to preserve event ordering.
    const int LootRoll=-22;
    readonly List<(int Frame,byte[] Roll)> rolls=new();
    int rollNumber;
    async Task<byte[]> DropRoll(byte[] local)
    {
        if(!loot) throw new IOException("Item sync unavailable");
        if(seat==0){
            var packet=new byte[Payload];
            BitConverter.TryWriteBytes(packet,LootRoll);
            BitConverter.TryWriteBytes(packet.AsSpan(4),generation);
            BitConverter.TryWriteBytes(packet.AsSpan(8),++rollNumber);
            BitConverter.TryWriteBytes(packet.AsSpan(12),tick);
            Array.Copy(local,0,packet,16,items?52:worldLoot?32:20);
            for(int peer=1;peer<players;peer++) await Send(Encode(peer,packet));
            return local;
        }
        lock(gate){
            long deadline=Environment.TickCount64+600;
            // Enemies can die in opposite orders within a tick.
            while(!Failed){
                int best=-1;
                float nearest=16;
                for(int i=0;i<rolls.Count;i++){
                    var (frame,data)=rolls[i];
                    if(Math.Abs((long)frame-tick)>8 || !data.AsSpan(0,4).SequenceEqual(local.AsSpan(0,4)))continue;
                    float distance=0;
                    for(int j=4;j<16;j+=4){
                        float d=BitConverter.ToSingle(local,j)-BitConverter.ToSingle(data,j);
                        distance+=d*d;
                    }
                    if(distance<=nearest && (best<0 || distance<nearest)){best=i;nearest=distance;}
                }
                if(best>=0){
                    rolls[best].Roll.CopyTo(local,0);
                    rolls.RemoveAt(best);
                    return local;
                }
                long left=deadline-Environment.TickCount64;
                if(left<=0)break;
                Monitor.Wait(gate,(int)left);
            }
            return new byte[local.Length];
        }
    }

    internal async Task<byte[]> HostCommand(byte mode,byte[] local)
    {
        var result=new byte[local.Length];
        if(!hostEvents) return result;
        if(mode==6)return await DropRoll(local);
        if(mode==3) {
            BitConverter.TryWriteBytes(result, TakeTravelRequest());
            return result;
        }
        if(mode==4 && datagrams && seat==0){
            int number=++sentEvent;
            foreach(int part in new[]{DatagramStart,DatagramEnd}){
                var fragment=new byte[Payload];
                BitConverter.TryWriteBytes(fragment,part);
                BitConverter.TryWriteBytes(fragment.AsSpan(4),generation);
                BitConverter.TryWriteBytes(fragment.AsSpan(8),number);
                BitConverter.TryWriteBytes(fragment.AsSpan(12),tick);
                if(part==DatagramStart) Array.Copy(local,0,fragment,16,52);
                else Array.Copy(local,52,fragment,16,30);
                for(int peer=1;peer<players;peer++) await Send(Encode(peer,fragment));
            }
            return local;
        }
        if(mode==(datagrams?5:2) && seat!=0) {
            lock(gate) {
                if(pendingEvents.TryPeek(out var next) && next.Frame<=tick)
                    pendingEvents.Dequeue().Record.CopyTo(result,0);
            }
        } else if(mode==1 && seat==0 && local[1] is >0 and <=50) {
            var packet=new byte[Payload];
            BitConverter.TryWriteBytes(packet,HostEvent);
            BitConverter.TryWriteBytes(packet.AsSpan(4),generation);
            BitConverter.TryWriteBytes(packet.AsSpan(8),++sentEvent);
            BitConverter.TryWriteBytes(packet.AsSpan(12),tick);
            Array.Copy(local,0,packet,16,52);
            for(int peer=1;peer<players;peer++) await Send(Encode(peer,packet));
            return local;
        }
        return result;
    }
    internal async Task<byte[]> Gameplay(byte[] local)
    {
        var fallback = new byte[55];
        if (!gameplay || local.Length != 55 || local[1] is 0 or >53) return fallback;
        if (eventTick != tick) { eventTick=tick; ordinal=0; }
        if (ordinal >= 16) return fallback;
        byte order=(byte)ordinal++;
        if (seat == 0)
        {
            var packet = new byte[Payload];
            BitConverter.TryWriteBytes(packet,NativeEvent);
            BitConverter.TryWriteBytes(packet.AsSpan(4),generation);
            BitConverter.TryWriteBytes(packet.AsSpan(8),tick);
            packet[12]=order;
            local.CopyTo(packet,13);
            for(int peer=1;peer<players;peer++) await Send(Encode(peer,packet));
            return local;
        }
        lock(gate)
        {
            long deadline=Environment.TickCount64+160;
            while(true)
            {
                if(events.Remove((tick,order),out var data)) return data;
                long left=deadline-Environment.TickCount64;
                if(left<=0 || Failed) return fallback;
                Monitor.Wait(gate,(int)left);
            }
        }
    }
    internal async Task FirstLiveSample(byte[] command, byte[] reply)
    {
        liveRequested = true;
        wantsGameplay = command[2] == 1;
        wantsExtended = wantsGameplay && command[3] == 1;
        wantsHostEvents = wantsExtended && command[4] == 1;
        wantsDatagrams = wantsHostEvents && command[5]==1;
        wantsControllers = wantsDatagrams && command[6]==1 && relayOnly;
        wantsGold = wantsControllers && command[7] is >=1 and <=12;
        wantsLoot = wantsGold && command[7]>=2;
        wantsCombat = wantsLoot && command[7]>=4;
        wantsDrops = wantsCombat && command[7]>=5;
        wantsWorldLoot = wantsDrops && command[7]>=6;
        wantsItems = wantsWorldLoot && command[7]>=7;
        wantsIntent = wantsItems && command[7] is 10 or 11 or 12;
        wantsDisc = wantsIntent && command[7]==12;
        await Sample(command[8..16], reply);
        if(canonicalSimulation && !discLoop)throw new InvalidDataException("US simulation requires lockstep");
        if (liveCommitted && tick == 1 && reply.AsSpan(0,8).SequenceEqual(Neutral))
            reply[0] = discLoop ? (canonicalSimulation ? (byte)0xe4 : (byte)0xe3) :
                pickupIntent ? (byte)0xe2 : items ? (byte)0xdf : worldLoot ? (byte)0xde : drops ? (byte)0xdd : combat ? (byte)0xdc : loot ? (byte)0xdb : gold ? (byte)0xda : controllers ? (byte)0xd9 : datagrams ? (byte)0xd8 : hostEvents ? (byte)0xd7 : extended ? (byte)0xd6 : gameplay ? (byte)0xd5 : (byte)0xd4;
        if(HostAuthority && reply[0]==0xe4)reply[1]=0xa3;
    }
    internal async Task FirstSampleProbe(byte[] command, byte[] reply)
    {
        if (authority && party == null && seat == 0 && command[3] == 4)
            nativeOffer = command[2..8];
        await Sample(command[8..16], reply);
        if (nativeOffer != null && tick == 1 && reply.AsSpan(0,8).SequenceEqual(Neutral))
        {
            reply[0] = 0xd3;
            reply[1] = 1;
            nativeOffer.CopyTo(reply,2);
        }
    }

    async Task CommitParty(uint area)
    {
        // Native offers occupy bytes 34..39, directly after the four retail
        // slots. Larger rooms use the final eight bytes for their slots.
        int slotStart=30;
        byte schema=1;
        if(players>4){slotStart=60;schema=2;}
        // Initial samples arrive independently after native save/roster setup.
        // Later commits already have a synchronized travel barrier.
        long deadline = Environment.TickCount64 + (party == null ? 30000 : 8000);
        var packet = new byte[Payload];
        async Task Emit(int kind, int peer)
        {
            BitConverter.TryWriteBytes(packet, kind);
            await Send(Encode(peer, packet));
        }
        if (seat == 0)
        {
            BitConverter.TryWriteBytes(packet.AsSpan(4), generation);
            BitConverter.TryWriteBytes(packet.AsSpan(8), area);
            (party?.Session ?? Guid.NewGuid()).TryWriteBytes(packet.AsSpan(12));
            packet[28] = (byte)players;
            packet[29] = schema;
            if (generation == 0 && nativeOffer != null) nativeOffer.CopyTo(packet,34);
            // Old peers echo the offer unchanged. Require a positive vote
            // from every guest before committing the native save extension.
            if (generation == 0 && liveRequested) packet[40] = 1;
            // Keep the host in slot zero. The initial assignment follows join order.
            for (int i = 0; i < players; i++) packet[slotStart+i] = (byte)(party?.Slots[i] ?? i);
            bool unanimous = packet[40] == 1;
            bool allGameplay = unanimous && wantsGameplay;
            if(allGameplay) packet[41]=1;
            bool allExtended=allGameplay && wantsExtended;
            if(allExtended) packet[42]=1;
            bool allHosts=allExtended && wantsHostEvents;
            if(allHosts) packet[43]=1;
            bool allPackets=allHosts && wantsDatagrams;
            if(allPackets) packet[44]=1;
            bool allControllers=allPackets && wantsControllers;
            if(allControllers) packet[45]=1;
            bool allGold=allControllers && wantsGold;
            if(allGold) packet[46]=1;
            bool allLoot=allGold && wantsLoot;
            if(allLoot) packet[47]=1;
            bool allCombat=allLoot && wantsCombat;
            // Vote 4/5/6 requires position history and spawn-based matching.
            // Older peers echo an unknown offer, retaining the loot fallback.
            if(allCombat) packet[48]=4;
            bool allDrops=allCombat && wantsDrops;
            if(allDrops) packet[49]=1;
            bool allWorldLoot=allDrops && wantsWorldLoot;
            if(allWorldLoot) packet[50]=1;
            bool allItems=allWorldLoot && wantsItems;
            if(allItems) packet[51]=1;
            bool allIntent=allItems && wantsIntent;
            if(allIntent) packet[52]=7;
            bool allDisc=allIntent && wantsDisc;
            // Votes 4/5/6 require the original character codec on every
            // seat. Older 1/2/3 peers retain the shared fallback.
            if(allDisc) packet[53]=4;
            for (int i = 1; i < players; i++) await Emit(PartyOffer, i);
            for (int i = 1; i < players; i++)
            {
                if(Retired(i))continue;
                var ack = WaitParty(PartyAck, i, deadline);
                if(ack.Length==0)continue;
                if (packet[40] == 1 && ack[36] == 2) ack[36] = 1;
                else unanimous = false;
                if(packet[41]==1 && ack[37]==2) ack[37]=1;
                else allGameplay=false;
                if(packet[42]==1 && ack[38]==2) ack[38]=1;
                else allExtended=false;
                if(packet[43]==1 && ack[39]==2) ack[39]=1;
                else allHosts=false;
                if(packet[44]==1 && ack[40]==2) ack[40]=1;
                else allPackets=false;
                if(packet[45]==1 && ack[41]==2) ack[41]=1;
                else allControllers=false;
                if(packet[46]==1 && ack[42]==2) ack[42]=1;
                else allGold=false;
                if(packet[47]==1 && ack[43]==2) ack[43]=1;
                else allLoot=false;
                if(packet[48]==4 && ack[44]==5) ack[44]=4;
                else allCombat=false;
                if(packet[49]==1 && ack[45]==2) ack[45]=1;
                else allDrops=false;
                if(packet[50]==1 && ack[46]==2) ack[46]=1;
                else allWorldLoot=false;
                if(packet[51]==1 && ack[47]==2) ack[47]=1;
                else allItems=false;
                if(packet[52]==7 && ack[48]==8) ack[48]=7;
                else allIntent=false;
                if(packet[53]==4 && ack[49]==5) ack[49]=4;
                else allDisc=false;
                if (!ack.AsSpan().SequenceEqual(packet.AsSpan(4)))
                    throw new IOException("Party acknowledgement mismatch");
            }
            if (unanimous) packet[40] = 3;
            if (unanimous && allGameplay) packet[41]=3;
            if (unanimous && allGameplay && allExtended) packet[42]=3;
            if(packet[42]==3 && allHosts) packet[43]=3;
            if(packet[43]==3 && allPackets) packet[44]=3;
            if(packet[44]==3 && allControllers) packet[45]=3;
            if(packet[45]==3 && allGold) packet[46]=3;
            if(packet[46]==3 && allLoot) packet[47]=3;
            if(packet[47]==3 && allCombat) packet[48]=6;
            if(packet[48]==6 && allDrops) packet[49]=3;
            if(packet[49]==3 && allWorldLoot) packet[50]=3;
            if(packet[50]==3 && allItems) packet[51]=3;
            if(packet[51]==3 && allIntent) packet[52]=9;
            if(packet[52]==9 && allDisc) packet[53]=6;
        }
        else WaitParty(PartyOffer, 0, deadline).CopyTo(packet, 4);

        var id = new Guid(packet.AsSpan(12, 16));
        int[] slots = packet.Skip(slotStart).Take(players).Select(x => (int)x).ToArray();
        if (packet[29] != schema || packet[28] != players || id == Guid.Empty ||
            BitConverter.ToUInt32(packet, 8) != area || generation != Revision + 1 ||
            slots[0] != 0 || !slots.SequenceEqual(Enumerable.Range(0, players)) ||
            (party != null && (party.Session != id || !slots.SequenceEqual(party.Slots))))
            throw new IOException("Invalid party or ownership change");
        if (seat == 0)
        {
            for (int i = 1; i < players; i++) await Emit(PartyCommit, i);
        }
        else
        {
            bool vote = generation == 0 && liveRequested && packet[40] == 1;
            bool gameVote=vote && wantsGameplay && packet[41]==1;
            if(gameVote) packet[41]=2;
            bool extendedVote=gameVote && wantsExtended && packet[42]==1;
            if(extendedVote) packet[42]=2;
            bool hostVote=extendedVote && wantsHostEvents && packet[43]==1;
            if(hostVote) packet[43]=2;
            bool packetVote=hostVote && wantsDatagrams && packet[44]==1;
            if(packetVote) packet[44]=2;
            bool controllerVote=packetVote && wantsControllers && packet[45]==1;
            if(controllerVote) packet[45]=2;
            bool goldVote=controllerVote && wantsGold && packet[46]==1;
            if(goldVote) packet[46]=2;
            bool lootVote=goldVote && wantsLoot && packet[47]==1;
            if(lootVote) packet[47]=2;
            bool combatVote=lootVote && wantsCombat && packet[48]==4;
            if(combatVote) packet[48]=5;
            bool dropVote=combatVote && wantsDrops && packet[49]==1;
            if(dropVote) packet[49]=2;
            bool worldLootVote=dropVote && wantsWorldLoot && packet[50]==1;
            if(worldLootVote) packet[50]=2;
            bool itemVote=worldLootVote && wantsItems && packet[51]==1;
            if(itemVote) packet[51]=2;
            bool intentVote=itemVote && wantsIntent && packet[52]==7;
            if(intentVote) packet[52]=8;
            bool discVote=intentVote && wantsDisc && packet[53]==4;
            if(discVote)packet[53]=5;
            if (vote) packet[40] = 2;
            await Emit(PartyAck, 0);
            var commit = WaitParty(PartyCommit, 0, deadline);
#if ROOM_TESTS
            if(generation==0 && discVote && Environment.GetEnvironmentVariable("RTA_TEST_SLOW_COMMIT")=="1"){
                await Task.Delay(350);
                lock(gate){
                    if(earlyControllers.Count==0)throw new IOException("Expected an early controller frame");
                    Console.WriteLine($"Buffered {earlyControllers.Count} early packets on P{seat+1}");
                }
            }
#endif
            if(packetVote) packet[44]=commit[40]==3?(byte)3:(byte)1;
            if(controllerVote) packet[45]=commit[41]==3?(byte)3:(byte)1;
            if(goldVote) packet[46]=commit[42]==3?(byte)3:(byte)1;
            if(lootVote) packet[47]=commit[43]==3?(byte)3:(byte)1;
            if(worldLootVote) packet[50]=commit[46]==3?(byte)3:(byte)1;
            if(discVote)packet[53]=commit[49]==6?(byte)6:(byte)4;
            if(intentVote) packet[52]=commit[48]==9?(byte)9:(byte)7;
            if(itemVote) packet[51]=commit[47]==3?(byte)3:(byte)1;
            if(dropVote) packet[49]=commit[45]==3?(byte)3:(byte)1;
            if(combatVote) packet[48]=commit[44]==6?(byte)6:(byte)4;
            if(hostVote) packet[43]=commit[39]==3?(byte)3:(byte)1;
            if(extendedVote) packet[42]=commit[38]==3?(byte)3:(byte)1;
            if(gameVote) packet[41]=commit[37]==3?(byte)3:(byte)1;
            if (vote) packet[40] = commit[36] == 3 ? (byte)3 : (byte)1;
            if (!commit.AsSpan().SequenceEqual(packet.AsSpan(4)))
                throw new IOException("Party commit mismatch");
        }
        lock (gate)
        {
            party = new Party(id, generation, area, slots);
            if (generation == 0) {
                liveCommitted = liveRequested && packet[40] == 3;
                gameplay = liveCommitted && wantsGameplay && packet[41]==3;
                extended = gameplay && wantsExtended && packet[42]==3;
                hostEvents = extended && wantsHostEvents && packet[43]==3;
                datagrams = hostEvents && wantsDatagrams && packet[44]==3;
                controllers = datagrams && wantsControllers && packet[45]==3;
                gold = controllers && wantsGold && packet[46]==3;
                loot = gold && wantsLoot && packet[47]==3;
                combat = loot && wantsCombat && packet[48]==6;
                drops = combat && wantsDrops && packet[49]==3;
                worldLoot = drops && wantsWorldLoot && packet[50]==3;
                items = worldLoot && wantsItems && packet[51]==3;
                pickupIntent = items && wantsIntent && packet[52]==9;
                discLoop = pickupIntent && wantsDisc && packet[53]==6;
                if(controllers){
                    foreach(var ring in frames)Array.Clear(ring);
                    foreach(var (sender,raw) in earlyControllers)
                        ReceiveController(BitConverter.ToInt32(raw),sender,raw);
                }
                earlyControllers.Clear();
            }
            if (generation == 0 && packet[35] == 4) nativeOffer = packet[34..40];
            pendingParty.Clear();
        }
        Console.Error.WriteLine($"[party] revision {generation} area {area:X8} seat {seat} slot {PartySlot}");
    }

    // Reliable, encrypted room messages share the relay envelope with controller
    // packets. Only seat zero can issue a destination, load grant or release.
    // A loader stops polling. Flush its final history over the reliable path
    // and mark the first absent tick, so lagging peers can reach their loader.
    const int EndInput = -8, CatchUp = 120, Gap = 512;
    static readonly byte[] Neutral = [0, 0, 128, 128, 128, 128, 255, 255];
    readonly int[] stoppedAt = Enumerable.Repeat(-1,MaxSeats).ToArray();
    readonly uint[] stoppedArea = new uint[MaxSeats];
    bool recoveryIssued;
    // A peer can reach the loader without producing the original gateway command.
    // Hosts can propose that destination to the local game. Guests can only
    // follow the host's next-generation Travel offer, never another guest.
    uint TakeTravelRequest()
    {
        lock (gate)
        {
            if (!hostEvents || recoveryIssued || generation == 0 || party?.Revision != generation) return 0;
            uint target = 0;
            for (int i = 0; i < players; i++)
            {
                if (i == seat || Retired(i) || stoppedAt[i] < 0 || (seat != 0 && i != 0)) continue;
                if (target != 0 && target != stoppedArea[i]) return 0;
                if (tick - stoppedAt[i] < 12 || stoppedArea[i] == 0) return 0;
                target = stoppedArea[i];
            }
            if (target == 0 || target == party.Area) return 0;
            if (seat != 0 && (!travel.TryGetValue((Travel,0), out var offer) ||
                offer.id != generation + 1 || offer.area != target || offer.start != stoppedAt[0] + Gap)) return 0;
            recoveryIssued = true;
            return target;
        }
    }
    const int Travel = -3, Accepted = -4, Load = -5, Ready = -6, Resume = -7;
    int generation, inputBase;
    readonly Dictionary<(int kind, int sender), (int id, uint area, int start)> travel = new();

    void ReceiveTravel(int kind, int sender, ReadOnlySpan<byte> packet)
    {
        bool fromHost = kind is Travel or Load or Resume;
        if (fromHost ? sender != 0 || seat == 0 : seat != 0 || sender == 0) return;
        int id = BitConverter.ToInt32(packet[4..]);
        if (id != generation && !(kind == Travel && id == generation + 1)) return;
        travel[(kind, sender)] = (id, BitConverter.ToUInt32(packet[8..]), BitConverter.ToInt32(packet[12..]));
        Monitor.PulseAll(gate);
    }

    async Task SendTravel(int kind, uint area, int start)
    {
        var packet = new byte[Payload];
        BitConverter.TryWriteBytes(packet, kind);
        BitConverter.TryWriteBytes(packet.AsSpan(4), generation);
        BitConverter.TryWriteBytes(packet.AsSpan(8), area);
        BitConverter.TryWriteBytes(packet.AsSpan(12), start);
        for (int i = 0; i < players; i++)
            if (i != seat && !Disconnected(i) && (kind == EndInput || seat == 0 || i == 0))
            {
                if (kind == EndInput && !BatchControllerFrames && latest is byte[] tail) await Send(Encode(i, tail));
                await Send(Encode(i, packet));
            }
    }

    int AwaitTravel(int kind, uint area, int start)
    {
        long until = Environment.TickCount64 + 29000;
        lock (gate)
        {
            for (int i = 0; i < players; i++)
            {
                if (i == seat || Retired(i) || (seat != 0 && i != 0)) continue;
                while (true)
                {
                    if(Disconnected(i))break;
                    if (Failed) throw new RoomFailure(4,$"Link closed during travel phase {kind}, P{i+1}, generation {generation}");
                    if (Environment.TickCount64 >= until)
                        throw new RoomFailure(2,$"Travel timed out phase {kind}, waiting for P{i+1}, generation {generation}, area {area:X8}, tick {tick}");
                    if (travel.TryGetValue((kind, i), out var m) && m.id == generation)
                    {
                        travel.Remove((kind, i));
                        if (m.area != area || (kind == Travel ? Math.Abs((long)m.start - tick - Gap) > CatchUp + Delay : m.start != start))
                            throw new RoomFailure(3,$"Travel mismatch phase {kind}, P{i+1}, generation {generation}, area {area:X8}/{m.area:X8}, start {start}/{m.start}");
                        start = m.start;
                        break;
                    }
                    Monitor.Wait(gate, 100);
                }
            }
            return start;
        }
    }

    public async Task BeginArea(uint area)
    {
        lock (gate) { generation++; rolls.Clear(); rollNumber=0; events.Clear(); pendingEvents.Clear(); firstFragment=null; sentEvent=receivedEvent=0; checks.Clear(); checkedTick=0; checkResult=0; }
        await SendTravel(EndInput, area, tick);
        int start = checked(tick + Gap);
        if (seat == 0)
        {
            await SendTravel(Travel, area, start);
            AwaitTravel(Accepted, area, start);
            await SendTravel(Load, area, start);
        }
        else
        {
            start = AwaitTravel(Travel, area, start);
            await SendTravel(Accepted, area, start);
            AwaitTravel(Load, area, start);
        }
        // Skip beyond the old receive window so delayed UDP cannot become
        // input for the new map. Prime the input delay with neutral frames.
        lock (gate)
        {
            inputBase = tick = start;
            latest = null;
            Array.Fill(stoppedAt, -1);
            Array.Clear(stoppedArea);
            recoveryIssued = false;
            Array.Clear(history);
            foreach (var ring in frames) Array.Clear(ring);
            tails.Clear();
        }
    }

    public async Task FinishArea(uint area)
    {
        if (seat == 0)
        {
            AwaitTravel(Ready, area, inputBase);
            await SendTravel(Resume, area, inputBase);
        }
        else
        {
            await SendTravel(Ready, area, inputBase);
            AwaitTravel(Resume, area, inputBase);
        }
        if (authority) await CommitParty(area);
    }

    // The native scheduler owns retirement. Neither a timeout nor an
    // untrusted peer frame may change the local ownership map.
    bool recovery, playingAnnounced, isolation;
    readonly int[] committed=new int[MaxSeats];
#if ROOM_TESTS
    internal int TestIsolationMs=23000;
#endif
    // An eight-seat host otherwise needs eight writes per simulation
    // tick including state. That leaves little room for a catch-up burst.
    // Legacy relays only accept batched controllers from guests.
    bool BatchControllerFrames => recovery && discLoop && (seat!=0 || HostAuthority);
    volatile int disconnected;
    bool Disconnected(int index)=>(disconnected & (1<<index))!=0;
    // Ordering matters. Only the relay may announce the end of a seat's
    // committed controller stream, even to the host that requests it.
    internal async Task IsolateGuest(int index)
    {
        if(!HostAuthority || !live || !discLoop || !playingAnnounced || seat!=0 ||
           index<1 || index>=players || PartySlot!=0)
            throw new InvalidDataException("Invalid guest isolation request");
        if(Disconnected(index) || Retired(index))return;
        Console.Error.WriteLine($"[room] isolating desynchronized P{index+1} input={tick} generation={generation}");
        await Send(new byte[]{247,(byte)index});
    }
    volatile int retired;
    bool Retired(int index)=>(retired & (1<<index))!=0;
    internal async Task RetireGuests(byte mask)
    {
        if(mask==retired)return;
        if(!live || !discLoop || players is <2 or >4 || (players==2 && !Disconnected(1)) || (mask&retired)!=retired ||
           (mask&(1|(1<<seat)))!=0 || mask>=(1<<players))
            throw new IOException("Invalid guest retirement");
        if(seat==0 && players>=3)await Send([254,mask]);
        retired=mask;
        Console.Error.WriteLine($"[room] P{seat+1} retired guest mask {mask:X}");
    }
    int NativeBase => inputBase+(generation==0?1:0); // first sample negotiates
    bool ValidFrame(ReadOnlySpan<byte> frame,int sender,int at) =>
        at>=NativeBase && frame.Length==FrameSize && (frame[35]==0 || (pickupIntent && frame[35]>=2)) &&
        BitConverter.ToInt32(frame)==0xbd3f && BitConverter.ToInt32(frame[4..])==at-NativeBase+1 &&
        frame[8]==(((1<<Math.Min(players,4))-1)<<4 | sender) && frame[9]==1 && frame[10]==1 &&
        (frame.Length!=FiveStride || (frame[48]==0 && (frame[49]==0 || frame[49] is >=2 and <=CommandBytes))) &&
        frame[11]==255 && BitConverter.ToInt32(frame[24..])==-1;

    public async Task Sample(byte[] input, byte[] result)
    {
        if (!live || Failed) throw new IOException();
        if (authority && party == null) await Task.Run(() => CommitParty(0));
        if (authority && Revision != generation) throw new IOException("Party not committed");
        int Slot(int sender) => party?.Slots[sender] ?? sender;
        bool original=controllers && tick>=NativeBase;
        byte[] outgoing=history;
        if(original){
            if(!ValidFrame(input,seat,tick) || result.Length!=PipeSeats*FrameSize)
                throw new IOException("Invalid local controller frame");
            Array.Clear(history);
            BitConverter.TryWriteBytes(history,ControllerFrame);
            BitConverter.TryWriteBytes(history.AsSpan(4),generation);
            BitConverter.TryWriteBytes(history.AsSpan(8),tick);
            if(FrameSize==FiveStride){
                bool pack=compact && !input.AsSpan(48,OwnerOffset-48).ContainsAnyExcept((byte)0)
                    && !input.AsSpan(OwnerOffset+64,120).ContainsAnyExcept((byte)0);
                outgoing=new byte[pack?CompactPacket-30:12+FiveStride];
                history.AsSpan(0,12).CopyTo(outgoing);
                if(pack){
                    input.AsSpan(0,48).CopyTo(outgoing.AsSpan(12));
                    input.AsSpan(OwnerOffset,64).CopyTo(outgoing.AsSpan(60));
                    input.AsSpan(FiveStride-8).CopyTo(outgoing.AsSpan(124));
                }else input.CopyTo(outgoing,12);
            }else input.AsSpan(0,Math.Min(FrameSize,48)).CopyTo(history.AsSpan(12));
            if(discLoop && PipeSeats==4 && input[49]!=0){
                history[60]=input[49];
                var tail=new byte[Payload];
                history.AsSpan(0,12).CopyTo(tail);
                BitConverter.TryWriteBytes(tail,CommandTail);
                int length=input[49];
                if(input[48]!=0 || length is <2 or >CommandBytes)throw new IOException("Invalid command length");
                tail[13]=(byte)length;
                for(int offset=0;offset<length;offset+=PartBytes){
                    tail[12]=(byte)offset;
                    tail.AsSpan(14).Clear();
                    input.AsSpan(50+offset,Math.Min(PartBytes,length-offset)).CopyTo(tail.AsSpan(14));
                    for(int peer=0;peer<players;peer++)
                        if(peer!=seat)await Send(Encode(peer,tail));
                }
            }
        }else{
            if(input.Length!=8)throw new IOException("Controller mode mismatch");
            Array.Copy(history, 4, history, 12, Payload - 12);
            BitConverter.TryWriteBytes(history, tick);
            input.CopyTo(history, 4);
        }
        latest = outgoing.ToArray();
        frames[seat][tick % 32] = input;
        if(original && discLoop && recovery && seat==0 && !playingAnnounced){
            await Send([253]);
            playingAnnounced=true;
        }
        if(original && BatchControllerFrames){
            // A crash cannot split this sample between survivors. Command
            // fragments already sent are inert without their final frame.
            int packetSize=30+outgoing.Length;
#if ROOM_TESTS
            TestControllerPacketSize=packetSize;
#endif
            var batch=new byte[1+(players-1)*packetSize];
            batch[0]=252;
            int offset=1;
            for(int peer=0;peer<players;peer++){
                if(peer==seat)continue;
                EncodeInto(peer,outgoing,batch.AsSpan(offset,packetSize));
                offset+=packetSize;
            }
            await Send(batch);
        }
        else for (int i = 0; i < players; i++)
        {
            if (links[i] is not Link link) continue;
            var packet = Encode(i, outgoing);
            if (link.Direct)
            {
                if (Datagram(link, packet)) continue;
                link.FallBack();
            }
            await Send(packet);
        }
        if(gameplay && seat!=0) lock(gate) {
            if(events.Count!=0)
                foreach(var key in events.Keys.Where(k=>k.frame<tick).ToArray()) events.Remove(key);
        }
        int required = tick - Delay;
        if (original && required<NativeBase) { /* native startup delay */ }
        else if (required < inputBase)
        {
            for (int i = 0; i < players; i++) Neutral.CopyTo(result, i * 8);
        }
        else
        {
            // One peer can stop polling during synchronous disc loads. Keep
            // waiting for the same frame. The native bridge allows 32 seconds.
#if ROOM_TESTS
            long until = Environment.TickCount64 + TestInputTimeoutMs;
            long isolateAt = Environment.TickCount64 + TestIsolationMs;
#else
            long until = Environment.TickCount64 + 30000;
            long isolateAt = Environment.TickCount64 + 23000;
#endif
            for (int i = 0; i < players; i++)
            {
                bool requested=false;
                while (true)
                {
                    int request=0;
                    lock (gate)
                    {
                        if(Retired(i)){
                            result[Slot(i)*FrameSize+35]=1;
                            break;
                        }
                        // LOST is ordered behind every committed guest frame.
                        // Drain that common prefix before signaling the disc.
                        if(Disconnected(i) && frames[i][required % 32]==null){
                            if(original){
                                result[Slot(i)*FrameSize+35]=1;
                                result[Slot(i)*FrameSize+48]=1;
                            }else Neutral.CopyTo(result,Slot(i)*8);
                            break;
                        }
                        if (stoppedAt[i] >= 0 && required >= stoppedAt[i])
                        {
                            if (required - stoppedAt[i] >= CatchUp)
                                throw new RoomFailure(3,$"Loader not reached after P{i+1} stopped at {stoppedAt[i]}, required {required}, area {stoppedArea[i]:X8}");
                            if(original)result[Slot(i)*FrameSize+35]=1;
                            else Neutral.CopyTo(result, Slot(i) * 8);
                            break;
                        }
                        if (frames[i][required % 32] is byte[] sample)
                        {
                            int stride=original?FrameSize:8;
                            if(sample.Length!=stride)throw new IOException("Incompatible controller sample");
                            sample.CopyTo(result, Slot(i) * stride);

                            break;
                        }
                        if (Failed) throw new RoomFailure(4,$"Link closed waiting for P{i+1} input {required}, generation {generation}");
                        if (Environment.TickCount64 > until)
                            throw new RoomFailure(2,$"Timed out waiting for P{i+1} input {required}, generation {generation}");
                        // During gameplay only. The relay checks the guest's
                        // silence and batch counter under its ordering lock.
                        // Never advance locally until LOST actually arrives.
                        if(isolation && original && discLoop && seat==0 && i!=0 && !requested &&
                           required>NativeBase && stoppedAt[i]<0 && Environment.TickCount64>=isolateAt)
                            request=committed[i];
                        if(request==0 && Monitor.Wait(gate, 80)) continue;
                    }
                    if(request!=0){
                        requested=true;
                        var query=new byte[6];
                        query[0]=251;
                        query[1]=(byte)i;
                        BitConverter.TryWriteBytes(query.AsSpan(2),request);
                        Console.Error.WriteLine($"[room] checking silent guest P{i+1} input {required} generation {generation} batches {request}");
                        await Send(query);
                        continue;
                    }
                    // Re-send history on the reliable path if UDP stops working.
                    // Original controller samples always use the ordered relay.
                    // Retrying a paused peer's latest packet cannot recover the
                    // missing tick and multiplies traffic across larger rooms.
                    if (!original && links[i] is Link stalled)
                    {
                        stalled.FallBack();
                        await Send([255, (byte)i]);
                    }
                }
            }
        }
        lock (gate)
        {
            if (required >= inputBase) for (int i = 0; i < players; i++) frames[i][required % 32] = null!;
            tick++;
            if(rolls.Count!=0)rolls.RemoveAll(r=>r.Frame<tick-8);
        }
    }
    public void Status(byte[] reply)
    {
        // Only local processes get this per-link rendezvous tag. Never send
        // state files or paths over the network or accept them from peers.
        bool started=live;
        if(started && localCheckpoints && players<=4)
        for(int i=1;i<players;i++){
            if(seat!=0 && seat!=i)continue;
            if(links[seat==0?i:0] is Link link)
                HMACSHA256.HashData(link.Key,"champions-local-v1"u8).AsSpan(0,7).CopyTo(reply.AsSpan(9+7*(i-1)));
        }
        reply[0] = (byte)(GameplayMismatch ? 6 : EditionMismatch ? 5 : Failed ? 4 : started ? 3 : code != 0 ? 2 : 1);
        reply[1] = (byte)players; reply[2] = (byte)seat; reply[3] = (byte)joined;
        BitConverter.TryWriteBytes(reply.AsSpan(4), code); reply[8] = (byte)Direct;
        // Before GO, the local rendezvous bytes are free. Rotate one name per poll.
        if(reply[0]==2){
            reply[21]=(byte)LobbyLimit;
            int slot=nextName++ % Math.Max(1,joined);
            if(Volatile.Read(ref names[slot]) is string name){
                reply[9]=(byte)(slot+1);
                Encoding.ASCII.GetBytes(name,reply.AsSpan(10));
                reply[10+name.Length]=0;
            }
        }
    }
    public void Dispose()
    {
        stop.Cancel(); ws.Dispose(); udp?.Dispose();
        lock (gate) Monitor.PulseAll(gate);
    }
}

// The child process receives a random, same-user pipe name. No local TCP service.
sealed class GameLink : IDisposable
{
    readonly byte nativeCampaign;
    readonly FileStream? conOverlay;

    // Derive online simulation data from the player's own local archives.
    // No room data travels over the relay. Only EU needs an overlay.
    static FileStream? PrepareCon(string assets,bool eu){
        using var resource=typeof(GameLink).Assembly.GetManifestResourceStream("ConRegions.delta")
            ??throw new InvalidDataException("Missing CON compatibility data");
        using var rules=new BinaryReader(new System.IO.Compression.ZLibStream(resource,System.IO.Compression.CompressionMode.Decompress));
        FileStream? overlay=null;
        try{
            if(eu)overlay=new FileStream(Path.Combine(Path.GetTempPath(),Path.GetRandomFileName()),
                FileMode.CreateNew,FileAccess.Write,FileShare.Read,65536,FileOptions.SequentialScan);
            foreach(var name in new[]{"campaign-drundar.bin","campaign-fay2.bin","campaign-storm1.bin","campaign-swamp1.bin","faydark.bin"}){
                var label=Encoding.ASCII.GetBytes(name+"\0");
                if(!rules.ReadBytes(label.Length).SequenceEqual(label))throw new InvalidDataException("Invalid CON room order");
                var source=rules.ReadBytes(32);
                var target=rules.ReadBytes(32);
                int length=rules.ReadInt32();
                using var file=File.OpenRead(Path.Combine(assets,name));
                if(name=="faydark.bin")file.Position=4; // local disc sector
                if(length is <=0 or >8388608 || file.Length-file.Position!=length)
                    throw new InvalidDataException($"Unexpected CON layout in {name}");
                byte[] data=new byte[length];
                file.ReadExactly(data);
                if(!SHA256.HashData(data).SequenceEqual(eu?source:target))
                    throw new InvalidDataException($"Unexpected CON revision in {name}");
                byte[] delta=new byte[length];
                rules.BaseStream.ReadExactly(delta);
                if(!eu)continue;
                for(int i=0;i<length;i++)data[i]=unchecked((byte)(data[i]+delta[i]));
                if(!SHA256.HashData(data).SequenceEqual(target))
                    throw new InvalidDataException($"Incorrect CON conversion in {name}");
                overlay!.Write(data);
            }
            overlay?.Flush();
            return overlay;
        }catch{
            CloseOverlay(overlay);
            throw;
        }
    }
    static void CloseOverlay(FileStream? file){
        if(file==null)return;
        file.Dispose();
        try{File.Delete(file.Name);}catch(IOException){ }
    }
    readonly NamedPipeServerStream pipe;
    readonly string service;
    readonly string? projectId;
    internal static readonly string? GameplayHash = typeof(GameLink).Assembly
        .GetCustomAttributes(typeof(System.Reflection.AssemblyMetadataAttribute),false)
        .Cast<System.Reflection.AssemblyMetadataAttribute>().SingleOrDefault(x=>x.Key=="GameplayHash")?.Value;

    internal static bool ApprovedContent(IDictionary<string,string?> env, string? reference)
    {
        bool hasHash=env.TryGetValue("RTA_CONTENT_HASH",out var digest);
        bool hasData=env.TryGetValue("RTA_CONTENT_V1",out var payload);
        if(!hasHash && !hasData)return reference==null; // Only unstamped development tools
        if(string.IsNullOrEmpty(payload) || !payload.StartsWith("1|",StringComparison.Ordinal))return false;
        var actual=Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(payload))).ToLowerInvariant();
        return digest==actual && (reference==null || actual==reference);
    }

    readonly bool pal, usSimulation, relayOnly, localCheckpoints, fiveRenderer;
    readonly int nativeSeats;
    internal const int RebornRenderer=1<<16;
    // The Reborn scene supplies both the walkable spawn surface and the
    // extra hero's mesh selectors. The backend is fixed at process startup.
    internal static bool ConfigureFiveRenderer(IDictionary<string,string?> env,bool requireReborn){
        if(!env.TryGetValue("RTA_VISUAL",out var raw) || !int.TryParse(raw,out int bits) || bits<0)
            bits=16;
        if(requireReborn){
            bits|=RebornRenderer;
            env["RTA_VISUAL"]=bits.ToString();
            env.Remove("RTA_NATIVE_SCENE");
        }
        return (bits&RebornRenderer)!=0 && (!env.TryGetValue("RTA_NATIVE_SCENE",out var scene) || scene!="0");
    }
    readonly string content;

    // Configure only this game process. Explicit probe and development
    // launchers select their own capabilities, including Definitive v10.
    internal static void ConfigureRoom(IDictionary<string,string?> env, string? game)
    {
        if(game is not ("rta" or "rta-eu-101") || env.ContainsKey("RTA_NATIVE_LIVE") || env.ContainsKey("RTA_NATIVE_PROBE") ||
           env.TryGetValue("RTA_PARTY_V1", out var party) && party=="0")return;
        // Each earlier capability is a prerequisite for v12 negotiation.
        // Compatible peers dispatch game commands without host-event patches.
        foreach(var key in new[]{"RTA_NATIVE_LIVE","RTA_NATIVE_GAMEPLAY","RTA_NATIVE_EXTENDED",
                                 "RTA_HOST_EVENTS","RTA_DATAGRAMS","RTA_FRAME_SYNC","RTA_ORIGINAL_LOOP",
                                 "RTA_RELAY_ONLY","RTA_NO_LOCAL_CHECKPOINT","RTA_US_SIMULATION"})
            env.TryAdd(key,"1");
    }

    public GameLink(System.Diagnostics.ProcessStartInfo start, string home, string? game = null, string? localRelay = null)
    {
        if(!ApprovedContent(start.Environment,GameplayHash))
            throw new InvalidDataException("Modified Reborn content requires offline play.");
        ConfigureRoom(start.Environment,game);
        content=start.Environment.TryGetValue("RTA_CONTENT_HASH",out var digest) ? digest??"" : "";
        start.Environment.Remove("RTA_CON_ONLINE");
        start.Environment.Remove("RTA_CON_OVERLAY");
        if(start.Environment.TryGetValue("RTA_CON_ASSETS",out var assets) && assets!=null &&
           File.Exists(Path.Combine(assets,"campaign.txt")) &&
           start.Environment.TryGetValue("RTA_CON_PROFILE",out var profile) &&
           start.Environment.TryGetValue("RTA_ORIGINAL_LOOP",out var loopMode) && loopMode=="1"){
            if(profile is "con-us" or "con-eu"){
                try{
                    conOverlay=PrepareCon(assets,profile=="con-eu");
                    if(conOverlay!=null)start.Environment["RTA_CON_OVERLAY"]=conOverlay.Name;
                    nativeCampaign=OnlineRoom.NativeConProtocol;
                    start.Environment["RTA_CON_ONLINE"]="native-v2";
                }catch(Exception ex) when(ex is InvalidDataException or IOException or UnauthorizedAccessException){
                    Console.Error.WriteLine($"Online CON unavailable: {ex.Message}");
                    start.Environment["RTA_CON_ONLINE"]="incompatible";
                }
            }
        }
        pal=game=="rta-eu-101";
        usSimulation=(pal || game=="rta") && start.Environment.TryGetValue("RTA_US_SIMULATION",out var option) &&
            option=="1" && start.Environment.TryGetValue("RTA_ORIGINAL_LOOP",out var loop) && loop=="1";
        relayOnly=start.Environment.TryGetValue("RTA_RELAY_ONLY",out var relay) && relay=="1";
        localCheckpoints=!start.Environment.TryGetValue("RTA_NO_LOCAL_CHECKPOINT",out var skip) || skip!="1";
        var root=OperatingSystem.IsLinux() ? Environment.GetEnvironmentVariable("RTA_PROJECT_ROOT") ?? home : home;
#if ROOM_TESTS
        projectId="test-project";
#else
        projectId=ProjectSettings.Read(root)?.Id;
#endif
        if(localRelay!=null && (!Uri.TryCreate(localRelay,UriKind.Absolute,out var endpoint) ||
           endpoint.Scheme!="ws" || endpoint.Host!="127.0.0.1" || endpoint.Port<=0 ||
           endpoint.AbsolutePath!="/rooms" || endpoint.UserInfo!="" || endpoint.Query!="" || endpoint.Fragment!=""))
            throw new InvalidDataException("Invalid local room relay.");
        service=projectId==null ? "" : localRelay ?? ProjectSettings.Endpoint(root);
        // Both platform launchers use this boundary. Only a configured
        // campaign relay can offer eight seats. Original comparisons skip the bridge.
        var env=start.Environment;
        env.Remove("RTA_NATIVE_PARTY");
        env.Remove("RTA_NATIVE_PARTY_SAVES");
        if(usSimulation && relayOnly && service.Length!=0){
            nativeSeats=OnlineRoom.MaxSeats;
            env["RTA_NATIVE_PARTY"]=nativeSeats.ToString();
            if(env.TryGetValue("RTA_INSTANCE",out var number) && number=="1" &&
               env.TryGetValue("RTA_READONLY",out var readOnly) && readOnly=="0")
                env["RTA_NATIVE_PARTY_SAVES"]="1";
            else env["RTA_READONLY"]="1";
#if ROOM_TESTS
            TestCharacters=new byte[OnlineRoom.MaxSeats][];
            TestClasses=new byte[OnlineRoom.MaxSeats];
#endif
        }
        fiveRenderer=ConfigureFiveRenderer(env,requireReborn:true);
        var name = "champions-" + Guid.NewGuid().ToString("N");
        if (OperatingSystem.IsLinux()) name = Path.Combine(home, name);
        pipe = new(name, PipeDirection.InOut, 1, PipeTransmissionMode.Byte, PipeOptions.Asynchronous | PipeOptions.CurrentUserOnly);
        start.Environment["RTA_ROOM_PIPE"] = name;
        start.Environment["RTA_AUTHORITY_BRIDGE"]="3";
        start.Environment.Remove("RTA_ROOM_CONFIGURED");
        if (service.Length > 0) start.Environment["RTA_ROOM_CONFIGURED"] = "1";
        _ = Task.Run(Serve);
    }
    public volatile int CurrentCode;
#if ROOM_TESTS
    internal volatile int TestSlot = -1;
    internal volatile uint TestAuthoritySerial;
    internal Guid TestSession;
    internal int TestDistinctFrames;
    internal readonly byte[]?[] TestCharacters=new byte[5][];
    internal readonly byte[] TestClasses=new byte[5];
    internal Task? TestJoinBarrier;
    internal readonly Dictionary<(int revision,int tick),byte[]> TestFiveFrames=new();
    internal int TestImportOwner = -1;
    internal Action<int,byte[]>? TestButtons;
#endif
    // The game can idle between commands. Once its first bytes arrive,
    // all remaining header, body and response fragments share one budget.
    static async ValueTask ReadCommand(Stream stream, byte[] command, CancellationTokenSource deadline, int defaultWait=32000)
    {
        int n=await stream.ReadAsync(command.AsMemory());
        if(n==0)throw new EndOfStreamException();
        deadline.CancelAfter(command[0] switch {6=>64000,7=>42000,_=>defaultWait});
        if(n<command.Length)await stream.ReadExactlyAsync(command.AsMemory(n),deadline.Token);
    }
#if ROOM_TESTS
    internal static async Task TestTransportDeadlines()
    {
        await OnlineRoom.TestBlockedWriter();
        var name="room-timeout-"+Guid.NewGuid().ToString("N");
        using var server=new NamedPipeServerStream(name,PipeDirection.In,1,PipeTransmissionMode.Byte,
            PipeOptions.Asynchronous | PipeOptions.CurrentUserOnly);
        using var client=new NamedPipeClientStream(".",name,PipeDirection.Out,PipeOptions.Asynchronous);
        using var test=new CancellationTokenSource(5000);
        await Task.WhenAll(server.WaitForConnectionAsync(test.Token),client.ConnectAsync(test.Token));
        using var deadline=new CancellationTokenSource();
        var command=new byte[16];
        var read=ReadCommand(server,command,deadline,50).AsTask();
        await Task.Delay(100,test.Token);
        if(deadline.IsCancellationRequested || read.IsCompleted)throw new Exception("Idle bridge timed out");
        await client.WriteAsync(new byte[]{11},test.Token);
        try {
            await read.WaitAsync(test.Token);
            throw new Exception("Truncated command accepted");
        }
        catch(OperationCanceledException) when(deadline.IsCancellationRequested && !test.IsCancellationRequested) {}
    }
#endif
    async Task Serve()
    {
        OnlineRoom? room = null;
        Task<byte[]>? transfer = null;
        try
        {
            await pipe.WaitForConnectionAsync();
            byte[] command = new byte[16], reply = new byte[33];
            byte[] heroName=new byte[15], lobbyNames=new byte[OnlineRoom.MaxSeats*15];
            int bridgeSeats=4;
            bool fiveBridge=false;
            while (pipe.IsConnected)
            {
                using var deadline=new CancellationTokenSource();
                await ReadCommand(pipe,command,deadline);
                var io=deadline.Token;
                Array.Clear(reply);
                try
                {
                    switch (command[0])
                    {
                        case 1:
                            room?.Dispose();
                            transfer=null;
                            bridgeSeats=command[1]&15;
                            if((nativeSeats!=0 && bridgeSeats!=OnlineRoom.MaxSeats) || (nativeSeats==0 && bridgeSeats>4))
                                throw new InvalidDataException("Launcher and game party sizes differ.");
                            fiveBridge=bridgeSeats>4;
                            bool offerFive=fiveBridge && fiveRenderer && relayOnly && usSimulation && (command[1]&192)==192 &&
                                           Environment.GetEnvironmentVariable("RTA_PARTY_V1")!="0";
                            room = new OnlineRoom(relayOnly,localCheckpoints,offerFive,(command[1]&32)!=0,(command[1]&16)!=0);
                            string profile=Encoding.ASCII.GetString(command,2,2)+Encoding.ASCII.GetString(command,8,8);
                            profile=profile.TrimEnd('\0');
                            _ = room.Run(new Uri(service), BitConverter.ToInt32(command, 4), fiveBridge && !offerFive?4:bridgeSeats,
                                profile.Length==0?"Player":profile,(command[1]&128)!=0,pal,usSimulation && (command[1]&64)!=0,
                                gameplay:nativeSeats!=0?OnlineRoom.FlexiblePartyVersion:OnlineRoom.GameplayVersion,content:content,projectId:projectId,initialLimit:nativeSeats);
                            break;
                        case 2: break;
                        case 3: _ = room!.Start(); break;
                        case 4:
                            var pads=room!.PipeSeats>4?new byte[8*room.PipeSeats]:reply;
                            if (command[1] == 0xd4) await room.FirstLiveSample(command, pads);
                            else if (command[1] == 0xd3) await room.FirstSampleProbe(command, pads);
                            else await room.Sample(command[8..16], pads);
                            if(pads!=reply)Array.Copy(pads,reply,32);
#if ROOM_TESTS
                            TestSession = room.SessionId;
                            TestSlot = room.PartySlot;
                            if (command[1] != 0xd3 && command[1] != 0xd4 && !reply.AsSpan(0,8).SequenceEqual(reply.AsSpan(8,8))) TestDistinctFrames++;
#endif
                            if(pads!=reply){
                                await pipe.WriteAsync(reply,io);
                                await pipe.WriteAsync(pads.AsMemory(32),io);
                                continue;
                            }
                            break;
                        case 23:
                            await room!.IsolateGuest(command[1]);
                            reply[0]=1;
                            break;
                        case 22:
                            int bytes=BitConverter.ToInt32(command,12);
                            if(bytes is <0 or >OnlineRoom.AuthorityLimit || room?.HostAuthority!=true)
                                throw new InvalidDataException("Invalid host authority request");
                            var localState=new byte[bytes];
                            await pipe.ReadExactlyAsync(localState,io);
                            var hostState=await room.ExchangeAuthority(BitConverter.ToUInt32(command,4),
                                BitConverter.ToUInt32(command,8),localState);
                            reply[0]=1;
                            BitConverter.TryWriteBytes(reply.AsSpan(4),hostState.Length);
                            var refresh=room.TakeRefresh(BitConverter.ToUInt32(command,4));
                            BitConverter.TryWriteBytes(reply.AsSpan(8),refresh.Reasons);
                            BitConverter.TryWriteBytes(reply.AsSpan(12),refresh.Bags);
                            await pipe.WriteAsync(reply,io);
                            await pipe.WriteAsync(hostState,io);
#if ROOM_TESTS
                            TestAuthoritySerial=BitConverter.ToUInt32(command,8);
#endif
                            continue;
                        case 11:
                            if(command[1]!=room!.FrameFormat)
                                throw new IOException("Controller frame format mismatch");
                            var nativeInput=new byte[room!.FrameSize];
                            var nativeResult=new byte[room.PipeSeats*room.FrameSize];
                            await pipe.ReadExactlyAsync(nativeInput,io);
                            await room.RetireGuests(command[2]);
#if ROOM_TESTS
                            // Headless games can exceed 150 inputs/s. Three relay
                            // recipients plus burst fixtures hit the 600 msg/s cap.
                            TestButtons?.Invoke(TestSlot,nativeInput);
                            if(TestSlot==0)await Task.Delay(TestButtons==null?10:5);
#endif
                            await room!.Sample(nativeInput,nativeResult);
#if ROOM_TESTS
                            if(!nativeResult.AsSpan(12,2).SequenceEqual(nativeResult.AsSpan(room!.FrameSize+12,2))) TestDistinctFrames++;
                            if(room.FrameSize==370){
                                int at=BitConverter.ToInt32(nativeResult,4);
                                if(at>0 && (at%300==0 || at%10==0 && at<=900))
                                    TestFiveFrames[(room.Revision,at)]=nativeResult;
                            }
#endif
                            await pipe.WriteAsync(reply,io);
                            await pipe.WriteAsync(nativeResult,io);
                            continue;
                        case 10:
                            var hashes=new byte[room!.PipeSeats*4];
                            await pipe.ReadExactlyAsync(hashes,io);
                            var resultMask=await room!.CheckCharacters(hashes);
                            // Keep the legacy warning for older games. The second
                            // byte carries all eight seats independently.
                            reply[0]=(byte)((resultMask&255)|((resultMask&256)>>1));
                            reply[1]=(byte)(resultMask>>1);
                            await pipe.WriteAsync(reply,io);
                            continue;
                        case 9:
                            var record = new byte[command[1] is 4 or 5 ? 82 : 55];
                            await pipe.ReadExactlyAsync(record,io);
                            var decision = command[1]==0 ? await room!.Gameplay(record) : await room!.HostCommand(command[1],record);
                            await pipe.WriteAsync(reply,io);
                            await pipe.WriteAsync(decision,io);
                            continue;
                        case 14:
                            // Negotiate on the first fixed-size reply so older runners
                            // and launchers never see an unexpected pipe payload.
                            bool withNames=command[2]==1;
                            if(command[15]!=0 && command[15]!=nativeCampaign)
                                throw new InvalidDataException("Incompatible campaign runner. Rebuild the game.");
                            if(withNames)await pipe.ReadExactlyAsync(heroName,io);
                            if(command[1]==2 && room!.ConfirmOffline(command) is OnlineRoom local){
                                room.Dispose();
                                room=local;
                                CurrentCode=0;
                            }
                            // Keep solo status, names capability and failure at
                            // bytes 30..32. Append additional cards when the caller
                            // supports it even on a legacy four-seat relay.
                            int extraBytes=7*Math.Max(0,bridgeSeats-4);
                            var staged=fiveBridge?new byte[31+extraBytes]:reply;
                            Array.Clear(lobbyNames);
                            await room!.Stage(command,staged,withNames?heroName:null,lobbyNames);
                            if(fiveBridge){
                                Array.Copy(staged,reply,30);
                                if(room.WideRoster)reply[30]=staged[^1];
                                else {reply[30]=staged[30];Array.Clear(staged,30,extraBytes);}
                            }
                            if(reply[0]==2 && reply[8]!=0 &&
                               (reply[8]!=nativeCampaign || command[15]!=reply[8]))
                                throw new InvalidDataException("Native CON campaign not accepted");
#if ROOM_TESTS
                            if(fiveBridge && reply[0]==2)
                                for(int i=0;i<bridgeSeats;i++)TestClasses[i]=staged[2+7*i];
#endif
                            reply[31]=1;
                            await pipe.WriteAsync(reply,io);
                            if(fiveBridge)await pipe.WriteAsync(staged.AsMemory(30,extraBytes),io);
                            if(withNames)await pipe.WriteAsync(lobbyNames.AsMemory(0,fiveBridge?15*bridgeSeats:60),io);
                            continue;
                        case 12:
                            var world = new byte[OnlineRoom.WorldBytes];
                            await pipe.ReadExactlyAsync(world,io);
                            if(transfer!=null)throw new IOException("Campaign transfer already active");
                            var source=room!;
                            transfer=Task.Run(()=>source.Campaign(world));
                            await pipe.WriteAsync(reply,io);
                            continue;
                        case 13:
                            if(transfer==null)throw new IOException("Campaign transfer missing");
                            if(!transfer.IsCompleted){
                                reply[1]=room!.CampaignProgress();
                                await pipe.WriteAsync(reply,io);
                                continue;
                            }
                            var restored=await transfer;
                            transfer=null;
                            reply[0]=1;
                            await pipe.WriteAsync(reply,io);
                            await pipe.WriteAsync(restored,io);
                            continue;
                        case 8:
                            var character = new byte[OnlineRoom.CharacterBytes];
                            await pipe.ReadExactlyAsync(character,io);
                            var selected = await room!.Import(command[1], character);
#if ROOM_TESTS
                            TestCharacters[command[1]]=selected;
                            TestImportOwner=command[1];
#endif
                            await pipe.WriteAsync(reply,io);
                            await pipe.WriteAsync(selected,io);
                            continue;
                        case 6:
                            await room!.RetireGuests(command[2]);
                            await room.BeginArea(BitConverter.ToUInt32(command, 4));
                            break;
                        case 7: await room!.FinishArea(BitConverter.ToUInt32(command, 4)); break;
                        case 5: room?.Dispose(); room = null; transfer=null; break;
                        default: return;
                    }
                    if (command[0] is not (4 or 6 or 7 or 23))
                    {
                        room?.Status(reply);
                        if(command[0]==2 && command[1]==1 && reply[0]==3)
                            reply[30]=room!.CampaignOffer();
                        CurrentCode = room?.Code ?? 0;
#if ROOM_TESTS
                        if(CurrentCode>0 && TestJoinBarrier!=null && command[0] is 1 or 2 && reply[0] is 2 or 3){
                            // The harness may still be booting several local
                            // clients. Poll as connecting rather than holding
                            // one bridge command across the entire startup.
                            if(await Task.WhenAny(TestJoinBarrier,Task.Delay(500,io))==TestJoinBarrier)
                                TestJoinBarrier=null;
                            else reply[0]=1;
                        }
#endif
                    }
                }
                catch(Exception ex) when(!io.IsCancellationRequested)
                {
                    Console.Error.WriteLine($"[room] operation {command[0]} failed ({ex.Message})");
                    room?.Dispose();
                    Array.Fill(reply, (byte)255);
                    if(ex is RoomFailure failure)reply[32]=failure.Status;
                }
                await pipe.WriteAsync(reply,io);
            }
        }
        catch(OperationCanceledException) {
            Console.Error.WriteLine("[room] Game bridge transfer cancelled or timed out");
            pipe.Dispose();
        }
        catch (Exception ex) when (ex is IOException or ObjectDisposedException) { }
        finally { room?.Dispose(); }
    }
    public void Dispose(){
        pipe.Dispose();
        CloseOverlay(conOverlay);
    }
}

