using System.Diagnostics;

partial class Champions {
    static string fifthBoot=>Path.Combine(engine,"tests","rta_fifth_boot.py");
    static string fifthCheckDir=>Path.Combine(engine,"build","fifth-check");
    bool LocalPartyAvailable=>Checkout && GameLink.GameplayHash==null && profile?.Enhanced==true && File.Exists(fifthBoot);
    bool FifthAvailable=>LocalPartyAvailable && profile?.game=="rta";

    // A checkout-only relay so the production service doesn't have to be
    // replaced to exercise the actual multiplayer menu on one machine.
    const string LocalRoomAddress="ws://127.0.0.1:20975/rooms";
    sealed class NativeSession : IDisposable {
        readonly DirectoryInfo folder=Directory.CreateTempSubdirectory("ChampionsNative5-");
        public string Root=>folder.FullName;
        public void Dispose(){
            try{folder.Delete(true);}
            catch(IOException){}
            catch(UnauthorizedAccessException){}
        }
    }
    (bool local,int seats,bool saves)? ChooseNativeParty(){
        using var dialog=new Form{
            Text="Champions Reborn — Native Party",BackColor=ink,ForeColor=gold,
            FormBorderStyle=FormBorderStyle.FixedDialog,StartPosition=FormStartPosition.CenterParent,
            MinimizeBox=false,MaximizeBox=false,ShowInTaskbar=false,ClientSize=new Size(440,324),
            Font=SystemFonts.MessageBoxFont,AutoScaleMode=AutoScaleMode.Font
        };
        var help=new Label{Left=18,Top=16,Width=404,Height=50,
            Text="Choose the same party size and room service as your group. If a guest disconnects, you may continue without saving."};
        var choices=new ComboBox{Left=18,Top=70,Width=404,DropDownStyle=ComboBoxStyle.DropDownList};
        choices.Items.AddRange(["5 players","6 players","7 players","8 players"]);
        if(profile?.game=="rta")choices.Items.Add("5 players (original native prototype)");
        choices.SelectedIndex=0;
        var local=new CheckBox{Left=18,Top=108,Width=404,Height=28,Checked=LocalPartyAvailable,
            Visible=LocalPartyAvailable,Text="Use a local lobby on this PC"};
        var note=new Label{Left=18,Top=142,Width=404,Height=44};
        var save=new CheckBox{Left=18,Top=188,Width=404,Height=28,Text="Allow saving my hero this session (experimental)"};
        var warning=new Label{Left=18,Top=222,Width=404,Height=50};
        void Explain(){
            save.Enabled=instance==1 && choices.SelectedIndex!=4;
            if(!save.Enabled)save.Checked=false;
            warning.Text=choices.SelectedIndex==4?"The original prototype is read-only.":
                instance!=1?"Only the first launcher window on this PC can save.":
                "Saving changes your Universal Saves. Back them up first. Leave unchecked to play without saving.";
            note.Text=local.Checked?"Start the first launcher window before joining from the others.":
                "The configured online room service must support this party size.";
        }
        choices.SelectedIndexChanged+=(_,_)=>Explain();
        local.CheckedChanged+=(_,_)=>Explain();
        Explain();
        var play=new Button{Left=200,Top=276,Width=106,Height=32,Text="Play",DialogResult=DialogResult.OK};
        var cancel=new Button{Left=316,Top=276,Width=106,Height=32,Text="Cancel",DialogResult=DialogResult.Cancel};
        dialog.Controls.AddRange([help,choices,local,note,save,warning,play,cancel]);
        dialog.AcceptButton=play;
        dialog.CancelButton=cancel;
        return dialog.ShowDialog(this)==DialogResult.OK?
            (local.Checked,choices.SelectedIndex==4?0:5+choices.SelectedIndex,save.Enabled && save.Checked):null;
    }

