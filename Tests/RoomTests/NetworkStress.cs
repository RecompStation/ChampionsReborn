// Exercise the shipping room service over loopback. No game data or saves.
static class NetworkStress
{
    static async Task Until(Func<bool> ready,string phase)
    {
        long deadline=Environment.TickCount64+8000;
        while(!ready()){
            if(Environment.TickCount64>deadline)throw new TimeoutException(phase);
            await Task.Delay(10);
        }
    }

    // Direct UDP is only negotiated by the older controller path. Native
    // parties use reliable WebSockets, where loss surfaces as delayed data.
    static async Task UdpLoss(Uri url)
    {
        using var a=new OnlineRoom();
        using var b=new OnlineRoom();
        _=a.Run(url,0,4);
        await Until(()=>a.Code!=0,"UDP host");
        _=b.Run(url,a.Code,4);
        await Until(()=>a.Joined==2 && b.Joined==2,"UDP join");
        await Task.Delay(350);
        await a.Start();
        await Until(()=>a.Direct==1 && b.Direct==1,"Direct UDP route unavailable");
        var pair=new[]{a,b};
        for(int tick=0;tick<25;tick++){
            if(tick==8)a.LoseUdp();
            await Task.WhenAll(pair.Select(p=>Task.Run(async ()=>{
                var output=new byte[32];
                await p.Sample(BitConverter.GetBytes(1000L*p.Seat+tick),output);
                for(int j=0;j<2 && tick>=3;j++)
                    if(BitConverter.ToInt64(output,j*8)!=1000L*j+tick-3)
                        throw new Exception($"Changed input after UDP loss at {tick}");
            }))).WaitAsync(TimeSpan.FromSeconds(5));
        }
        if(a.Direct!=0 || b.Direct!=0 || a.TestRetries==0)throw new Exception("Missing relay failover");
        Console.WriteLine("Direct UDP pair passed inbound blackhole and relay failover");
    }

