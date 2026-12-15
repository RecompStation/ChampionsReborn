using System.Net;
using System.Net.Sockets;
using System.Net.WebSockets;
using System.Security.Cryptography;
using System.Text;
using System.IO.Pipes;

sealed class OnlineRoom : IDisposable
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
    readonly bool relayOnly;
    UdpClient? udp;
    volatile int code, seat, players, joined;
    volatile bool live;
    int tick;
    public int Direct => links.Count(p => p?.Direct == true);
    public int Seat => seat;
    public int Joined => joined;
    public bool Live => live;
    public int Code => code;
    public bool Failed => stop.IsCancellationRequested;
    public OnlineRoom(bool forceRelay = false) { relayOnly = forceRelay; }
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
    public async Task Run(Uri uri, int room, int capacity)
    {
        try
        {
            if (uri.Scheme != "wss" && !(uri.IsLoopback && uri.Scheme == "ws")) throw new InvalidDataException();
            stop.CancelAfter(10000);
            ws.Options.KeepAliveInterval = TimeSpan.FromSeconds(10);
            ws.Options.KeepAliveTimeout = TimeSpan.FromSeconds(15);
            // Older servers require every seat to be filled. They ignore the
            // extension and see a two-seat request, so a pair can still start.
            bool flexible = room == 0 && capacity == 4;
            if (flexible) ws.Options.SetRequestHeader("X-Champions-Lobby", "flex4");
            await ws.ConnectAsync(uri, stop.Token);
            byte[] hello = "CR03....."u8.ToArray();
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
                    case "HELLO":
                        seat = int.Parse(fields[2]); players = int.Parse(fields[3]);
                        if (players is < 2 or > 4 || seat < 0 || seat >= players) throw new InvalidDataException();
                        code = int.Parse(fields[1]);
                        if (!relayOnly) _ = Discover(uri.Host, int.Parse(fields[5]), Convert.FromHexString(fields[4]));
                        break;
                    case "COUNT": joined = int.Parse(fields[1]); break;
                    case "LINK":
                        IPEndPoint.TryParse(fields[2], out var endpoint);
                        links[int.Parse(fields[1])] = new Link(Convert.FromHexString(fields[3]), endpoint);
                        break;
                    case "GO":
                        if (joined < 2 || joined > players || seat >= joined) throw new InvalidDataException();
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
            if(index == HostEvent && from == null && sender == 0 && seat != 0)
            {
                if(!hostEvents || BitConverter.ToInt32(payload[4..]) != generation) return;
                int number=BitConverter.ToInt32(payload[8..]);
                if(number <= receivedEvent) return;
                if(number != receivedEvent+1 || pendingEvents.Count >= 64)
                    throw new IOException("Host gameplay event stream interrupted");
                receivedEvent=number;
                pendingEvents.Enqueue((BitConverter.ToInt32(payload[12..]),payload[16..].ToArray()));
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
                    Monitor.PulseAll(gate);
                }
                return;
            }
            if (index is >= Resume and <= Travel && from == null)
            {
                ReceiveTravel(index, sender, payload);
                return;
            }
            if (index < inputBase || index < tick - Delay || index > tick + History) return;
            for (int j = 0; j < History && index - j >= Math.Max(inputBase, tick - Delay); j++)
                frames[sender][(index - j) % 32] ??= payload.Slice(4 + 8 * j, 8).ToArray();
            Monitor.PulseAll(gate);
        }
    }
    // Host-owned party state. Each reliable snapshot describes a
    // complete roster, independent of input history and local save contents.
    // One fixed-size character, never a save slot or a card. Use the ordered,
    // authenticated relay even when the gameplay link is direct.
    internal const int CharacterBytes = 0x4c30;
    const int ImportReady = -12, ImportData = -13, ImportDone = -14, Chunk = Payload - 16;
    readonly int[] importOwners = [-1,-1,-1,-1];
    readonly byte[]?[] importHashes = new byte[4][];
    int importId = 1, importing = -1, received;
    byte[]? incoming;

    void ReceiveImport(int kind, int sender, ReadOnlySpan<byte> packet)
    {
        if (sender == seat || BitConverter.ToInt32(packet[4..]) != importId ||
            BitConverter.ToInt32(packet[8..]) != generation) return;
        int field = BitConverter.ToInt32(packet[12..]);
        if (kind == ImportReady && field >= 0 && field < players)
            importOwners[sender] = field;
        if (kind == ImportData && incoming != null && sender == importing &&
            field == received && received < CharacterBytes)
        {
            int length = Math.Min(Chunk, CharacterBytes - received);
            packet.Slice(16, length).CopyTo(incoming.AsSpan(received));
            received += length;
        }
        if (kind == ImportDone && field == importing && importing >= 0)
            importHashes[sender] = packet.Slice(16, 32).ToArray();
    }

    internal async Task<byte[]> Import(int owner, byte[] local)
    {
        if (!live || owner < 0 || owner >= players || local.Length != CharacterBytes)
            throw new IOException("Invalid character import");
        long deadline = Environment.TickCount64 + 20000;
        async Task Until(Func<bool> ready)
        {
            for (;;)
            {
                lock (gate) if (ready()) return;
                if (Environment.TickCount64 >= deadline) throw new IOException("Character import timed out");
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
        var result = seat == owner ? local : new byte[CharacterBytes];
        lock (gate)
        {
            importing = owner;
            importOwners[seat] = owner;
            incoming = seat == owner ? null : result;
        }
        await Broadcast(ImportReady, owner, ReadOnlyMemory<byte>.Empty);
        await Until(() => importOwners.Take(players).All(x => x >= 0));
        lock (gate)
            if (importOwners.Take(players).Any(x => x != owner))
                throw new IOException("Character owner mismatch");
        if (seat == owner)
        {
            for (int offset=0; offset<CharacterBytes; offset+=Chunk)
            {
                await Broadcast(ImportData, offset, local.AsMemory(offset, Math.Min(Chunk, CharacterBytes-offset)));
                // Leave headroom under the room service's 600 packets/second.
                if (offset / Chunk % 10 == 9) await Task.Delay(28 * (players-1), stop.Token);
            }
        }
        else await Until(() => received == CharacterBytes);
        var digest = SHA256.HashData(result);
        lock (gate) importHashes[seat] = digest;
        await Broadcast(ImportDone, owner, digest);
        await Until(() => importHashes.Take(players).All(x => x != null));
        lock (gate)
        {
            if (importHashes.Take(players).Any(x => !digest.SequenceEqual(x!)))
                throw new IOException("Character digest mismatch");
            Array.Fill(importOwners, -1);
            Array.Clear(importHashes);
            incoming = null;
            importing = -1;
            received = 0;
            importId++;
        }
        return result;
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
    bool wantsHostEvents, hostEvents;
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
    internal async Task<byte[]> HostCommand(byte mode,byte[] local)
    {
        var result=new byte[55];
        if(!hostEvents) return result;
        if(mode==2 && seat!=0) {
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
        await Sample(command[8..16], reply);
        if (liveCommitted && tick == 1 && reply.AsSpan(0,8).SequenceEqual(Neutral))
            reply[0] = hostEvents ? (byte)0xd7 : extended ? (byte)0xd6 : gameplay ? (byte)0xd5 : (byte)0xd4;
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
                if (!ack.AsSpan().SequenceEqual(packet.AsSpan(4)))
                    throw new IOException("Party acknowledgement mismatch");
            }
            if (unanimous) packet[40] = 3;
            if (unanimous && allGameplay) packet[41]=3;
            if (unanimous && allGameplay && allExtended) packet[42]=3;
            if(packet[42]==3 && allHosts) packet[43]=3;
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
            if (vote) packet[40] = 2;
            await Emit(PartyAck, 0);
            var commit = WaitParty(PartyCommit, 0, deadline);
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
                    if (Failed || Environment.TickCount64 >= until) throw new IOException("Area transition timed out");
                    if (travel.TryGetValue((kind, i), out var m) && m.id == generation)
                    {
                        travel.Remove((kind, i));
                        if (m.area != area || (kind == Travel ? Math.Abs((long)m.start - tick - Gap) > CatchUp + Delay : m.start != start))
                            throw new IOException("Area transition mismatch");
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
        lock (gate) { generation++; events.Clear(); pendingEvents.Clear(); sentEvent=receivedEvent=0; checks.Clear(); checkedTick=0; checkResult=0; }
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
            Array.Clear(history);
            foreach (var ring in frames) Array.Clear(ring);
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

    public async Task Sample(byte[] input, byte[] result)
    {
        if (!live || Failed) throw new IOException();
        if (authority && party == null) await Task.Run(() => CommitParty(0));
        if (authority && Revision != generation) throw new IOException("Party not committed");
        int Slot(int sender) => party?.Slots[sender] ?? sender;
        Array.Copy(history, 4, history, 12, Payload - 12);
        BitConverter.TryWriteBytes(history, tick);
        input.CopyTo(history, 4); latest = history.ToArray();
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
        if (required < inputBase)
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
                                throw new IOException("Local game did not reach the area loader");
                            Neutral.CopyTo(result, Slot(i) * 8);
                            break;
                        }
                        if (frames[i][required % 32] is byte[] sample)
                        {
                            sample.CopyTo(result, Slot(i) * 8);

                            break;
                        }
                        if (Failed || Environment.TickCount64 > until) throw new IOException();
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
        }
    }
    public void Status(byte[] reply)
    {
        // Only local processes get this per-link rendezvous tag. Never send
        // state files or paths over the network or accept them from peers.
        if(live && Environment.GetEnvironmentVariable("RTA_NO_LOCAL_CHECKPOINT")!="1")
        for(int i=1;i<players;i++){
            if(seat!=0 && seat!=i)continue;
            if(links[seat==0?i:0] is Link link)
                HMACSHA256.HashData(link.Key,"champions-local-v1"u8).AsSpan(0,7).CopyTo(reply.AsSpan(9+7*(i-1)));
        }
        reply[0] = (byte)(Failed ? 4 : live ? 3 : code != 0 ? 2 : 1);
        reply[1] = (byte)players; reply[2] = (byte)seat; reply[3] = (byte)joined;
        BitConverter.TryWriteBytes(reply.AsSpan(4), code); reply[8] = (byte)Direct;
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
    readonly NamedPipeServerStream pipe;
    readonly string service;
    public GameLink(System.Diagnostics.ProcessStartInfo start, string home)
    {
        var path = Path.Combine(home, "rooms.url.txt");
        service = Environment.GetEnvironmentVariable("RTA_ROOM_URL") ?? (File.Exists(path) ? File.ReadAllText(path).Trim() : "");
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
#endif
    async Task Serve()
    {
        OnlineRoom? room = null;
        try
        {
            await pipe.WaitForConnectionAsync();
            byte[] command = new byte[16], reply = new byte[33];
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
                            room = new OnlineRoom(Environment.GetEnvironmentVariable("RTA_RELAY_ONLY") == "1");
                            _ = room.Run(new Uri(service), BitConverter.ToInt32(command, 4), command[1]);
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
                        case 10:
                            var hashes=new byte[16];
                            await pipe.ReadExactlyAsync(hashes);
                            reply[0]=await room!.CheckCharacters(hashes);
                            await pipe.WriteAsync(reply);
                            continue;
                        case 9:
                            var record = new byte[55];
                            await pipe.ReadExactlyAsync(record);
                            var decision = command[1]==0 ? await room!.Gameplay(record) : await room!.HostCommand(command[1],record);
                            await pipe.WriteAsync(reply);
                            await pipe.WriteAsync(decision);
                            continue;
                        case 8:
                            var character = new byte[OnlineRoom.CharacterBytes];
                            await pipe.ReadExactlyAsync(character);
                            var selected = await room!.Import(command[1], character);
                            await pipe.WriteAsync(reply);
                            await pipe.WriteAsync(selected);
                            continue;
                        case 6: await room!.BeginArea(BitConverter.ToUInt32(command, 4)); break;
                        case 7: await room!.FinishArea(BitConverter.ToUInt32(command, 4)); break;
                        case 5: room?.Dispose(); room = null; break;
                        default: return;
                    }
                    if (command[0] is not (4 or 6 or 7))
                    {
                        room?.Status(reply);
                        CurrentCode = room?.Code ?? 0;
                    }
                }
                catch(Exception ex)
                {
                    Console.Error.WriteLine($"[room] operation {command[0]} failed ({ex.Message})");
                    room?.Dispose();
                    Array.Fill(reply, (byte)255);
                }
                await pipe.WriteAsync(reply);
            }
        }
        catch (Exception ex) when (ex is IOException or ObjectDisposedException or OperationCanceledException) { }
        finally { room?.Dispose(); }
    }
    public void Dispose() => pipe.Dispose();
}