    static bool MultipleLaunchers(){
        if(instance!=1)return true;
        for(int i=2;i<=MaxInstances;i++){
            if(!Mutex.TryOpenExisting(@"Local\RTAChampionsLauncher"+i,out var other))continue;
            other.Dispose();
            return true;
        }
        return false;
    }
    sealed class LocalServer(Process process):IDisposable {
        public void Dispose(){
            try{if(!process.HasExited)process.Kill();}
            catch(InvalidOperationException){}
            finally{process.Dispose();}
        }
    }
    async Task<LocalServer?> StartLocalLobby(){
        if(!LocalPartyAvailable)throw new InvalidOperationException("Choose the USA 2.00 or EU 1.01 development build.");
        LocalServer? server=null;
        try{
            Process? host=null;
            if(instance==1){
                var folder=Path.Combine(engine,"build","local-relay");
                var info=new ProcessStartInfo("dotnet"){
                    WorkingDirectory=folder,CreateNoWindow=true,UseShellExecute=false};
                info.ArgumentList.Add(Path.Combine(folder,"Rooms.dll"));
                info.ArgumentList.Add("--urls");
                info.ArgumentList.Add("http://127.0.0.1:20975");
                info.Environment["ROOM_LOOPBACK_ONLY"]="1";
                info.Environment["ROOM_PROJECT_ID"]=ProjectSettings.Read(install)?.Id ??
                    throw new InvalidOperationException("Set the local project ID first.");
                host=Process.Start(info)!;
                server=new LocalServer(host);
            }
            using var client=new System.Net.Http.HttpClient(new System.Net.Http.HttpClientHandler{
                UseProxy=false,AllowAutoRedirect=false}){Timeout=TimeSpan.FromSeconds(1)};
            for(int n=0;n<50;++n){
                if(host?.HasExited==true)break;
                try{
                    if(await client.GetStringAsync("http://127.0.0.1:20975/health")=="Champions rooms v1" &&
                       host?.HasExited!=true)return server;
                }catch(System.Net.Http.HttpRequestException){}catch(TaskCanceledException){}
                await Task.Delay(100);
            }
            throw new IOException(instance==1?"Could not start the local room service on port 20975.":
                "Start the local lobby in the first launcher window before joining.");
        }catch{
            server?.Dispose();
            throw;
        }
    }

    // Run the same launcher path without creating a normal instance's save folder.
    int CheckFifth(){
        if(!FifthAvailable || !Ready())return 25;
        int result=1;
        Opacity=0;
        ShowInTaskbar=false;
        Shown+=async (_,_)=>{
            try{
                Directory.CreateDirectory(fifthCheckDir);
                using(var shot=new Bitmap(Width,Height)){
                    DrawToBitmap(shot,new Rectangle(0,0,Width,Height));
                    shot.Save(Path.Combine(fifthCheckDir,"launcher.png"));
                }
                foreach(string label in new[]{"Offline P5 test","Local 5P lobby","Native Party"})
                    if(!page.Controls.OfType<Button>().Any(b=>b.Text==label && b.Enabled))
                        throw new InvalidOperationException(label+" button unavailable.");
                using var relay=await StartLocalLobby();
                await CheckLocalSeats(OnlineRoom.GameplayVersion);
                await CheckLocalSeats(OnlineRoom.NativeFiveVersion);
                await CheckLocalSeats(OnlineRoom.PartyVersionBase+OnlineRoom.MaxSeats,OnlineRoom.MaxSeats);
                await RunFifth(true);
                File.Delete(Path.Combine(fifthCheckDir,"error.log"));
                result=0;
            }catch(Exception e){
                Directory.CreateDirectory(fifthCheckDir);
                File.WriteAllText(Path.Combine(fifthCheckDir,"error.log"),e.ToString());
            }finally{Close();}
        };
        Application.Run(this);
        return result;
    }

