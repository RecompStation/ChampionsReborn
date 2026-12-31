using System.Text;

sealed partial class OnlineRoom
{
    internal static void CheckFiveReplicas()
    {
        using var room=new OnlineRoom(true,false,true){players=5};
        using var eight=new OnlineRoom(true,false,true){players=8,nativeParty=true};
        for(int mask=0;mask<=255;mask++){
            for(int peer=0;peer<8;peer++){
                var hashes=new byte[32];
                if(peer==7)for(int seat=0;seat<8;seat++)
                    if((mask&(1<<seat))!=0)hashes[4*seat+3]=1;
                eight.RegisterCheck(mask+1,peer,hashes);
            }
            if(eight.TestCheckResult!=(1|(mask<<1)))throw new Exception($"Lost hero mismatch {mask}");
        }
        for(int frame=1;frame<=3;frame++){
            for(int peer=0;peer<5;peer++){
                var data=new byte[20];
                data[12]=(byte)(peer==4?0:1);
                data[16]=2;
                if(frame==2 && peer==3)data[12]=9;
                if(frame==3 && peer==4)data[16]=9;
                room.RegisterCheck(frame,peer,data);
            }
            int expected=frame==1?0:frame==2?8:16;
            if((room.TestCheckResult>>1)!=expected)throw new Exception($"Wrong character mask at {frame}");
        }
    }
}

