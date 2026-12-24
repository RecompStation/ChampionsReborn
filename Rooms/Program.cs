using System.Net;
using System.Net.Sockets;
using System.Net.WebSockets;
using System.Security.Cryptography;
using System.Text;
using System.Threading.Channels;

var builder = WebApplication.CreateBuilder(args);
builder.WebHost.ConfigureKestrel(k => { k.Limits.MaxConcurrentConnections = 256; k.Limits.MaxConcurrentUpgradedConnections = 128; });
var app = builder.Build();
var gate = new object();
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
int udpPort = int.Parse(Environment.GetEnvironmentVariable("ROOM_UDP_PORT") ?? "20974");
using var discovery = new UdpClient(udpPort);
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
    using var socket = await ctx.WebSockets.AcceptWebSocketAsync(rules ?? (usSimulation ? usProtocol : null));
    using var stop = CancellationTokenSource.CreateLinkedTokenSource(stopping, ctx.RequestAborted);
    var me = new Player(stop){Versioned=rules!=null, Name=profile, HeroNames=staging && ctx.Request.Headers["X-Champions-Hero-Names"]=="1"};
    var ct = stop.Token;
    Party? room = null;
    int code = 0;
    async Task Send()
    {
        try
        {
            await foreach (var bytes in me.Queue.Reader.ReadAllAsync(ct))
                await socket.SendAsync(bytes.AsMemory(), WebSocketMessageType.Binary, true, ct);
        }
        finally { stop.Cancel(); }
    }
    var sender = Send();
    try
    {
        stop.CancelAfter(TimeSpan.FromSeconds(10));
        var buffer = new byte[128];
        int rate = 0; long epoch = Environment.TickCount64;
        while (!ct.IsCancellationRequested)
        {
            int size = 0;
            ValueWebSocketReceiveResult r;
            do
            {
                if (size >= buffer.Length) return;
                r = await socket.ReceiveAsync(buffer.AsMemory(size), ct);
                if (r.MessageType != WebSocketMessageType.Binary) return;
                size += r.Count;
            } while (!r.EndOfMessage);
            if (Environment.TickCount64 - epoch > 1000) { rate = 0; epoch = Environment.TickCount64; }
            if (++rate > 600 || size == 0) return;
            lock (gate)
            {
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
                        if (buffer[8] is < 2 or > 4 || rooms.Count >= 64 || !Admit(source,true)) return;
                        // Old clients can only enter eight digits. Keep their rooms separate.
                        do code = profile.Length==0 ? RandomNumberGenerator.GetInt32(10000000,100000000)
                                                   : RandomNumberGenerator.GetInt32(1000,10000); while (rooms.ContainsKey(code));
                        bool flexible = ctx.Request.Headers["X-Champions-Lobby"] == "flex4";
                        rooms.Add(code, new Party(flexible ? 4 : buffer[8], staging, simulation, gameplay, content));
                    }
                    else {
                        long now=Environment.TickCount64;
                        if(now-window>=60000){misses.Clear();window=now;}
                        if(misses.GetValueOrDefault(source)>=8 || misses.Count>=4096)return;
                    }
                    if (!rooms.TryGetValue(code, out var found) || found.Staging!=staging || found.Live || found.People.Count >= found.Capacity){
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
                    me.Text($"HELLO {code} {me.Seat} {room.Capacity} {me.Token} {udpPort}"+(me.HeroNames?" HERO15":""));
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
                        if(size==31 && buffer[0]==1 && me.Seat==0){
                            if((room.People.Count>=2 || room.Snapshot[0]!=3) && buffer[1]==room.People.Count &&
                               room.People.All(p=>room.Snapshot[1+7*p.Seat]!=0) &&
                               buffer.AsSpan(2,29).SequenceEqual(room.Snapshot)){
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
                    foreach (var p in room.People) p.Text("GO");
                }
                else
                {
                    if (size == 2 && buffer[0] == 255 && buffer[1] < room.Capacity && buffer[1] != me.Seat)
                    {
                        room.People[buffer[1]].Put([255, (byte)me.Seat]);
                        continue;
                    }
                    if (size != PacketLength.Value || buffer[0] != me.Seat || buffer[1] >= room.Capacity || buffer[1] == me.Seat) return;
                    room.People[buffer[1]].Put(buffer[..size]);
                }
            }
        }
    }
    catch (Exception ex) when (ex is WebSocketException or OperationCanceledException or IOException) { }
    finally
    {
        lock (gate)
        {
            if (room != null && rooms.TryGetValue(code, out var current) && current == room)
            {
                tokens.Remove(me.Token);
                if(!room.RemoveGuest(me)){
                    rooms.Remove(code);
                    foreach (var p in room.People) { tokens.Remove(p.Token); p.Stop.Cancel(); }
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
    // Under gate, before GO only. Live controller slots are immutable.
    public bool RemoveGuest(Player guest){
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
    public readonly byte[] Snapshot=new byte[29];
    public readonly byte[] Names=new byte[4*15];
    public void Publish(){
        Pending=0;
        var roster="ROSTER "+Convert.ToHexString(Snapshot);
        foreach(var p in People)p.Text(p.HeroNames?roster+Convert.ToHexString(Names):roster);
    }
    public int Capacity = capacity;
    public bool Live;
    public List<Player> People = new();
}
sealed class Player(CancellationTokenSource stop)
{
    public CancellationTokenSource Stop = stop;
    public bool HeroNames,Versioned;
    public string Name = "";
    public string Token = Convert.ToHexString(RandomNumberGenerator.GetBytes(24));
    public int Seat,Accepted;
    public IPEndPoint? Endpoint;
    public Channel<byte[]> Queue = Channel.CreateBounded<byte[]>(128);
    public void Put(byte[] data) { if (!Queue.Writer.TryWrite(data)) Stop.Cancel(); }
    public void Text(string data) => Put(Encoding.ASCII.GetBytes(data));
}
static class PacketLength { public const int Value = 2 + 12 + 16 + 4 + 8 * 8; }