    static async Task CheckLocalSeats(int version,int count=5){
        var clients=new List<OnlineRoom>();
        try{
            using var deadline=new CancellationTokenSource(TimeSpan.FromSeconds(15));
            var id=ProjectSettings.Read(install)?.Id;
            for(int i=0;i<count;i++){
                var client=new OnlineRoom(true,false,true);
                clients.Add(client);
                _=client.Run(new Uri(LocalRoomAddress),i==0?0:clients[0].Code,count,
                    $"Player{i+1}",true,false,true,gameplay:version,projectId:id);
                while(!clients.Any(c=>c.Failed) && clients.Any(c=>c.Joined!=clients.Count))
                    await Task.Delay(20,deadline.Token);
                if(clients.Any(c=>c.Failed || !c.WideRoster) || client.Seat!=i)
                    throw new IOException($"Local lobby failed to admit P{i+1}.");
                if(i==0 && version==OnlineRoom.NativeFiveVersion){
                    using var fallback=new OnlineRoom(true,false,true);
                    _=fallback.Run(new Uri(LocalRoomAddress),client.Code,5,"Fallback",true,false,true,projectId:id);
                    while(!fallback.Failed && !fallback.GameplayMismatch && fallback.Code==0)
                        await Task.Delay(20,deadline.Token);
                    if(!fallback.GameplayMismatch)
                        throw new IOException("Native lobby failed to reject an incompatible client.");
                }
            }
        }finally{foreach(var client in clients)client.Dispose();}
    }

    static bool HasRunnerMarker(string file,ReadOnlySpan<byte> marker){
        // Avoid silently starting the ordinary game with a pre-prototype runner.
        using var stream=File.OpenRead(file);
        byte[] block=new byte[128*1024];
        int keep=0;
        int count;
        while((count=stream.Read(block.AsSpan(keep)))>0){
            int size=keep+count;
            if(block.AsSpan(0,size).IndexOf(marker)>=0)return true;
            keep=Math.Min(size,marker.Length-1);
            Array.Copy(block,size-keep,block,0,keep);
        }
        return false;
    }

