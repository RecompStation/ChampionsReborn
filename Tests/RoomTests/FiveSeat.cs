using System.Text;
using System.Runtime.InteropServices;

sealed partial class OnlineRoom
{
    // Only the RoomTests assembly can make one of these. No GameLink, guest RAM,
    // native offers, character transfer, checkpoints or save files.
    sealed class FiveTag {}
    OnlineRoom(FiveTag _) : this(forceRelay:true,localCheckpoints:false)
    {
        arenaTest=true;
        authority=true;
    }
    internal static OnlineRoom FiveClient()=>new(new FiveTag());
}

static class FiveSeat
{
    // One independent state per client. Only controller samples travel over the relay.
    [DllImport("FiveArena",CallingConvention=CallingConvention.Cdecl)]
    static extern void Step([In,Out] int[] state,byte[] pads);

    static async Task Until(Func<bool> complete)
    {
        using var deadline=new CancellationTokenSource(10000);
        while(!complete())await Task.Delay(10,deadline.Token);
    }
    static async Task Reject(Uri url,int code,bool test,int capacity)
    {
        using var peer=test?OnlineRoom.FiveClient():new OnlineRoom(true);
        await peer.Run(url,code,capacity,"Rejected",true,false,true).WaitAsync(TimeSpan.FromSeconds(5));
        if(peer.Code!=0)throw new Exception("Incompatible client admitted");
    }
    internal static async Task Run(Uri url,bool enabled,bool play)
    {
        using var normal=new OnlineRoom(true);
        _=normal.Run(url,0,4,"Control",true,false,true);
        await Until(()=>normal.Joined==1);
        await Reject(url,0,false,5);
        await Reject(url,normal.Code,true,5);
        if(!enabled){
            await Reject(url,0,true,5);
            Console.WriteLine("Control room opened. Five-seat creation rejected.");
            return;
        }
        var peers=Enumerable.Range(0,5).Select(_=>OnlineRoom.FiveClient()).ToArray();
        var cards=new byte[36];
        var names=new byte[75];
        var commands=new byte[5][];
        try {
            for(int i=0;i<5;i++){
                var p=peers[i];
                _=p.Run(url,i==0?0:peers[0].Code,5,"Pilot"+i,true,false,true);
                await Until(()=>p.Joined==i+1 || p.Failed);
                if(p.Failed || p.Seat!=i)throw new Exception($"Admission failed at seat {i}");
                if(i==0)await Reject(url,p.Code,false,4);
                commands[i]=new byte[16];
                commands[i][9]=(byte)(1+i);
                commands[i][10]=(byte)(10+i);
                commands[i][11]=(byte)i;
                commands[i].AsSpan(9,7).CopyTo(cards.AsSpan(1+i*7));
                Encoding.ASCII.GetBytes("Hero"+(i+1)).CopyTo(names,i*15);
            }
            await Reject(url,peers[0].Code,true,5);
            using var deadline=new CancellationTokenSource(10000);
            while(!peers.All(p=>p.Live)){
                bool ready=true;
                for(int i=0;i<5;i++){
                    var reply=new byte[38];
                    var rosterNames=new byte[75];
                    await peers[i].Stage(commands[i],reply,names[(i*15)..(i*15+15)],rosterNames);
                    ready &= peers[i].Joined==5 && reply.AsSpan(1,36).SequenceEqual(cards) &&
                             rosterNames.SequenceEqual(names);
                }
                if(ready)commands[0][1]=1;
                await Task.Delay(10,deadline.Token);
            }
            Console.WriteLine("Five cards and hero names agreed. GO on five encrypted relay clients.");
            var states=peers.Select(_=>new int[21]).ToArray();
            var results=peers.Select(_=>new byte[40]).ToArray();
            var expected=new Queue<byte[]>();
            void Prime(){
                expected.Clear();
                for(int t=0;t<3;t++)expected.Enqueue(Enumerable.Range(0,5)
                    .SelectMany(_=>new byte[]{0,0,128,128,128,128,255,255}).ToArray());
            }
            Prime();
            int tick=0;
            if(play){
                Console.Clear();
                Console.WriteLine("Pilot 5: WASD move, Space attack, E swap, Q quit. 1-4 scripted.");
            }
            for(;play || tick<120;tick++){
                if(!play && tick==60){
                    // Exercise the real network barrier without loading a campaign.
                    var session=peers[0].SessionId;
                    if(session==Guid.Empty || peers.Any(p=>p.SessionId!=session || p.PartySlot!=p.Seat))
                        throw new Exception("Initial ownership mismatch");
                    await Task.WhenAll(peers.Select(p=>Task.Run(()=>p.BeginArea(42)))).WaitAsync(TimeSpan.FromSeconds(10));
                    await Task.WhenAll(peers.Select(p=>Task.Run(()=>p.FinishArea(42)))).WaitAsync(TimeSpan.FromSeconds(10));
                    for(int i=0;i<5;i++)
                        if(peers[i].PartySlot!=i || peers[i].Revision!=1 ||
                           peers[i].SessionId!=session || peers[i].CommittedArea!=42)
                            throw new Exception("Lost player ownership during area handshake");
                    Prime();
                    Console.WriteLine("Area barrier preserved five distinct party slots.");
                }
                var pads=Enumerable.Range(0,5).Select(i=>Script(i,tick)).ToArray();
                if(play){
                    var key=Console.KeyAvailable?Console.ReadKey(true).Key:ConsoleKey.NoName;
                    if(key==ConsoleKey.Q)break;
                    pads[4]=[ (byte)(key==ConsoleKey.Spacebar?1:key==ConsoleKey.E?2:0),0,
                        (byte)(key==ConsoleKey.A?0:key==ConsoleKey.D?255:128),
                        (byte)(key==ConsoleKey.W?0:key==ConsoleKey.S?255:128),128,128,255,255 ];
                }
                expected.Enqueue(pads.SelectMany(p=>p).ToArray());
                var due=expected.Dequeue();
                await Task.WhenAll(peers.Select((p,i)=>Task.Run(()=>p.Sample(pads[i],results[i]))))
                    .WaitAsync(TimeSpan.FromSeconds(6));
                for(int i=0;i<5;i++){
                    if(!results[i].SequenceEqual(due))throw new Exception($"Input mismatch P{i+1} tick {tick}");
                    Step(states[i],results[i]);
                    if(!states[i].SequenceEqual(states[0]))throw new Exception($"Arena diverged P{i+1} tick {tick}");
                }
                if(play)Draw(states[4]);
                await Task.Delay(play?80:15);
            }
            var state=states[0];
            if(!play)for(int i=0;i<5;i++){
                if(state[i*4]!=i-1 || state[i*4+1]!=1 || state[i*4+2]!=i+11 || state[i*4+3]!=16+i)
                    throw new Exception($"Movement, weapon or attack missing for P{i+1}: {string.Join(',',state)}");
            }
            Console.WriteLine($"{tick} identical frames on all five clients. Damage by seat: "+
                string.Join(", ",Enumerable.Range(0,5).Select(i=>state[i*4+3])));
            peers[4].Dispose();
            await Until(()=>peers.All(p=>p.Failed));
            Console.WriteLine("Live P5 exit closed the test room cleanly.");
        }finally{foreach(var p in peers)p.Dispose();}
    }
    static byte[] Script(int player,int t)
    {
        int phase=t%120;
        return [(byte)(phase==15+player?2:phase==30+player?1:0),0,
            (byte)(phase==player?255:128),(byte)(phase==10?255:128),128,128,255,255];
    }
    static void Draw(int[] state)
    {
        Console.SetCursorPosition(0,1);
        for(int y=-4;y<=4;y++){
            for(int x=-10;x<=10;x++){
                char mark=x==0 && y==0?'X':'.';
                for(int i=0;i<5;i++)if(state[4*i]==x && state[4*i+1]==y)mark=(char)('1'+i);
                Console.Write(mark);
            }
            Console.WriteLine();
        }
        Console.WriteLine($"P5 weapon {state[18],2}   damage {state[19],8}   target X");
    }
}