// Uses the shipping service, normal RTA character staging and disc protocol.
// The separate console arena's test-only header is deliberately absent.
static class FiveLobby
{
    public static async Task Run(Uri url,bool guestExit=false,bool nativeParty=false)
    {
        static async Task Until(Func<bool> ready){
            using var timer=new CancellationTokenSource(TimeSpan.FromSeconds(8));
            while(!ready())await Task.Delay(10,timer.Token);
        }
        async Task<OnlineRoom> Connect(int code,int expected,bool modern=true){
            var client=new OnlineRoom(true,false,modern);
            _=client.Run(url,code,modern?5:4,$"Player{expected}",true,false,true);
            await Until(()=>client.Failed || client.Joined==expected);
            if(client.Failed || client.Seat!=expected-1)throw new Exception($"Admission failed on P{expected}");
            return client;
        }
        async Task Reject(int code,bool modern=true,int gameplay=OnlineRoom.GameplayVersion){
            using var extra=new OnlineRoom(true,false,modern);
            await extra.Run(url,code,modern?5:4,"Extra",true,false,true,gameplay).WaitAsync(TimeSpan.FromSeconds(5));
            if(extra.Code!=0)throw new Exception("Incompatible client joined");
        }
        byte[] Command(int index,int mode=0){
            var command=new byte[16];
            command[8]=(byte)mode;
            command[9]=(byte)(1+index%7);
            command[10]=(byte)(10+index);
            command[11]=(byte)index;
            command[13]=2;
            command[14]=(byte)index;
            return command;
        }
        async Task Start(OnlineRoom[] peers,byte campaign=0){
            var commands=peers.Select((_,i)=>Command(i)).ToArray();
            foreach(var command in commands)command[15]=campaign;
            var names=new byte[15*Math.Max(5,peers.Length)];
            for(int i=0;i<peers.Length;i++)Encoding.ASCII.GetBytes("Hero"+i).CopyTo(names,15*i);
            using var timer=new CancellationTokenSource(TimeSpan.FromSeconds(10));
            while(peers.Any(p=>!p.Live)){
                bool ready=true;
                for(int i=0;i<peers.Length;i++){
                    byte[] reply=new byte[3+7*Math.Max(5,peers.Length)],seen=new byte[names.Length];
                    await peers[i].Stage(commands[i],reply,names[(15*i)..(15*i+15)],seen);
                    ready &= peers[i].Joined==peers.Length && names.SequenceEqual(seen);
                    for(int j=0;j<peers.Length;j++)
                        ready &= reply.AsSpan(2+7*j,7).SequenceEqual(commands[j].AsSpan(9,7));
                }
                if(ready)commands[0][1]=1;
                await Task.Delay(10,timer.Token);
            }
            if(peers.Length==8){
                var world=new byte[OnlineRoom.WorldBytes];
                new Random(8300).NextBytes(world);
                await Task.WhenAll(peers.Select(async p=>{
                    var result=await p.Campaign(p.Seat==0?world:new byte[world.Length]);
                    if(!result.SequenceEqual(world))throw new Exception("World changed during expanded transfer");
                }));
                Console.WriteLine("Eight clients received the same incompressible campaign");
            }
            await Task.WhenAll(peers.Select(async p=>{
                var offer=new byte[16];
                offer.AsSpan(2,5).Fill(1);
                offer[7]=12;
                var response=new byte[Math.Max(5,peers.Length)*8];
                await p.FirstLiveSample(offer,response);
                if(response[0]!=0xe4 || p.PartySlot!=p.Seat || p.FrameSize!=(peers.Length>=5?370:178))
                    throw new Exception("Original simulation vote failed");
            }));
        }
        async Task Exchange(OnlineRoom[] clients){
            static byte[] Frame(int seat,int at){
                var f=new byte[370];
                BitConverter.TryWriteBytes(f,0xbd3f);
                BitConverter.TryWriteBytes(f.AsSpan(4),at);
                f[8]=(byte)(0xf0|seat);
                f[9]=f[10]=1;f[11]=255;
                f.AsSpan(24,4).Fill(255);
                f[49]=128;
                new Random(at*8+seat).NextBytes(f.AsSpan(50));
                return f;
            }
            async Task Play(){
                int frames=clients.Length==8 && clients[0].Revision==0?299:24;
                for(int i=1;i<=frames;i++){
                    await Task.WhenAll(clients.Select(p=>Task.Run(async ()=>{
                        var result=new byte[370*clients.Length];
                        await p.Sample(Frame(p.Seat,i),result);
                        for(int j=0;j<clients.Length;j++)
                            if(!result.AsSpan(j*370,370).SequenceEqual(i<=3?new byte[370]:Frame(j,i-3)))
                                throw new Exception($"Wrong P{j+1} frame {i} on P{p.Seat+1}");
                    })));
                    await Task.Delay(clients.Length==8?17:10);
                }
                if(frames==299){
                    await Task.WhenAll(clients.Select(p=>p.CheckCharacters(new byte[32])));
                    await Until(()=>clients.All(p=>p.TestCheckResult==1));
                }
            }
            await Play();
            await Task.WhenAll(clients.Select(p=>Task.Run(()=>p.BeginArea(42))));
            await Task.WhenAll(clients.Select(p=>Task.Run(()=>p.FinishArea(42))));
            await Play();
            if(clients.Any(p=>p.PartySlot!=p.Seat || p.Revision!=1 || p.SessionId!=clients[0].SessionId))
                throw new Exception("Party assignment changed");
            Console.WriteLine($"{clients.Length} clients exchanged full frames and retained all seats through travel");
        }
        if(nativeParty){
            OnlineRoom.CheckFiveReplicas();
            foreach(int version in new[]{OnlineRoom.NativeFiveVersion}.Concat(Enumerable.Range(OnlineRoom.PartyVersionBase+5,4))){
                bool legacy=version==OnlineRoom.NativeFiveVersion;
                int count=legacy?5:version-OnlineRoom.PartyVersionBase;
                var group=new OnlineRoom[count];
                try{
                    for(int i=0;i<count;i++){
                        var peer=group[i]=new OnlineRoom(true,false,true);
                        _=peer.Run(url,i==0?0:group[0].Code,count,$"Player{i+1}",true,!legacy && i%2!=0,true,version);
                        await Until(()=>peer.Failed || peer.Joined==i+1);
                        if(peer.Failed || peer.Seat!=i)throw new Exception($"Admission failed on P{i+1} of {count}");
                        // Keep deliberate mismatches below the service's per-IP
                        // miss limit while exercising both five-seat directions.
                        if(i==0 && count==5){
                            await Reject(peer.Code);
                            await Reject(peer.Code,true,legacy?OnlineRoom.PartyVersionBase+5:OnlineRoom.NativeFiveVersion);
                        }
                    }
                    if(count==8){
                        await Reject(group[0].Code);
                        await Until(()=>group.All(p=>p.Joined==8));
                        group[3].Dispose();
                        await Until(()=>group[7].Seat==6 && group[0].Joined==7);
                        for(int poll=0;poll<8;poll++){
                            var status=new byte[33];
                            group[0].Status(status);
                            if(status[9]>7)throw new Exception("Departed seat remained in roster");
                        }
                        Array.Copy(group,4,group,3,4);
                        var replacement=group[7]=new OnlineRoom(true,false,true);
                        _=replacement.Run(url,group[0].Code,8,"NewHero",true,true,true,version);
                        await Until(()=>group.All(p=>p.Joined==8));
                        if(group.Where((p,i)=>p.Seat!=i).Any())throw new Exception("Wrong slot after replacement");
                        Console.WriteLine("P4 left before play, remaining seats moved down and a new P8 joined");
                    }
                    await Start(group,count%2==0?OnlineRoom.NativeConProtocol:(byte)0);
                    for(int owner=0;owner<count;owner++){
                        var data=new byte[OnlineRoom.CharacterBytes];
                        new Random(owner).NextBytes(data);
                        await Task.WhenAll(group.Select(async peer=>{
                            var got=await peer.Import(owner,peer.Seat==owner?data:new byte[data.Length]);
                            if(!got.SequenceEqual(data))throw new Exception($"Wrong character for P{owner+1}");
                        }));
                    }
                    await Exchange(group);
                    try{
                        await group[0].RetireGuests((byte)(1<<(count-1)));
                        throw new Exception("A logical seat retired as a physical controller");
                    }catch(IOException){}
                    group[^1].Dispose();
                    await Until(()=>group.All(p=>p.Failed));
                    Console.WriteLine($"Version {version} closed for every peer after P{count} left");
                }finally{foreach(var peer in group)peer?.Dispose();}
            }
            return;
        }
        if(guestExit){
            foreach(var (count,leaving,crash) in new[]{(3,2,false),(3,1,false),(3,1,true),(3,2,true),(4,2,true),(2,1,true)}){
                using var leader=await Connect(0,1,false);
                using var second=await Connect(leader.Code,2,false);
                using var thirdPeer=count>=3?await Connect(leader.Code,3,false):null;
                using var fourth=count==4?await Connect(leader.Code,4,false):null;
                var group=new[]{leader,second,thirdPeer,fourth}.OfType<OnlineRoom>().ToArray();
                await Start(group);
                var remaining=group.Where(p=>p.Seat!=leaving).ToArray();
                int mask=((1<<count)-1)<<4;
                var session=leader.SessionId;
                async Task Play(OnlineRoom[] active,int first=1){
                    bool lost=false;
                    for(int tick=first;tick<first+16;tick++){
                        bool[] missing=new bool[count];
                        await Task.WhenAll(active.Select(p=>Task.Run(async ()=>{
                            var input=new byte[p.FrameSize];
                            var output=new byte[p.FrameSize*4];
                            BitConverter.TryWriteBytes(input,0xbd3f);
                            BitConverter.TryWriteBytes(input.AsSpan(4),tick);
                            input[8]=(byte)(mask|p.Seat);
                            input[9]=input[10]=1;input[11]=255;
                            input.AsSpan(24,4).Fill(255);
                            await p.Sample(input,output);
                            if(tick<=3)return;
                            foreach(var other in active){
                                int at=p.FrameSize*other.Seat;
                                if(output[at+8]!=(mask|other.Seat) || BitConverter.ToInt32(output,at+4)!=tick-3)
                                    throw new Exception("Surviving input moved to another slot");
                            }
                            if(active.Length<count){
                                int offset=leaving*p.FrameSize;
                                missing[p.Seat]=output[offset+35]==1;
                                if(crash && first==17 && !missing[p.Seat]){
                                    if(lost || tick>19 || BitConverter.ToInt32(output,offset+4)!=tick-3)
                                        throw new Exception("Non-contiguous buffered input");
                                }else if(!missing[p.Seat] || output[offset+48]!=(crash && first==17?1:0))
                                    throw new Exception("Wrong guest departure marker");
                            }
                        }))).WaitAsync(TimeSpan.FromSeconds(5));
                        // Socket disposal can discard a final unsent batch.
                        // Every survivor must see the same last complete input.
                        lost=missing[0];
                        if(active.Any(p=>missing[p.Seat]!=lost))throw new Exception("Split guest input");
                    }
                }
                await Play(group);
                if(!crash)foreach(var p in remaining)await p.RetireGuests((byte)(1<<leaving));
                group[leaving].Dispose();
                await Play(remaining,17);
                if(crash)foreach(var p in remaining)await p.RetireGuests((byte)(1<<leaving));
                await Task.WhenAll(remaining.Select(p=>Task.Run(()=>p.BeginArea(42)))).WaitAsync(TimeSpan.FromSeconds(5));
                await Task.WhenAll(remaining.Select(p=>Task.Run(()=>p.FinishArea(42)))).WaitAsync(TimeSpan.FromSeconds(5));
                await Play(remaining);
                if(remaining.Any(p=>p.PartySlot!=p.Seat || p.SessionId!=session || p.Failed))
                    throw new Exception("Room identity changed");
                leader.Dispose();
                await Until(()=>remaining.Skip(1).All(p=>p.Failed));
                Console.WriteLine($"P{leaving+1} of {count} left (crash={crash}), survivors travelled online, host closure ended guest session");
            }
            return;
        }
        using(var old=await Connect(0,1,false))
        using(var guest=await Connect(old.Code,2)){
            await Start([old,guest]);
            Console.WriteLine("New guest negotiated four-seat format with legacy host");
        }
        using(var host=await Connect(0,1))
        using(var old=await Connect(host.Code,2,false))
        using(var third=await Connect(host.Code,3))
        using(var fourth=await Connect(host.Code,4)){
            await Reject(host.Code);
            await Start([host,old,third,fourth]);
            Console.WriteLine("Mixed lobby refused seat five and launched with four");
        }
        var clients=new OnlineRoom[5];
        try{
            for(int i=0;i<4;i++)clients[i]=await Connect(i==0?0:clients[0].Code,i+1);
            var host=clients[0];
            async Task Publish(byte mode,byte campaign){
                var command=Command(0,mode);
                command[15]=campaign;
                var reply=new byte[38];
                using var timer=new CancellationTokenSource(TimeSpan.FromSeconds(5));
                do{
                    await host.Stage(command,reply);
                    await Task.Delay(10,timer.Token);
                }while(reply[1]!=mode || reply[8]!=campaign || reply[2]==0);
            }
            await Publish(2,0);
            await Reject(host.Code);
            await Publish(0,OnlineRoom.NativeConProtocol);
            await Reject(host.Code);
            await Publish(0,0);
            await Reject(host.Code,false);
            clients[4]=await Connect(host.Code,5);
            await Reject(host.Code);
            clients[2].Dispose();
            await Until(()=>clients[4].Seat==3 && host.Joined==4);
            clients[2]=clients[3];
            clients[3]=clients[4];
            clients[4]=await Connect(host.Code,5);
            await Start(clients);
            Console.WriteLine("Arena, CON and extra seat rejected. Lobby repacked after departure.");
            var source=new byte[OnlineRoom.CharacterBytes];
            new Random(42).NextBytes(source);
            await Task.WhenAll(clients.Select(async p=>{
                var row=await p.Import(4,p.Seat==4?source:new byte[source.Length]);
                if(!row.SequenceEqual(source))throw new Exception("Different fifth character");
            }));
            await Exchange(clients);
        }finally{foreach(var p in clients)p?.Dispose();}
    }
}
