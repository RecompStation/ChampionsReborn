using System.Net;
using System.Net.Sockets;
using System.Net.WebSockets;
using System.Security.Cryptography;
using System.Text;
using System.Threading.Channels;
using System.Diagnostics.Metrics;

var builder = WebApplication.CreateBuilder(args);
bool loopbackOnly=Environment.GetEnvironmentVariable("ROOM_LOOPBACK_ONLY")=="1";
if(loopbackOnly){
    if(!Uri.TryCreate(builder.Configuration["urls"],UriKind.Absolute,out var endpoint) ||
       endpoint.Scheme!="http" || endpoint.Host!="127.0.0.1" || endpoint.Port<=0 ||
       endpoint.AbsolutePath!="/" || endpoint.UserInfo!="" || endpoint.Query!="" || endpoint.Fragment!="")
        throw new InvalidOperationException("Use --urls http://127.0.0.1:PORT for the local relay.");
    builder.WebHost.ConfigureKestrel(k=>k.Listen(IPAddress.Loopback,endpoint.Port));
}
builder.WebHost.ConfigureKestrel(k => { k.Limits.MaxConcurrentConnections = 256; k.Limits.MaxConcurrentUpgradedConnections = 128; });
var app = builder.Build();
var gate = new System.Threading.Lock();
int stallMs=loopbackOnly && Environment.GetEnvironmentVariable("ROOM_TEST_STALL")=="1"?800:20000;
var project = Environment.GetEnvironmentVariable("ROOM_PROJECT_ID") ?? "";
if (!System.Text.RegularExpressions.Regex.IsMatch(project, @"\A[a-z0-9][a-z0-9-]{0,62}\z"))
    throw new InvalidOperationException("Set ROOM_PROJECT_ID to the client projectId.");
bool legacy = Environment.GetEnvironmentVariable("ROOM_ALLOW_LEGACY")=="1";
int Limit(string key,int fallback) {
    var text=Environment.GetEnvironmentVariable(key);
    if(text==null)return fallback;
    return int.TryParse(text,out int n) && n is >=1 and <=10000 ? n :
        throw new InvalidOperationException($"Invalid {key}");
}
int connections=Limit("ROOM_CONNECTIONS_PER_MINUTE",60);
int creations=Limit("ROOM_CREATIONS_PER_MINUTE",12);
var counts=new Dictionary<string,(int Connections,int Created)>();
long started=Environment.TickCount64;
// Called under gate. Bound the number of tracked addresses as well as requests.
bool Admit(string address,bool create) {
    long now=Environment.TickCount64;
    if(now-started>=60000){counts.Clear();started=now;}
    if(!counts.TryGetValue(address,out var n) && counts.Count>=4096)return false;
    if(create ? ++n.Created>creations : ++n.Connections>connections)return false;
    counts[address]=n;
    return true;
}
// The gateway overwrites this header. The application port is internal only.
var misses = new Dictionary<string,int>();
long window = Environment.TickCount64;
var rooms = new Dictionary<int, Party>();
var tokens = new Dictionary<string, Player>();
using var discovery = loopbackOnly ? new UdpClient(new IPEndPoint(IPAddress.Loopback,0)) :
    new UdpClient(int.Parse(Environment.GetEnvironmentVariable("ROOM_UDP_PORT") ?? "20974"));