    async Task RunFifth(bool check){
        using var guard=UseBuild(false);
        if(!FifthAvailable || !Ready())throw new InvalidOperationException("Build Return to Arms USA 2.00 first.");
        if(!await Task.Run(()=>HasRunnerMarker(exe,"[fifth-gear]"u8)))
            throw new InvalidOperationException("Select Rebuild to update the game for the five-player test.");
        var cache=Directory.CreateDirectory(Path.Combine(engine,"build","fifth-boot")).FullName;
        var state=Path.Combine(cache,"hub.state");
        var scratch=Directory.CreateTempSubdirectory("ChampionsFifth-");
        try{
            // No inherited room bridge, library session, content pack, campaign or key file.
            ProcessStartInfo Isolated(string program){
                var info=new ProcessStartInfo(program){UseShellExecute=false,CreateNoWindow=true,
                    WorkingDirectory=engine,RedirectStandardError=true};
                foreach(var name in info.Environment.Keys.Where(k=>
                    k.StartsWith("RTA_",StringComparison.OrdinalIgnoreCase) ||
                    k.StartsWith("PS2_",StringComparison.OrdinalIgnoreCase)).ToArray())
                    info.Environment.Remove(name);
                info.Environment["PS2_NO_LOG_COPY"]="1";
                return info;
            }
            // The helper owns this fixture. A renderer recompile can reload
            // an existing machine state, but a changed boot sequence cannot.
            var invalid=Path.Combine(cache,"invalid-state.log");
            var stamp=File.GetLastWriteTimeUtc(state);
            if(stamp<File.GetLastWriteTimeUtc(fifthBoot) || stamp<File.GetLastWriteTimeUtc(invalid)){
                status.Text="Preparing four offline heroes for the five-player test. This can take several minutes.";
                var setup=Isolated(Path.Combine(engine,"tools","portable","python","python.exe"));
                foreach(var arg in new[]{"-B",fifthBoot,"--iso",iso,"--output",state})setup.ArgumentList.Add(arg);
                using var boot=Process.Start(setup)!;
                var error=boot.StandardError.ReadToEndAsync();
                await boot.WaitForExitAsync();
                if(boot.ExitCode!=0 || !File.Exists(state)){
                    File.WriteAllText(Path.Combine(cache,"error.log"),await error);
                    throw new InvalidOperationException("Could not prepare the test. See engine/build/fifth-boot/error.log.");
                }
            }
            var game=Isolated(exe);
            foreach(var arg in new[]{"--disc",iso,"--game-dir",Path.Combine(engine,"games","rta"),
                "--quick-dir",scratch.FullName,"--memcard",Path.Combine(scratch.FullName,"test.ps2"),
                "--no-record","--load-state",state})game.ArgumentList.Add(arg);
            game.Environment["RTA_SAVES"]=scratch.FullName;
            game.Environment["RTA_READONLY"]="1";
            game.Environment["PS2_KEYS"]=Path.Combine(scratch.FullName,"keys.ini");
            game.Environment["RTA_VISUAL"]=(VisualFlags(settings)|NativeMode).ToString();
            game.Environment["RTA_TEXT"]="1";
            game.Environment["RTA_FIFTH_PROTOTYPE"]="1";
            game.ArgumentList.Add("--widescreen");
            game.Environment["RTA_ASPECT"]="16:9";
            game.Environment["RTA_WIDTH"]="1280";
            game.Environment["RTA_HEIGHT"]="720";
            string log=Path.Combine(check?Directory.CreateDirectory(fifthCheckDir).FullName:cache,"run.log");
            const int start=22800; // TICK in rta_fifth_boot.py
            var attackFrame=Path.Combine(fifthCheckDir,$"frame_{start+180:D5}.ppm");
            if(check){
                File.Delete(attackFrame);
                game.Environment["RTA_FIFTH_SCRIPT"]="1";
                game.Environment["RTA_ENGINE_STATS"]="1";
                foreach(var arg in new[]{"--frames",(start+560).ToString(),"--frames-dir",fifthCheckDir,
                    "--frame-every","100000"})game.ArgumentList.Add(arg);
                foreach(int offset in new[]{30,90,180,240,540}){
                    game.ArgumentList.Add("--frame-at");
                    game.ArgumentList.Add((start+offset).ToString());
                }
            }else{
                game.ArgumentList.Add("--window");
                game.Environment["PS2_WINDOW_TITLE"]="RTA  |  P5 test  |  B battle, IJKL move, U attack/equip, P inventory, O regroup/revive  |  No saves";
            }
            status.Text="P5 test. B enters battle. IJKL moves, U attacks, P opens inventory, O regroups or revives. No saves.";
            int exit;
            using(var output=File.Create(log))
            using(var process=Process.Start(game)!){
                if(!check)WindowState=FormWindowState.Minimized;
                await Task.WhenAll(process.StandardError.BaseStream.CopyToAsync(output),process.WaitForExitAsync());
                exit=process.ExitCode;
            }
            if(exit!=0){
                if(File.ReadLines(log).Any(line=>line.StartsWith("[state] cannot"))){
                    File.WriteAllText(invalid,"Runner rejected the cached state.");
                    throw new InvalidOperationException("Could not load the test area. Select 5-player test again to rebuild it.");
                }
                throw new InvalidOperationException($"Five-player test stopped. See {log}.");
            }
            if(check){
                var lines=File.ReadAllLines(log);
                if(!lines.Any(s=>s.StartsWith("[fifth-gear] age=30 open=1 damage=9 ")) ||
                   !lines.Any(s=>s.StartsWith("[fifth-gear] age=90 open=0 damage=9 ")) ||
                   !lines.Any(s=>s.Contains("gameplay area=31646f6f6c62")))
                    throw new InvalidOperationException("Missing P5 gear change or battle area. Check run.log.");
                if(!File.Exists(attackFrame) || !lines.Any(s=>s.StartsWith("[roster] players=5 ")) ||
                   !new[]{"idle","jog","attack"}.All(action=>lines.Any(s=>
                       s.StartsWith("[fifth-render]") && s.Contains("action="+action+" "))))
                    throw new InvalidOperationException("Missing fifth character, movement, swing or test screenshot.");
            }
            status.Text="Test ended. No progress was saved.";
        }finally{
            if(!check)WindowState=FormWindowState.Normal;
            try{scratch.Delete(true);}catch(IOException){}catch(UnauthorizedAccessException){}
        }
    }
}
