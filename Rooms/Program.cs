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
    string profile = ctx.Request.Headers["X-Champions-Profile"].ToString().Trim();
    if(profile.Length>10 || profile.Any(c=>!char.IsAsciiLetterOrDigit(c) && !" _-".Contains(c))){
        ctx.Response.StatusCode=400; return;
    }
    string source = ctx.Connection.RemoteIpAddress?.ToString() ?? "local";
    if(Environment.GetEnvironmentVariable("ROOM_TRUST_GATEWAY")=="1" &&
       IPAddress.TryParse(ctx.Request.Headers["X-Champions-IP"].ToString(),out var remote))
        source=remote.ToString();
    using var socket = await ctx.WebSockets.AcceptWebSocketAsync();
    using var stop = CancellationTokenSource.CreateLinkedTokenSource(stopping, ctx.RequestAborted);
    var me = new Player(stop){Name=profile};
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
                    // CR03: a zero room code creates a new room.
                    if (size != 9 || !buffer.AsSpan(0, 4).SequenceEqual("CR03"u8)) return;
                    code = BitConverter.ToInt32(buffer, 4);
                    if (code == 0)
                    {
                        if (buffer[8] is < 2 or > 4 || rooms.Count >= 64) return;
                        // Old clients can only enter eight digits. Keep their rooms separate.
                        do code = profile.Length==0 ? RandomNumberGenerator.GetInt32(10000000,100000000)
                                                   : RandomNumberGenerator.GetInt32(1000,10000); while (rooms.ContainsKey(code));
                        bool flexible = ctx.Request.Headers["X-Champions-Lobby"] == "flex4";
                        rooms.Add(code, new Party(flexible ? 4 : buffer[8]));
                    }
                    else {
                        long now=Environment.TickCount64;
                        if(now-window>=60000){misses.Clear();window=now;}
                        if(misses.GetValueOrDefault(source)>=8 || misses.Count>=4096)return;
                    }
                    if (!rooms.TryGetValue(code, out var found) || found.Live || found.People.Count >= found.Capacity){
                        misses[source]=misses.GetValueOrDefault(source)+1;
                        return;
                    }
                    room = found;
                    me.Seat = room.People.Count;
                    room.People.Add(me);
                    tokens.Add(me.Token, me);
                    stop.CancelAfter(TimeSpan.FromMinutes(10));
                    me.Text($"HELLO {code} {me.Seat} {room.Capacity} {me.Token} {udpPort}");
                    foreach (var p in room.People){
                        if(p.Name.Length>0)
                            foreach(var q in room.People)
                                if(q.Name.Length>0)p.Text($"NAME {q.Seat} {q.Name}");
                        p.Text($"COUNT {room.People.Count}");
                    }
                }
                else if (!room.Live)
                {
                    if (size != 1 || buffer[0] != 1 || me.Seat != 0 || room.People.Count < 2) return;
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
                rooms.Remove(code);
                foreach (var p in room.People) { tokens.Remove(p.Token); p.Stop.Cancel(); }
            }
        }
        stop.Cancel();
        try { await sender; } catch (Exception ex) when (ex is OperationCanceledException or WebSocketException) { }
    }
});
await app.RunAsync();
await discoveryTask;

sealed class Party(int capacity)
{
    public int Capacity = capacity;
    public bool Live;
    public List<Player> People = new();
}
sealed class Player(CancellationTokenSource stop)
{
    public CancellationTokenSource Stop = stop;
    public string Name = "";
    public string Token = Convert.ToHexString(RandomNumberGenerator.GetBytes(24));
    public int Seat;
    public IPEndPoint? Endpoint;
    public Channel<byte[]> Queue = Channel.CreateBounded<byte[]>(128);
    public void Put(byte[] data) { if (!Queue.Writer.TryWrite(data)) Stop.Cancel(); }
    public void Text(string data) => Put(Encoding.ASCII.GetBytes(data));
}
static class PacketLength { public const int Value = 2 + 12 + 16 + 4 + 8 * 8; }