int udpPort = ((IPEndPoint)discovery.Client.LocalEndPoint!).Port;
var stopping = app.Lifetime.ApplicationStopping;
async Task Discover()
{
    while (!stopping.IsCancellationRequested)
    {
        try
        {
            var msg = await discovery.ReceiveAsync(stopping);
            if (msg.Buffer.Length != 24) continue;
            lock (gate)
            {
                if (tokens.TryGetValue(Convert.ToHexString(msg.Buffer), out var player))
                    player.Endpoint = msg.RemoteEndPoint;
            }
        }
        catch (SocketException) { }
        catch (OperationCanceledException) { return; }
    }
}
var discoveryTask = Discover();
app.UseWebSockets(new WebSocketOptions { KeepAliveInterval = TimeSpan.FromSeconds(15), KeepAliveTimeout = TimeSpan.FromSeconds(15) });
app.MapGet("/health", () => "Champions rooms v1");
app.MapGet("/rooms", async (HttpContext ctx) =>
{
    if(loopbackOnly && (ctx.Connection.RemoteIpAddress is not {} remoteIp || !IPAddress.IsLoopback(remoteIp))){
        ctx.Response.StatusCode=403;
        return;
    }
    if (!ctx.WebSockets.IsWebSocketRequest || ctx.Request.Headers.ContainsKey("Origin"))
    {
        ctx.Response.StatusCode = 400; return;
    }
    bool staging = ctx.Request.Headers["X-Champions-Characters"] == "1";
    string profile = ctx.Request.Headers["X-Champions-Profile"].ToString().Trim();
    if(profile.Length>10 || profile.Any(c=>!char.IsAsciiLetterOrDigit(c) && !" _-".Contains(c))){
        ctx.Response.StatusCode=400; return;
    }
    string source = ctx.Connection.RemoteIpAddress?.ToString() ?? "local";
    if(Environment.GetEnvironmentVariable("ROOM_TRUST_GATEWAY")=="1" &&
       IPAddress.TryParse(ctx.Request.Headers["X-Champions-IP"].ToString(),out var remote))
        source=remote.ToString();
    lock(gate) {
        if(!Admit(source,false)){ctx.Response.StatusCode=429;return;}
    }
    bool tagged=ctx.Request.Headers.TryGetValue("X-Champions-Project",out var supplied);
    if(tagged ? supplied.Count!=1 || supplied[0]!=project : !legacy){
        ctx.Response.StatusCode=403;return;
    }
    ctx.Response.Headers["X-Champions-Project"]=project;
    const string usProtocol = "champions.us200.v1";
    const string prefix = usProtocol + ".g";
    var offered=ctx.WebSockets.WebSocketRequestedProtocols;
    string? rules=staging ? offered.FirstOrDefault(s=>s.StartsWith(prefix,StringComparison.Ordinal)) : null;
    string content="";
    int split=rules?.IndexOf(".c",prefix.Length,StringComparison.Ordinal) ?? -1;
    if(split>=0){
        content=rules![(split+2)..];
        if(content.Length!=64 || content.Any(c=>!"0123456789abcdef".Contains(c))){
            ctx.Response.StatusCode=400;
            return;
        }
    }
    var versionRule=split<0 ? rules : rules![..split];
    int gameplay=1;
    if(versionRule!=null && (!int.TryParse(versionRule.AsSpan(prefix.Length),out gameplay) ||
                       gameplay<1 || versionRule!=prefix+gameplay)){
        ctx.Response.StatusCode=400;
        return;
    }
    bool usSimulation = staging && (rules!=null || offered.Contains(usProtocol));
    if(ctx.Request.Headers["X-Champions-Lobby"]=="test5"){
        ctx.Response.StatusCode=403;return;
    }
    // g5105..g5108 identify fixed-size native simulations. Never let
    // an ordinary client request extra seats through a header alone.
    bool adjustable=gameplay==5109;
    int nativeSeats=adjustable ? 8 : gameplay is >=5105 and <=5108 ? gameplay-5100 : 0;
    if(nativeSeats!=0 && (!staging ||
       ctx.Request.Headers["X-Champions-RTA-Seats"]!=nativeSeats.ToString() ||
       ctx.Request.Headers["X-Champions-Hero-Names"]!="1")){
        ctx.Response.StatusCode=400;return;
    }
    using var socket = await ctx.WebSockets.AcceptWebSocketAsync(rules ?? (usSimulation ? usProtocol : null));
    using var stop = CancellationTokenSource.CreateLinkedTokenSource(stopping, ctx.RequestAborted);
    // The extra capability is independent of flex4. An old service will
    // ignore it and give the same client a normal four-seat lobby.
    bool rtaFive = rules!=null && staging &&
                   ctx.Request.Headers["X-Champions-RTA-Seats"]=="5" &&
                   ctx.Request.Headers["X-Champions-Hero-Names"]=="1";
    var me = new Player(stop){Versioned=rules!=null, Name=profile, HeroNames=staging && ctx.Request.Headers["X-Champions-Hero-Names"]=="1", Five=rtaFive || nativeSeats!=0,
        Authority=rules!=null && ctx.Request.Headers["X-Champions-Authority"]=="3",
        Compact=ctx.Request.Headers["X-Champions-Compact"]=="1",
        Efficient=ctx.Request.Headers["X-Champions-Transport"]=="1",
        Recovery=staging && ctx.Request.Headers["X-Champions-Recovery"]=="1",
        Isolation=staging && ctx.Request.Headers["X-Champions-Isolation"]=="1"};
    var ct = stop.Token;
    Party? room = null;
    int code = 0;
    bool resuming=ctx.Request.Headers["X-Champions-Resume"]=="1";
    var reader=me.Queue.Reader;
    if(resuming){
        // Never use the public room code or UDP discovery token to reclaim
        // a slot. The private ticket is sent only inside the WebSocket.
        if(!me.Authority)return;
        stop.CancelAfter(3000);
        byte[] request=new byte[38];
        int read=0;
        try {
            ValueWebSocketReceiveResult part;
            do{
                if(read==request.Length)return;
                part=await socket.ReceiveAsync(request.AsMemory(read),ct);
                if(part.MessageType!=WebSocketMessageType.Binary)return;
                read+=part.Count;
            }while(!part.EndOfMessage);
        }catch(Exception ex) when(ex is OperationCanceledException or WebSocketException or IOException){return;}
        if(read!=request.Length || request[0]!=249)return;
        int slot=request[1];
        code=BitConverter.ToInt32(request,2);
        long acknowledged=BitConverter.ToInt64(request,6);
        lock(gate){
            if(rooms.TryGetValue(code,out var active))
            lock(active.Sync)
            if(active.Authority && active.Playing &&
               active.Gameplay==gameplay && active.Content==content && slot<active.Capacity &&
               (active.Retired & (1<<slot))==0 && active.People[slot].Reattach(request.AsSpan(14),acknowledged,stop)){
                room=active;
                me=room.People[slot];
                // Bind the reader under the same lock as Reattach. If a
                // second retry arrives before Send starts, this connection
                // must never drain the newer connection's replay queue.
                reader=me.Queue.Reader;
                stop.CancelAfter(Timeout.Infinite);
            }
        }
        if(room==null){
            try {await socket.SendAsync(new byte[]{249}.AsMemory(),WebSocketMessageType.Binary,true,ct);}
            catch(Exception ex) when(ex is OperationCanceledException or WebSocketException or IOException){}
            return;
        }
    }
    async Task Send()
    {
        try
        {
            // The queue can legitimately be idle. Only arm the deadline
            // while writing, so a non-reading peer cannot pin the sender.
            using var write=CancellationTokenSource.CreateLinkedTokenSource(ct);
            byte[]? bundle=null;
            while(await reader.WaitToReadAsync(ct))
            while(reader.TryRead(out var item)){
                ct.ThrowIfCancellationRequested();
                var bytes=item.Bytes;
                // Drain only adjacent, already queued controller deliveries.
                // Replay and acknowledgements always use individual records.
                if(item.Bundle && reader.TryPeek(out var next) && next.Bundle && reader.TryRead(out next)){
                    bundle??=new byte[1+8*(2+PacketLength.FiveFrame)];
                    bundle[0]=246;
                    int pos=1;
                    for(int i=0;;i++){
                        System.Buffers.Binary.BinaryPrimitives.WriteUInt16LittleEndian(bundle.AsSpan(pos),(ushort)bytes.Length);
                        bytes.CopyTo(bundle.AsMemory(pos+2));
                        pos+=2+bytes.Length;
                        if(i!=0 && (i==7 || !reader.TryPeek(out next) || !next.Bundle || !reader.TryRead(out next)))break;
                        bytes=next.Bytes;
                    }
                    bytes=bundle.AsMemory(0,pos);
                }
                write.CancelAfter(10000);
                await socket.SendAsync(bytes, WebSocketMessageType.Binary, true, write.Token);
                write.CancelAfter(Timeout.Infinite);
                RelayMetrics.Sent(bytes.Length,bytes.Span[0],reader,item.Bundle);
            }
        }
        finally { stop.Cancel(); }
    }
    bool interrupted=false;
    var sender = Send();
    try
    {
        if(!resuming)stop.CancelAfter(TimeSpan.FromSeconds(10));
        var buffer = new byte[1+7*PacketLength.FiveFrame];
        int rate = 0; long epoch = Environment.TickCount64;
        while (!ct.IsCancellationRequested)
        {
            int size = 0;
            ValueWebSocketReceiveResult r;
            do
            {
                if(size>=buffer.Length && buffer[0]==250 && room?.Authority==true && me.Seat==0 &&
                   buffer.Length<PacketLength.MaxBatch)Array.Resize(ref buffer,PacketLength.MaxBatch);
                if (size >= buffer.Length) return;
                r = await socket.ReceiveAsync(buffer.AsMemory(size), ct);
                if (r.MessageType != WebSocketMessageType.Binary) return;
                size += r.Count;
            } while (!r.EndOfMessage);
            if (Environment.TickCount64 - epoch > 1000) { rate = 0; epoch = Environment.TickCount64; }
            if (++rate > 600 || size == 0) return;
            // Membership always takes the registry before the party lock.
            // Live is monotonic. A waiter crossing GO still takes Sync.
            using (room is {Live:true} ? default : gate.EnterScope())
            using (room is null ? default : room.Sync.EnterScope())
            {
                if(me.Stop!=stop)return;
                ++me.Received;
                if (room == null)
                {
                    // CR50 requires an edition-aware service. Older servers reject
                    // it before allocating a seat in a 60 Hz session.
                    if (size != 9) return;
                    // CR60 requires the US 2.00 simulation contract on every seat.
                    // Keep legacy builds isolated even when the ISO is the same.
                    var simulation = buffer.AsSpan(0,4).SequenceEqual("CR60"u8) ? Simulation.Us200 :
                        buffer.AsSpan(0,4).SequenceEqual("CR50"u8) ? Simulation.LegacyPal : Simulation.Legacy;
                    if (usSimulation != (simulation == Simulation.Us200)) return;
                    if (simulation != Simulation.Legacy ? !staging : !buffer.AsSpan(0,4).SequenceEqual("CR03"u8)) return;
                    code = BitConverter.ToInt32(buffer, 4);
                    if (code == 0)
                    {
                        if (((buffer[8]<2 || buffer[8]>(adjustable?8:4))) || rooms.Count >= 64 || !Admit(source,true)) return;
                        // Old clients can only enter eight digits. Keep their rooms separate.
                        do code = profile.Length==0 ? RandomNumberGenerator.GetInt32(10000000,100000000)
                                                   : RandomNumberGenerator.GetInt32(1000,10000); while (rooms.ContainsKey(code));
                        bool flexible = ctx.Request.Headers["X-Champions-Lobby"] == "flex4";
                        rooms.Add(code, new Party(nativeSeats!=0 ? nativeSeats : flexible ? (rtaFive?5:4) : buffer[8], staging, simulation, gameplay, content){Limit=adjustable?buffer[8]:8});
                    }
                    else {
                        long now=Environment.TickCount64;
                        if(now-window>=60000){misses.Clear();window=now;}
                        if(misses.GetValueOrDefault(source)>=8 || misses.Count>=4096)return;
                    }
                    if (!rooms.TryGetValue(code, out var found) ||
                        found.Staging!=staging || found.Live || found.People.Count >= Math.Min(found.Capacity,found.Limit) ||
                        (found.People.Count>=4 && (!me.Five || !found.AllowsFive))){
                        misses[source]=misses.GetValueOrDefault(source)+1;
                        return;
                    }
                    if(found.Profile != simulation || found.Gameplay!=gameplay || found.Content!=content){
                        misses[source]=misses.GetValueOrDefault(source)+1;
                        me.Text(found.Profile==simulation && me.Versioned ? "GAMEPLAY" : "EDITION");
                        // Leave the queue alive until the guest receives the reason.
                        continue;
                    }
                    room = found;
                    me.Seat = room.People.Count;
                    room.People.Add(me);
                    tokens.Add(me.Token, me);
                    stop.CancelAfter(TimeSpan.FromMinutes(10));
                    int capacity=me.Five?room.Capacity:Math.Min(4,room.Capacity);
                    me.Text($"HELLO {code} {me.Seat} {capacity} {me.Token} {udpPort}"+(me.HeroNames?" HERO15":""));
                    foreach (var p in room.People){
                        if(p.Name.Length>0)
                            foreach(var q in room.People)
                                if(q.Name.Length>0)p.Text($"NAME {q.Seat} {q.Name}");
                        p.Text($"COUNT {room.People.Count}");
                    }
                    if(staging)room.Publish();
                }
                else if (!room.Live)
                {
                    if(room.Staging){
                        if(adjustable && size==2 && buffer[0]==4 && me.Seat==0){
                            if(room.Pending==0 && buffer[1] is >=2 and <=8 && buffer[1]>=room.People.Count)
                                room.Limit=buffer[1];
                            foreach(var member in room.People)member.Text($"LIMIT {room.Limit}");
                            continue;
                        }
                        if((size==9 || (size==24 && me.HeroNames)) && buffer[0]==2){
                            if(size==24)for(int i=9;i<size;i++)
                                if(buffer[i]>126 || buffer[i]==37 || (buffer[i]!=0 && buffer[i]<32))return;
                            Array.Clear(room.Names,15*me.Seat,15);
                            if(size==24 && buffer[2]!=0)Array.Copy(buffer,9,room.Names,15*me.Seat,15);
                            if(buffer[1]>3 || buffer[2]>7 || buffer[4]>=12 ||
                               (buffer[2]!=0 && buffer[3]==0))return;
                            if(me.Seat==0)room.Snapshot[0]=buffer[1];
                            buffer.AsSpan(2,7).CopyTo(room.Snapshot.AsSpan(1+7*me.Seat));
                            room.Publish();
                            continue;
                        }
                        if(size==2+room.Snapshot.Length && buffer[0]==1 && me.Seat==0){
                            if((adjustable || nativeSeats==0 || room.People.Count==nativeSeats) &&
                               (room.People.Count<5 || room.AllowsFive) &&
                               (room.People.Count>=2 || room.Snapshot[0]!=3) && buffer[1]==room.People.Count &&
                               room.People.All(p=>room.Snapshot[1+7*p.Seat]!=0) &&
                               buffer.AsSpan(2,room.Snapshot.Length).SequenceEqual(room.Snapshot)){
                                room.Pending=++room.Serial;
                                foreach(var p in room.People)p.Text($"PREPARE {room.Pending}");
                            }
                            continue;
                        }
                        if(size!=5 || buffer[0]!=3)return;
                        if(room.Pending==0 || BitConverter.ToInt32(buffer,1)!=room.Pending)continue;
                        me.Accepted=room.Pending;
                        if(room.People.Any(p=>p.Accepted!=room.Pending))continue;
                    }else if (size != 1 || buffer[0] != 1 || me.Seat != 0) return;
                    // Freeze membership under gate before publishing links or routing packets.
                    room.Capacity = room.People.Count;
                    room.Live = true;
                    foreach (var p in room.People)
                    {
                        p.Stop.CancelAfter(Timeout.Infinite);
                        foreach (var q in room.People)
                        {
                            if (p.Seat >= q.Seat) continue;
                            var key = Convert.ToHexString(RandomNumberGenerator.GetBytes(32));
                            p.Text($"LINK {q.Seat} {q.Endpoint?.ToString() ?? "-"} {key}");
                            q.Text($"LINK {p.Seat} {p.Endpoint?.ToString() ?? "-"} {key}");
                        }
                    }
                    room.Isolation=room.Capacity>=2 && (room.Capacity<=4 || nativeSeats!=0) && room.People.All(p=>p.Isolation);
                    room.Recovery=room.Isolation || (room.Capacity is >=2 and <=4 && room.People.All(p=>p.Recovery));
                    room.Authority=room.Isolation && room.People.All(p=>p.Authority);
                    room.Compact=room.Authority && room.Capacity>4 && room.People.All(p=>p.Compact);
                    room.Efficient=room.Authority && room.People.All(p=>p.Efficient);
                    foreach (var p in room.People){
                        if(room.Authority)p.EnableResume(room.Compact,room.Efficient);
                        else p.Text(room.Isolation?"GO ISOLATION":room.Recovery?"GO RECOVERY":"GO");
                    }
                }
                else
                {
                    if(me.Gone)return;
                    // Only the committed host may end a guest's controller
                    // stream. Order LOST after all accepted batches, block
                    // ticket reuse and leave every remaining seat in place.
                    if(buffer[0]==247){
                        if(!room.Authority || !room.Playing || me.Seat!=0 ||
                           size!=2 || buffer[1]==0 || buffer[1]>=room.Capacity)return;
                        var isolated=room.People[buffer[1]];
                        if(!isolated.Gone && room.RemoveGuest(isolated))isolated.Stop.Cancel();
                        continue;
                    }
                    if(buffer[0]==248){
                        if(!room.Authority || me.Seat==0 || size!=5)return;
                        me.ReplayState(BitConverter.ToUInt32(buffer,1));
                        continue;
                    }
                    if(buffer[0]==250){
                        if(!room.Authority || me.Seat!=0 || (size-1)%(room.Capacity-1)!=0)return;
                        int step=(size-1)/(room.Capacity-1);
                        if(step is <50 or >PacketLength.State)return;
                        for(int pos=1,i=1;i<room.Capacity;i++,pos+=step)
                            if(buffer[pos]!=0 || buffer[pos+1]!=i)return;
                        for(int pos=1,i=1;i<room.Capacity;i++,pos+=step){
                            if(room.People[i].Gone)continue;
                            byte[] delivery=new byte[1+step];
                            delivery[0]=250;
                            buffer.AsSpan(pos,step).CopyTo(delivery.AsSpan(1));
                            room.People[i].PutState(delivery);
                        }
                        continue;
                    }
                    if(room.Recovery && size==1 && buffer[0]==253 && me.Seat==0){
                        room.Playing=true;
                        continue;
                    }
                    // Only the host may request an isolation. A newly committed
                    // controller batch invalidates an in-flight request. Queue
                    // LOST under the same lock and reject later guest traffic.
                    if(room.Isolation && room.Playing && me.Seat==0 && size==6 && buffer[0]==251 &&
                       buffer[1]>0 && buffer[1]<room.Capacity){
                        var guest=room.People[buffer[1]];
                        if(!guest.Gone && guest.Batches>0 && guest.Batches==BitConverter.ToInt32(buffer,2) &&
                           Environment.TickCount64-guest.LastBatch>=stallMs){
                            room.RemoveGuest(guest);
                            guest.Stop.Cancel();
                        }
                        continue;
                    }
                    // Commit all encrypted copies of a controller sample
                    // under the same lock as disconnect notifications. AUTH3
                    // hosts also batch to leave headroom for catch-up.
                    int stride=room.Capacity>4?PacketLength.FiveFrame:PacketLength.Value;
                    if(room.Compact && size==1+(room.Capacity-1)*PacketLength.Compact)
                        stride=PacketLength.Compact;
                    if(room.Recovery && (me.Seat!=0 || room.Authority) && size==1+(room.Capacity-1)*stride && buffer[0]==252){
                        int offset=1;
                        foreach(var recipient in room.People){
                            if(recipient==me)continue;
                            if(buffer[offset]!=me.Seat || buffer[offset+1]!=recipient.Seat)return;
                            offset+=stride;
                        }
                        // One immutable copy shared by the queues and replay
                        // windows. The receive buffer is reused on the next read.
                        var batch=buffer.AsMemory(0,size).ToArray();
                        offset=1;
                        foreach(var recipient in room.People){
                            if(recipient==me)continue;
                            recipient.Put(batch.AsMemory(offset,stride),room.Efficient);
                            offset+=stride;
                        }
                        ++me.Batches;
                        me.LastBatch=Environment.TickCount64;
                        continue;
                    }
                    // The host has processed the native guest exit and its
                    // retirement announcement. Keep routing until that guest
                    // finishes the exit countdown, without renumbering seats.
                    if(size==2 && buffer[0]==254 && me.Seat==0 && room.Staging &&
                       room.Capacity is 3 or 4 && (buffer[1]&1)==0 &&
                       buffer[1]<(1<<room.Capacity)){
                        room.Retired|=buffer[1];
                        continue;
                    }
                    if (size == 2 && buffer[0] == 255 && buffer[1] < room.Capacity && buffer[1] != me.Seat)
                    {
                        room.People[buffer[1]].Put(new byte[]{255, (byte)me.Seat});
                        continue;
                    }
                    if (size != PacketLength.Value && !(room.Capacity>4 && size==PacketLength.FiveFrame))return;
                    if (buffer[0] != me.Seat || buffer[1] >= room.Capacity || buffer[1] == me.Seat) return;
                    room.People[buffer[1]].Put(buffer[..size]);
                }
            }
        }
        interrupted=true;
    }
    catch (Exception ex) when (ex is WebSocketException or OperationCanceledException or IOException) { interrupted=true; }
    finally
    {
        // Keep the original seat and its ordered suffix briefly. A successful
        // handoff replaces Stop under gate; the old handler then has no rights.
        Task? handoff;
        lock(gate)
        using(room is null ? default : room.Sync.EnterScope())
            handoff=interrupted && room?.Authority==true && room.Playing &&
            !me.Gone && me.Stop==stop && !stopping.IsCancellationRequested ? me.Replaced.Task : null;
        if(handoff!=null)await Task.WhenAny(handoff,Task.Delay(4500,stopping));
        lock (gate)
        using(room is null ? default : room.Sync.EnterScope())
        {
            if (me.Stop==stop && room != null && rooms.TryGetValue(code, out var current) && current == room)
            {
                tokens.Remove(me.Token);
                if(!room.RemoveGuest(me)){
                    rooms.Remove(code);
                    foreach (var p in room.People) { tokens.Remove(p.Token); if(!p.Gone)p.Stop.Cancel(); }
                }
            }
        }
        stop.Cancel();
        try { await sender; } catch (Exception ex) when (ex is OperationCanceledException or WebSocketException) { }
    }
});
await app.RunAsync();
await discoveryTask;

