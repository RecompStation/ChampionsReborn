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
    readonly ClientWebSocket ws = new();
    readonly SemaphoreSlim writer = new(1);
    readonly CancellationTokenSource stop = new();
    readonly object gate = new();
    readonly byte[][][] frames = Enumerable.Range(0, 4).Select(_ => new byte[32][]).ToArray();
    readonly Link?[] links = new Link?[4];
    volatile byte[]? latest;
    readonly byte[] history = new byte[Payload];
    readonly bool relayOnly, localCheckpoints;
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
    public OnlineRoom(bool forceRelay = false, bool localCheckpoints = true)
    {
        relayOnly = forceRelay;
        this.localCheckpoints = localCheckpoints;
    }
    sealed class Link(byte[] key, IPEndPoint? endpoint)
    {
        public readonly byte[] Key = key;
        public readonly IPEndPoint? Endpoint = endpoint;
        public volatile bool Direct;
        public volatile bool RelayRequired;
        public void FallBack() { RelayRequired = true; Direct = false; }
    }
    async Task Send(byte[] bytes)
    {
        await writer.WaitAsync(stop.Token);
        try { await ws.SendAsync(bytes.AsMemory(), WebSocketMessageType.Binary, true, stop.Token); }
        finally { writer.Release(); }
    }
    public async Task Start()
    {
        try { await Send([1]); } catch { Dispose(); }
    }
    readonly string[] names = new string[4];
    int nextName;
    bool heroNames;
    readonly byte[] rosterNames=new byte[4*15];
    public static bool ValidName(string name) => name.Length is >=1 and <=10 && name.Trim()==name &&
        name.All(c=>char.IsAsciiLetterOrDigit(c) || " _-".Contains(c));
    public async Task Run(Uri uri, int room, int capacity, string profile="Player",bool staging=false,bool pal=false,bool usSimulation=false, int gameplay=GameplayVersion, string content="",string? projectId=null)
    {
        try
        {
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
            bool flexible = room == 0 && capacity == 4;
            if(staging){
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
            hello[8] = (byte)(flexible ? 2 : capacity);
            await Send(hello);
            stop.CancelAfter(Timeout.Infinite);
            byte[] buffer = new byte[256];
            while (!Failed)
            {
                int n = 0;
                ValueWebSocketReceiveResult r;
                do
                {
                    if (n >= buffer.Length) throw new InvalidDataException();
                    r = await ws.ReceiveAsync(buffer.AsMemory(n), stop.Token);
                    if (r.MessageType != WebSocketMessageType.Binary) return;
                    n += r.Count;
                } while (!r.EndOfMessage);
                if (n == 2 && buffer[0] == 255 && buffer[1] < players && links[buffer[1]] is Link retry)
                {
                    retry.FallBack();
                    if (latest is byte[] copy) await Send(Encode(buffer[1], copy));
                    continue;
                }
                if (n == Size && buffer[0] < 4) { Receive(buffer[..n], null); continue; }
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
                        if (players is < 2 or > 4 || seat < 0 || seat >= players) throw new InvalidDataException();
                        connectedAt=Environment.TickCount64;code = int.Parse(fields[1]);
                        if (!relayOnly) _ = Discover(uri.Host, int.Parse(fields[5]), Convert.FromHexString(fields[4]));
                        break;
                    case "NAME":
                        if(fields.Length<3 || !int.TryParse(fields[1],out int slot) || (uint)slot>=players)throw new InvalidDataException();
                        string name=string.Join(" ",fields.Skip(2));
                        if(!ValidName(name))throw new InvalidDataException();
                        Volatile.Write(ref names[slot],name);
                        break;
                    case "COUNT":
                        lock(gate){
                            joined=int.Parse(fields[1]);
                            if(joined<1 || joined>players)throw new InvalidDataException();
                            soloDeadline=0;
                        }
                        break;
                    case "ROSTER":{
                        if(!staging || live || fields.Length!=2)throw new InvalidDataException();
                        var data=Convert.FromHexString(fields[1]);
                        if(data.Length!=(heroNames?89:29) || data[0]>3)throw new InvalidDataException();
                        for(int j=1;j<29;j+=7)
                            if(data[j]>7 || data[j+2]>=12 || (data[j]!=0 && data[j+1]==0))throw new InvalidDataException();
                        lock(gate){
                            soloDeadline=0;
                            Array.Copy(data,snapshot,29);
                            if(heroNames)Array.Copy(data,29,rosterNames,0,60);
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
                        if (joined < 1 || joined > players || seat >= joined) throw new InvalidDataException();
                        players = joined;
                        for (int i = 0; i < links.Length; i++)
                            if ((links[i] != null) != (i < players && i != seat)) throw new InvalidDataException();
                        _ = Punch(); live = true; break;
                    default: throw new InvalidDataException();
                }
            }
        }
        catch (Exception ex) { System.Diagnostics.Debug.WriteLine(ex.Message); }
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
                    await Task.Delay(3000, stop.Token);
                }
            }
            var registering = Register();
            while (!Failed)
            {
                var msg = await socket.ReceiveAsync(stop.Token);
                #if ROOM_TESTS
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
        var data = new byte[Size];
        data[0] = (byte)seat; data[1] = (byte)target;
        RandomNumberGenerator.Fill(data.AsSpan(2, 12));
        using var aes = new AesGcm(links[target]!.Key, 16);
        aes.Encrypt(data.AsSpan(2, 12), payload, data.AsSpan(30), data.AsSpan(14, 16), data.AsSpan(0, 2));
        return data;
    }
    bool Datagram(Link link, byte[] bytes)
    {
        if (link.Endpoint == null || udp == null) return false;
        try { return udp?.Send(bytes, bytes.Length, link.Endpoint) == bytes.Length; }
        catch (Exception ex) when (ex is SocketException or ObjectDisposedException) { return false; }
    }
    void Probe(int target, int kind)
    {
        byte[] payload = new byte[Payload];
        BitConverter.TryWriteBytes(payload, kind);
        Datagram(links[target]!, Encode(target, payload));
    }
#if ROOM_TESTS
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
    void Receive(byte[] data, IPEndPoint? from)
    {
        int sender = data[0];
        if (sender >= players || data[1] != seat || links[sender] is not Link link) return;
        if (from != null && !from.Equals(link.Endpoint)) return;
        Span<byte> payload = stackalloc byte[Payload];
        try
        {
            using var aes = new AesGcm(link.Key, 16);
            aes.Decrypt(data.AsSpan(2, 12), data.AsSpan(30), data.AsSpan(14, 16), payload, data.AsSpan(0, 2));
        }
        catch (CryptographicException) { return; }
        int index = BitConverter.ToInt32(payload);
        if(index==ConPacket){
            if(from==null && live && snapshot[7] is >=193 and <=196 &&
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
                // PartyCommit is received on this thread, but validated by
                // the waiting game thread. Keep the wire bytes until the
                // negotiated frame size and command format are both known.
                if(party==null && wantsControllers){
                    if(earlyControllers.Count < 4 * History * 4)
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
    readonly byte[] snapshot=new byte[29];
    byte[]? published;
    int pending,accepted;
    bool rosterSeen;
    long connectedAt, soloDeadline;
    // Earlier character servers silently ignore a one-seat start. Never
    // abandon the room on timeout alone. Require a second, explicit choice
    // and check membership and the exact advertised card again under gate.
    bool CanStartSolo(byte[] command) =>
        !Failed && !live && rosterSeen && pending==0 && seat==0 && joined==1 &&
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
            snapshot.CopyTo(local.snapshot,0);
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
            if(!live && (published==null || !listing.SequenceEqual(published))){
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
            reply[30]=0;
            if(soloDeadline!=0 && CanStartSolo(command))
                reply[30]=(byte)(Environment.TickCount64<soloDeadline?1:2);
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
        ? snapshot[0]<=1 && joined is >=2 and <=4 && snapshot[5] is >=2 and <=4 &&
          Enumerable.Range(0,joined).All(i=>snapshot[7*i+7]==snapshot[7] && snapshot[7*i+1]!=0)
        : ConReady();
    bool ConReady()=>snapshot[0]==0 && snapshot[7] is >=193 and <=196 && joined>=2 &&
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
        if(index==CommandTail && discLoop){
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
            payload.Slice(12,Math.Min(FrameSize,48)).CopyTo(controller);
            if(discLoop && payload[60]!=0){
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
            if(importOwners[0]>4)return 2;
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
            int size = importOwners[0] - 4;
            if (!receivingCampaign || size <= 0 || size > MaxOffer) return 0;
            int done = seat == 0 ? sentCampaign : received;
            // The final poll still has to pass the digest and decode checks.
            return (byte)Math.Min(99, 100 * done / size);
        }
    }
    // A host advertises 4 + compressed length. Only explicitly consenting
    // guests announce 4. Normal imports use the distinct seat IDs 0..3.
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
    const int ImportReady = -12, ImportData = -13, ImportDone = -14, Chunk = Payload - 16;
    readonly int[] importOwners = [-1,-1,-1,-1];
    readonly int[] nextOwners = [-1,-1,-1,-1];
    readonly byte[]?[] importHashes = new byte[4][];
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
        if (kind == ImportReady && field >= 0 && field <= 4 + MaxOffer && importOwners[sender] < 0)
            importOwners[sender] = field;
        if (kind == ImportData && incoming != null && sender == importing &&
            field == received && received < incoming.Length)
        {
            int total = receivingCampaign ? importOwners[0] - 4 : incoming.Length;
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
        int purpose = campaign ? 4 + (seat == 0 ? local.Length : 0) : owner;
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
            var packet = new byte[Payload];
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
            size = campaign ? importOwners[0] - 4 : CharacterBytes + ExtensionSize;
            if (size < 1 || size > local.Length ||
                importOwners.Take(players).Skip(campaign ? 1 : 0).Any(x => x != (campaign ? 4 : owner)))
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
                if (Failed || Environment.TickCount64 >= deadline)
                    throw new IOException("Party handshake failed. Use matching multiplayer builds on every peer.");
                if (pendingParty.Remove((kind, sender), out var body)) return body;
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
    internal int FrameSize => discLoop ? 50+CommandBytes : 36;
    const int CommandTail=-103;
    readonly Dictionary<(int seat,int tick),byte[]> tails=new();
    byte[]? firstFragment;
    int sentEvent, receivedEvent;
    readonly Queue<(int Frame, byte[] Record)> pendingEvents = new();
    const int NativeEvent = -15, CharacterCheck = -16;
    // Compare like ticks only. No barrier or wait on the simulation thread.
    readonly Dictionary<int,byte[][]> checks = new();
    int checkedTick;
    byte checkResult;
#if ROOM_TESTS
    internal byte TestCheckResult {get {lock(gate)return checkResult;}}
#endif
    void RegisterCheck(int frame,int sender,ReadOnlySpan<byte> data)
    {
        if(frame<=checkedTick || sender<0 || sender>=players)return;
        if(!checks.TryGetValue(frame,out var rows))
            checks[frame]=rows=new byte[players][];
        rows[sender]??=data.ToArray();
        if(rows.Any(row=>row==null))return;
        checkedTick=frame;
        checkResult=1;
        for(int i=0;i<players;i++)
            if(rows.Any(row=>!row.AsSpan(i*4,4).SequenceEqual(rows[0].AsSpan(i*4,4))))
                checkResult|=(byte)(2<<i);
        checks.Remove(frame);
        Console.Error.WriteLine($"[party] character check {frame} mask {checkResult>>1}");
    }
    internal async Task<byte> CheckCharacters(byte[] data)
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
        lock(gate)return checkedTick>=tick-300?checkResult:(byte)0;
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
        long deadline = Environment.TickCount64 + 8000;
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
            packet[29] = 1; // schema
            if (generation == 0 && nativeOffer != null) nativeOffer.CopyTo(packet,34);
            // Old peers echo the offer unchanged. Require a positive vote
            // from every guest before committing the native save extension.
            if (generation == 0 && liveRequested) packet[40] = 1;
            // Keep the host in slot zero. The initial assignment follows join order.
            for (int i = 0; i < players; i++) packet[30+i] = (byte)(party?.Slots[i] ?? i);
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
                var ack = WaitParty(PartyAck, i, deadline);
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
        int[] slots = packet.Skip(30).Take(players).Select(x => (int)x).ToArray();
        if (packet[29] != 1 || packet[28] != players || id == Guid.Empty ||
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
    readonly int[] stoppedAt = [-1, -1, -1, -1];
    readonly uint[] stoppedArea = new uint[4];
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
                if (i == seat || stoppedAt[i] < 0 || (seat != 0 && i != 0)) continue;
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
            if (i != seat && (kind == EndInput || seat == 0 || i == 0))
            {
                if (kind == EndInput && latest is byte[] tail) await Send(Encode(i, tail));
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
                if (i == seat || (seat != 0 && i != 0)) continue;
                while (true)
                {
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

    int NativeBase => inputBase+(generation==0?1:0); // first sample negotiates
    bool ValidFrame(ReadOnlySpan<byte> frame,int sender,int at) =>
        at>=NativeBase && frame.Length==FrameSize && (frame[35]==0 || (pickupIntent && frame[35]>=2)) &&
        BitConverter.ToInt32(frame)==0xbd3f && BitConverter.ToInt32(frame[4..])==at-NativeBase+1 &&
        frame[8]==(((1<<players)-1)<<4 | sender) && frame[9]==1 && frame[10]==1 &&
        frame[11]==255 && BitConverter.ToInt32(frame[24..])==-1;

    public async Task Sample(byte[] input, byte[] result)
    {
        if (!live || Failed) throw new IOException();
        if (authority && party == null) await Task.Run(() => CommitParty(0));
        if (authority && Revision != generation) throw new IOException("Party not committed");
        int Slot(int sender) => party?.Slots[sender] ?? sender;
        bool original=controllers && tick>=NativeBase;
        if(original){
            if(!ValidFrame(input,seat,tick) || result.Length!=4*FrameSize)
                throw new IOException("Invalid local controller frame");
            Array.Clear(history);
            BitConverter.TryWriteBytes(history,ControllerFrame);
            BitConverter.TryWriteBytes(history.AsSpan(4),generation);
            BitConverter.TryWriteBytes(history.AsSpan(8),tick);
            input.AsSpan(0,Math.Min(FrameSize,48)).CopyTo(history.AsSpan(12));
            if(discLoop && input[49]!=0){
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
        latest = history.ToArray();
        frames[seat][tick % 32] = input;
        for (int i = 0; i < players; i++)
        {
            if (links[i] is not Link link) continue;
            var packet = Encode(i, history);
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
            long until = Environment.TickCount64 + 30000;
            for (int i = 0; i < players; i++)
            {
                while (true)
                {
                    lock (gate)
                    {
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
                        if (Monitor.Wait(gate, 80)) continue;
                    }
                    // Re-send history on the reliable path if UDP stops working.
                    if (links[i] is Link stalled)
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
        if(started && localCheckpoints)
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
            int slot=nextName++ & 3;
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

    readonly bool pal, usSimulation, relayOnly, localCheckpoints;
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

    public GameLink(System.Diagnostics.ProcessStartInfo start, string home, string? game = null)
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
        service=projectId==null ? "" : ProjectSettings.Endpoint(root);
        var name = "champions-" + Guid.NewGuid().ToString("N");
        if (OperatingSystem.IsLinux()) name = Path.Combine(home, name);
        pipe = new(name, PipeDirection.InOut, 1, PipeTransmissionMode.Byte, PipeOptions.Asynchronous | PipeOptions.CurrentUserOnly);
        start.Environment["RTA_ROOM_PIPE"] = name;
        start.Environment.Remove("RTA_ROOM_CONFIGURED");
        if (service.Length > 0) start.Environment["RTA_ROOM_CONFIGURED"] = "1";
        _ = Task.Run(Serve);
    }
    public volatile int CurrentCode;
#if ROOM_TESTS
    internal volatile int TestSlot = -1;
    internal Guid TestSession;
    internal int TestDistinctFrames;
    internal readonly byte[]?[] TestCharacters=new byte[4][];
    internal int TestImportOwner = -1;
    internal Action<int,byte[]>? TestButtons;
#endif
    async Task Serve()
    {
        OnlineRoom? room = null;
        Task<byte[]>? transfer = null;
        try
        {
            await pipe.WaitForConnectionAsync();
            byte[] command = new byte[16], reply = new byte[33];
            byte[] heroName=new byte[15], lobbyNames=new byte[60];
            while (pipe.IsConnected)
            {
                await pipe.ReadExactlyAsync(command);
                Array.Clear(reply);
                try
                {
                    switch (command[0])
                    {
                        case 1:
                            room?.Dispose();
                            transfer=null;
                            room = new OnlineRoom(relayOnly,localCheckpoints);
                            string profile=Encoding.ASCII.GetString(command,2,2)+Encoding.ASCII.GetString(command,8,8);
                            profile=profile.TrimEnd('\0');
                            _ = room.Run(new Uri(service), BitConverter.ToInt32(command, 4), command[1]&63,
                                profile.Length==0?"Player":profile,(command[1]&128)!=0,pal,usSimulation && (command[1]&64)!=0,content:content,projectId:projectId);
                            break;
                        case 2: break;
                        case 3: _ = room!.Start(); break;
                        case 4:
                            if (command[1] == 0xd4) await room!.FirstLiveSample(command, reply);
                            else if (command[1] == 0xd3) await room!.FirstSampleProbe(command, reply);
                            else await room!.Sample(command[8..16], reply);
#if ROOM_TESTS
                            TestSession = room.SessionId;
                            TestSlot = room.PartySlot;
                            if (command[1] != 0xd3 && command[1] != 0xd4 && !reply.AsSpan(0,8).SequenceEqual(reply.AsSpan(8,8))) TestDistinctFrames++;
#endif
                            break;
                        case 11:
                            if(command[1]!=(room!.FrameSize==36?0:room!.FrameSize))
                                throw new IOException("Controller frame format mismatch");
                            var nativeInput=new byte[room!.FrameSize];
                            var nativeResult=new byte[4*room!.FrameSize];
                            await pipe.ReadExactlyAsync(nativeInput);
#if ROOM_TESTS
                            // Headless games can exceed 150 inputs/s. Three relay
                            // recipients plus burst fixtures hit the 600 msg/s cap.
                            TestButtons?.Invoke(TestSlot,nativeInput);
                            if(TestSlot==0)await Task.Delay(TestButtons==null?10:5);
#endif
                            await room!.Sample(nativeInput,nativeResult);
#if ROOM_TESTS
                            if(!nativeResult.AsSpan(12,2).SequenceEqual(nativeResult.AsSpan(room!.FrameSize+12,2))) TestDistinctFrames++;
#endif
                            await pipe.WriteAsync(reply);
                            await pipe.WriteAsync(nativeResult);
                            continue;
                        case 10:
                            var hashes=new byte[16];
                            await pipe.ReadExactlyAsync(hashes);
                            reply[0]=await room!.CheckCharacters(hashes);
                            await pipe.WriteAsync(reply);
                            continue;
                        case 9:
                            var record = new byte[command[1] is 4 or 5 ? 82 : 55];
                            await pipe.ReadExactlyAsync(record);
                            var decision = command[1]==0 ? await room!.Gameplay(record) : await room!.HostCommand(command[1],record);
                            await pipe.WriteAsync(reply);
                            await pipe.WriteAsync(decision);
                            continue;
                        case 14:
                            // Negotiate on the first fixed-size reply so older runners
                            // and launchers never see an unexpected pipe payload.
                            bool withNames=command[2]==1;
                            if(command[15]!=0 && command[15]!=nativeCampaign)
                                throw new InvalidDataException("Incompatible campaign runner. Rebuild the game.");
                            if(withNames)await pipe.ReadExactlyAsync(heroName);
                            if(command[1]==2 && room!.ConfirmOffline(command) is OnlineRoom local){
                                room.Dispose();
                                room=local;
                                CurrentCode=0;
                            }
                            await room!.Stage(command,reply,withNames?heroName:null,lobbyNames);
                            if(reply[0]==2 && reply[8]!=0 &&
                               (reply[8]!=nativeCampaign || command[15]!=reply[8]))
                                throw new InvalidDataException("Native CON campaign not accepted");
                            reply[31]=1;
                            await pipe.WriteAsync(reply);
                            if(withNames)await pipe.WriteAsync(lobbyNames);
                            continue;
                        case 12:
                            var world = new byte[OnlineRoom.WorldBytes];
                            await pipe.ReadExactlyAsync(world);
                            if(transfer!=null)throw new IOException("Campaign transfer already active");
                            var source=room!;
                            transfer=Task.Run(()=>source.Campaign(world));
                            await pipe.WriteAsync(reply);
                            continue;
                        case 13:
                            if(transfer==null)throw new IOException("Campaign transfer missing");
                            if(!transfer.IsCompleted){
                                reply[1]=room!.CampaignProgress();
                                await pipe.WriteAsync(reply);
                                continue;
                            }
                            var restored=await transfer;
                            transfer=null;
                            reply[0]=1;
                            await pipe.WriteAsync(reply);
                            await pipe.WriteAsync(restored);
                            continue;
                        case 8:
                            var character = new byte[OnlineRoom.CharacterBytes];
                            await pipe.ReadExactlyAsync(character);
                            var selected = await room!.Import(command[1], character);
#if ROOM_TESTS
                            TestCharacters[command[1]]=selected;
                            TestImportOwner=command[1];
#endif
                            await pipe.WriteAsync(reply);
                            await pipe.WriteAsync(selected);
                            continue;
                        case 6: await room!.BeginArea(BitConverter.ToUInt32(command, 4)); break;
                        case 7: await room!.FinishArea(BitConverter.ToUInt32(command, 4)); break;
                        case 5: room?.Dispose(); room = null; transfer=null; break;
                        default: return;
                    }
                    if (command[0] is not (4 or 6 or 7))
                    {
                        room?.Status(reply);
                        if(command[0]==2 && command[1]==1 && reply[0]==3)
                            reply[30]=room!.CampaignOffer();
                        CurrentCode = room?.Code ?? 0;
                    }
                }
                catch(Exception ex)
                {
                    Console.Error.WriteLine($"[room] operation {command[0]} failed ({ex.Message})");
                    room?.Dispose();
                    Array.Fill(reply, (byte)255);
                    if(ex is RoomFailure failure)reply[32]=failure.Status;
                }
                await pipe.WriteAsync(reply);
            }
        }
        catch (Exception ex) when (ex is IOException or ObjectDisposedException or OperationCanceledException) { }
        finally { room?.Dispose(); }
    }
    public void Dispose(){
        pipe.Dispose();
        CloseOverlay(conOverlay);
    }
}