    public static async Task Run(Uri url,string[] args)
    {
        if(!url.IsLoopback || args.Contains("--service"))throw new ArgumentException("Local relay only");
        int count=int.Parse(args.SingleOrDefault(s=>s.StartsWith("--native-count="))?.Split('=')[1]??"8");
        bool adjustable=args.Contains("--adjustable");
        if(count<(adjustable?1:2) || count>8)throw new ArgumentException("Invalid client count");
        bool con=args.Contains("--native-con"),mixed=args.Contains("--mixed"),eu=args.Contains("--eu");
        bool expanded=count>4;
        int version=adjustable?OnlineRoom.FlexiblePartyVersion:expanded?OnlineRoom.PartyVersionBase+count:OnlineRoom.GameplayVersion;
        int capacity=Math.Max(4,count);
        int offered=adjustable?8:Math.Max(con?5:4,count);
        long initial=Interlocked.Read(ref OnlineRoom.TestWireBytes);
        await UdpLoss(url);
        var peers=new OnlineRoom[count];
        bool supportParking=true;
        async Task Join(int i){
            var peer=peers[i]=new OnlineRoom(true,false,offered>4,supportParking || i!=count-1,supportParking || i!=count-1);
            _=peer.Run(url,i==0?0:peers[0].Code,offered,$"Player{i+1}",true,eu^(mixed && i%2!=0),true,version,initialLimit:i==0?8:5);
            await Until(()=>peer.Failed || peer.Joined==i+1,$"Admission P{i+1}");
            if(peer.Failed || peer.Seat!=i)throw new Exception($"Failed to join P{i+1}");
        }
        async Task Open(bool replace){
            for(int i=0;i<count;i++)await Join(i);
            await Until(()=>peers.All(p=>p.Joined==count),"Membership");
            if(adjustable){
                await Until(()=>peers.All(p=>p.LobbyLimit==8),"Initial limit");
                async Task Resize(int limit){
                    var command=new byte[16];
                    command[3]=(byte)limit;
                    await peers[0].Stage(command,new byte[59]);
                    await Until(()=>peers.All(p=>p.LobbyLimit==limit),"Limit propagation");
                }
                if(count<8){
                    await Resize(Math.Max(count,2));
                    if(count>=2){
                        using var blocked=new OnlineRoom(true,false,true,true,true);
                        _=blocked.Run(url,peers[0].Code,8,"Full",true,false,true,version);
                        await Until(()=>blocked.Failed,"Full lobby admitted a guest");
                    }
                    await Resize(8);
                }
            }
            if(replace && count>1){
                peers[^1].Dispose();
                await Until(()=>peers.Take(count-1).All(p=>p.Joined==count-1),"Lobby exit");
                await Join(count-1);
                await Until(()=>peers.All(p=>p.Joined==count),"Lobby reconnect");
            }
            long end=Environment.TickCount64+8000;
            while(peers.Any(p=>!p.Live)){
                if(Environment.TickCount64>end)throw new TimeoutException("Staging");
                foreach(var p in peers){
                    byte[] cmd=new byte[16];
                    cmd[1]=(byte)(p.Seat==0?1:0);
                    cmd[9]=1; cmd[10]=(byte)(10+p.Seat); cmd[13]=2;
                    cmd[15]=con?OnlineRoom.NativeConProtocol:(byte)0;
                    await p.Stage(cmd,new byte[3+7*offered],new byte[15],new byte[15*offered]);
                }
                await Task.Delay(20);
            }
            await Task.WhenAll(peers.Select(p=>Task.Run(async ()=>{
                var offer=new byte[16];
                offer.AsSpan(2,5).Fill(1);
                offer[7]=12;
                var response=new byte[8*capacity];
                await p.FirstLiveSample(offer,response);
                if(response[0]!=0xe4 || p.PartySlot!=p.Seat)throw new Exception("Simulation mismatch");
                if(p.HostAuthority!=(supportParking && count>1) || response[1]!=(supportParking && count>1?0xa3:0))
                    throw new Exception("Inconsistent host authority negotiation");
            }))).WaitAsync(TimeSpan.FromSeconds(10));
        }
        byte[] Frame(int seat,int tick){
            var input=new byte[peers[0].FrameSize];
            BitConverter.TryWriteBytes(input,0xbd3f);
            BitConverter.TryWriteBytes(input.AsSpan(4),tick);
            input[8]=(byte)((((1<<Math.Min(count,4))-1)<<4)|seat);
            input[9]=input[10]=1;
            input[11]=255;
            input.AsSpan(24,4).Fill(255);
            input[49]=128;
            new Random(tick*8+seat).NextBytes(input.AsSpan(50));
            return input;
        }
        async Task Play(int first,int last,int participants,bool lag=false){
            // Each peer runs independently so the other clients exhaust the
            // three-frame queue while the last sender is stalled.
            await Task.WhenAll(peers.Take(participants).Select(p=>Task.Run(async ()=>{
                for(int tick=first;tick<=last;tick++){
                    if(lag && ((tick==7 && p.Seat==count-1) || (tick==22 && p.Seat==0)))
                        p.TestDropWebSocket();
                    if(lag && p.Seat==count-1)
                        await Task.Delay(tick==10?650:(tick*13)%29);
                    var output=new byte[capacity*p.FrameSize];
                    await p.Sample(Frame(p.Seat,tick),output);
                    if(p.HostAuthority){
                        // Include an incompressible maximum-size keyframe, a
                        // sparse update, and variable length state changes.
                        byte[] world=new byte[tick==8?OnlineRoom.AuthorityLimit:tick==12?4096:tick+30];
                        if(tick!=12)new Random(tick).NextBytes(world);
                        byte[] local=p.Seat==0?world:[(byte)p.Seat];
                        if(lag && p.Seat==count-1 && tick==9){
                            local=new byte[12];
                            BitConverter.TryWriteBytes(local,OnlineRoom.RequestMagic);
                            BitConverter.TryWriteBytes(local.AsSpan(4),7);
                            BitConverter.TryWriteBytes(local.AsSpan(8),1<<(count*3-1));
                        }
                        var received=await p.ExchangeAuthority(0,(uint)tick,local);
                        if(!received.AsSpan().SequenceEqual(world))throw new Exception($"P{p.Seat+1} wrong host state on tick {tick}");
                    }
                    for(int i=0;i<participants && tick>3;i++)
                        if(!output.AsSpan(i*p.FrameSize,p.FrameSize).SequenceEqual(Frame(i,tick-3)))
                            throw new Exception($"P{p.Seat+1} received wrong P{i+1} input at {tick}");
                    if(participants<count && tick>=first+3 && output[participants*p.FrameSize+35]!=1)
                        throw new Exception("Missing disconnect marker");
                    await Task.Delay(17);
                }
            }))).WaitAsync(TimeSpan.FromSeconds(40));
        }
        try{
            await Open(true);
            peers[^1].TestSkipSerial=16;
            if(adjustable && count==1){Console.WriteLine("Solo start passed");return;}
            await Play(1,32,count,true);
            var refresh=peers[0].TakeRefresh(0);
            if(refresh.Reasons!=15 || refresh.Bags!=(1u<<(count*3-1)) ||
               peers[0].TakeRefresh(0)!=default || peers[^1].TestStateReplays==0)
                throw new Exception("Missing or repeated host refresh or incomplete replay");
            Console.WriteLine("Dropped record recovered in order, guest refresh requested once across reconnects");
            if(peers[0].TestReconnections!=1 || peers[^1].TestReconnections!=1 ||
               peers.Any(p=>p.Failed || p.Seat!=p.PartySlot))throw new Exception("Live reconnect lost seat ownership");
            Console.WriteLine("Host and guest resumed, all state frames and controller batches agreed");
            if(peers.Any(p=>p.TestRetries!=0))throw new Exception("Unnecessary UDP retry during relay stall");
            foreach(var (sender,target) in new[]{(0,0),(0,count),(count-1,1)}){
                try{
                    await peers[sender].IsolateGuest(target);
                    throw new Exception("Invalid isolation accepted");
                }catch(InvalidDataException){}
            }
            await peers[0].IsolateGuest(count-1);
            await Play(33,40,count-1);
            await Until(()=>peers[^1].Failed,"Desynchronized peer remained connected");
            Console.WriteLine("Only the host can isolate a desynchronized guest, committed inputs drained");
            if(!expanded)
                foreach(var p in peers.Take(count-1))await p.RetireGuests((byte)(1<<(count-1)));
            await Play(41,48,count-1);
            // The gameplay tick restarts after travel. The authority serial
            // must continue across the generation boundary, even after loss.
            const uint destination=0xc4baac02;
            await Task.WhenAll(peers.Take(count-1).Select(p=>Task.Run(async ()=>{
                await p.BeginArea(destination);
                await p.FinishArea(destination);
                var state=await p.ExchangeAuthority(destination,49,[(byte)p.Seat,42]);
                if(state.Length!=2 || state[0]!=0 || state[1]!=42 || p.Revision!=1)
                    throw new Exception("Travel discarded host state");
                try{
                    await p.ExchangeAuthority(destination,49,[1]);
                    throw new Exception("Duplicate state accepted");
                }catch(InvalidDataException){}
            }))).WaitAsync(TimeSpan.FromSeconds(12));
            Console.WriteLine("Guest loss preserved surviving controller slots");
            foreach(var p in peers)p.Dispose();
            await Open(false);
            await Play(1,8,count);
            // Freeze the last client without closing its socket. Wait for
            // input 9 after draining the delay queue, then test host loss.
            int isolation=args.Contains("--network-full-timeout")?23000:1200;
            peers[0].TestIsolationMs=isolation;
            await Play(9,16,count-1);
            await Until(()=>peers[^1].Failed,"Silent guest was not disconnected");
            if(peers.Take(count-1).Any(p=>p.Failed || p.TestRetries!=0))throw new Exception("Unexpected peer loss during guest isolation");
            peers[0].Dispose();
            await Until(()=>peers.All(p=>p.Failed),"Host loss left clients running");
            foreach(var p in peers)p.Dispose();
            // A legacy expanded peer cannot park a slot. Never substitute
            // input on one client when the relay did not agree to recovery.
            supportParking=false;
            await Open(false);
            await Play(1,8,count);
            await Play(9,11,count-1);
            int timeout=args.Contains("--network-full-timeout")?30000:700;
            if(!expanded)peers[0].TestIsolationMs=timeout+5000;
            peers[0].TestInputTimeoutMs=timeout;
            try{
                await peers[0].Sample(Frame(0,12),new byte[capacity*peers[0].FrameSize]);
                throw new Exception("Missing controller input advanced the simulation");
            }catch(RoomFailure ex) when(ex.Status==2 && ex.Message.Contains($"P{count} input 9,")){}
            if(peers[0].TestRetries!=0)throw new Exception("Unnecessary UDP retry during relay timeout");
            peers[0].Dispose();
            await Until(()=>peers.All(p=>p.Failed),"Host loss left clients running");
            Console.WriteLine($"{count} {(con?"CON":"RTA")} {(eu?"EU":"US")}{(mixed?" mixed":"")} clients passed staging, lobby rejoin, jitter, {isolation}ms isolation, new room, {timeout}ms timeout and host loss. {Interlocked.Read(ref OnlineRoom.TestWireBytes)-initial} transport bytes");
        }finally{foreach(var p in peers)p?.Dispose();}
    }
}