enum Simulation { Legacy, LegacyPal, Us200 }
sealed class Party(int capacity,bool staging,Simulation simulation,int gameplay,string content)
{
    public readonly Simulation Profile=simulation;
    public readonly string Content=content;
    public readonly int Gameplay=gameplay;
    public int Retired;
    public readonly System.Threading.Lock Sync=new();
    public bool Recovery,Playing,Isolation,Authority,Compact,Efficient;
    // Under Sync (also gate before GO). Only lobbies compact seats.
    public bool RemoveGuest(Player guest){
        if(guest.Gone)return true;
        // Expanded clients must all support retaining a neutral seat.
        if(Live && Capacity>4 && !Isolation)return false;
        if(Live && guest.Seat!=0 && (Playing || (Retired & (1<<guest.Seat))!=0)){
            guest.Gone=true;
            if((Retired & (1<<guest.Seat))==0)
                foreach(var peer in People)peer.Text($"LOST {guest.Seat}");
            return true;
        }
        if(Live || !Staging || guest.Seat==0 || !People[0].Versioned ||
           People.Skip(guest.Seat+1).Any(p=>!p.Versioned))return false;
        int slot=guest.Seat;
        People.RemoveAt(slot);
        for(int i=slot;i<People.Count;i++){
            Array.Copy(Snapshot,1+7*(i+1),Snapshot,1+7*i,7);
            Array.Copy(Names,15*(i+1),Names,15*i,15);
            People[i].Seat=i;
            People[i].Text($"SEAT {i}");
        }
        Array.Clear(Snapshot,1+7*People.Count,7);
        Array.Clear(Names,15*People.Count,15);
        foreach(var p in People){
            p.Accepted=0;
            foreach(var q in People.Skip(slot))
                if(p.Name.Length>0 && q.Name.Length>0)p.Text($"NAME {q.Seat} {q.Name}");
            p.Text($"COUNT {People.Count}");
        }
        Publish();
        return true;
    }
    public bool Staging=staging;
    public int Pending,Serial;
    // Keep four wire slots even in normal rooms with a lower seat limit.
    public readonly byte[] Snapshot=new byte[1+7*Math.Max(capacity,4)];
    public readonly byte[] Names=new byte[15*Math.Max(capacity,4)];
    public bool AllowsFive=>(Snapshot[0]<2 && (Snapshot[7]==0 || (Gameplay is >=5105 and <=5109 && Snapshot[7]==201)) && People.All(p=>p.Five));
    public void Publish(){
        Pending=0;
        foreach(var p in People){
            if(Gameplay==5109)p.Text($"LIMIT {Limit}");
            int seats=p.Five ? Math.Max(Capacity,4) : 4;
            var roster="ROSTER "+Convert.ToHexString(Snapshot.AsSpan(0,1+7*seats));
            p.Text(p.HeroNames?roster+Convert.ToHexString(Names.AsSpan(0,15*seats)):roster);
        }
    }
    public int Limit=8;
    public int Capacity = capacity;
    public volatile bool Live;
    public List<Player> People = new();
}
readonly record struct Delivery(ReadOnlyMemory<byte> Bytes,bool Bundle=false);
sealed class Player(CancellationTokenSource stop)
{
    public CancellationTokenSource Stop = stop;
    public bool HeroNames,Versioned,Five,Gone,Recovery,Isolation,Authority,Compact,Efficient;
    public int Batches;
    public long LastBatch;
    public string Name = "";
    public string Token = Convert.ToHexString(RandomNumberGenerator.GetBytes(24));
    public int Seat,Accepted;
    public IPEndPoint? Endpoint;
    // A resumed socket gets its own reader. Writes for a seat are serialized
    // by the party lock; readers of an abandoned queue never see new writes.
    static Channel<Delivery> NewQueue(int capacity)=>Channel.CreateBounded<Delivery>(
        new BoundedChannelOptions(capacity){SingleReader=true,SingleWriter=true});
    public Channel<Delivery> Queue = NewQueue(128);
    public TaskCompletionSource Replaced=new(TaskCreationOptions.RunContinuationsAsynchronously);
    public long Received;
    long sent;
    int retained;
    byte[]? ticket;
    readonly Queue<Delivery> recent=new();
    public void EnableResume(bool compact,bool efficient){
        var key=RandomNumberGenerator.GetBytes(24);
        Text($"GO ISOLATION AUTH3 {Convert.ToHexString(key)}"+(compact?" COMPACT1":"")+(efficient?" TRANSPORT1":""));
        ticket=key;
    }
    // This stream counts host records across area changes, independently of
    // the socket resume cursor. Replays never advance the host serial.
    readonly byte[]?[] states=new byte[32][];
    uint stateSerial;
    long lastReplay;
    public void PutState(byte[] data){
        states[++stateSerial%32]=data;
        Put(data);
    }
    public void ReplayState(uint serial){
        if(serial==0 || serial>stateSerial || stateSerial-serial>=32 ||
           Environment.TickCount64-lastReplay<100)return;
        if(states[serial%32] is not byte[] original)return;
        lastReplay=Environment.TickCount64;
        Put(original);
    }
    public void Put(ReadOnlyMemory<byte> data,bool bundle=false) {
        if(Gone)return;
        var delivery=new Delivery(data,bundle);
        if(ticket!=null){
            ++sent;
            recent.Enqueue(delivery);
            retained+=data.Length;
            while(recent.Count>512 || retained>4194304)retained-=recent.Dequeue().Bytes.Length;
        }
        if (!Queue.Writer.TryWrite(delivery)) Stop.Cancel();
    }
    public bool Reattach(ReadOnlySpan<byte> proof,long ack,CancellationTokenSource replacement){
        if(Gone || ticket==null || !CryptographicOperations.FixedTimeEquals(proof,ticket) ||
           ack<sent-recent.Count || ack>sent)return false;
        var queue=NewQueue(Math.Max(128,(int)(sent-ack)+64));
        byte[] ready=new byte[9];
        ready[0]=249;
        BitConverter.TryWriteBytes(ready.AsSpan(1),Received);
        queue.Writer.TryWrite(new Delivery(ready));
        foreach(var data in recent.Skip((int)(ack-(sent-recent.Count))))queue.Writer.TryWrite(data);
        var prior=Stop;
        Stop=replacement;
        Queue=queue;
        Replaced.TrySetResult();
        Replaced=new(TaskCreationOptions.RunContinuationsAsynchronously);
        prior.Cancel();
        return true;
    }
    public void Text(string data) => Put(Encoding.ASCII.GetBytes(data));
}
static class PacketLength {
    public const int State=65536+20+30, MaxBatch=1+7*State;
    public const int Value = 2 + 12 + 16 + 4 + 8 * 8;
    public const int FiveFrame = 2 + 12 + 16 + 12 + 370;
    public const int Compact = 30 + 12 + 48 + 64 + 8;
}

// Subscribe locally with dotnet-counters. No public endpoint or player identifiers.
static class RelayMetrics {
    static readonly Meter Meter=new("Champions.Rooms");
    static readonly Counter<long> Bytes=Meter.CreateCounter<long>("relay.sent.bytes","By");
    static readonly Counter<long> Sends=Meter.CreateCounter<long>("relay.sends");
    static readonly Histogram<int> Depth=Meter.CreateHistogram<int>("relay.queue.remaining");
    public static void Sent(int size,byte marker,ChannelReader<Delivery> reader,bool controller){
        if(!Bytes.Enabled && !Sends.Enabled && !Depth.Enabled)return;
        var tag=new KeyValuePair<string,object?>("kind",marker==246?"bundle":marker==250?"state":
            controller?"controller":"other");
        Bytes.Add(size,tag);
        Sends.Add(1,tag);
        if(Depth.Enabled && reader.CanCount)Depth.Record(reader.Count);
    }
}

