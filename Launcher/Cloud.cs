using System.Diagnostics;
using System.Text.Json;

partial class Champions {
    static Process CloudProcess(string action) {
        var p=new ProcessStartInfo(Path.Combine(engine,@"tools\portable\python\python.exe")){
            UseShellExecute=false,CreateNoWindow=true,RedirectStandardInput=true,
            RedirectStandardOutput=true,RedirectStandardError=true};
        foreach(var a in new[]{"-I","-B",Path.Combine(engine,"scripts","rta_cloud.py"),primaryRoot,action})
            p.ArgumentList.Add(a);
        return Process.Start(p)!;
    }

    static async Task<JsonElement> CloudCall(string action,object? data=null) {
        using var p=CloudProcess(action);
        var output=p.StandardOutput.ReadToEndAsync();
        p.BeginErrorReadLine();
        await p.StandardInput.WriteAsync(JsonSerializer.Serialize(data??new {}));
        p.StandardInput.Close();
        await p.WaitForExitAsync();
        var result=JsonSerializer.Deserialize<JsonElement>(await output);
        if(result.TryGetProperty("error",out var e))throw new InvalidOperationException(e.GetString());
        return result;
    }

    void RefreshCloudProfile(){
        if(File.Exists(prefs))settings=JsonSerializer.Deserialize<Settings>(File.ReadAllText(prefs))??settings;
    }

    async Task<bool> BeforeCloudPlay(bool online){
        string folder=Path.Combine(primaryRoot,"Cloud");
        bool Interrupted()=>File.Exists(Path.Combine(folder,"restore-pending.json"));
        if(Interrupted())await CloudCall("repair");
        if(!online || !File.Exists(Path.Combine(folder,"link.json")))return false;
        try {
            if(!(await CloudCall("status")).GetProperty("auto").GetBoolean())return false;
            await CloudCall("preflight");
            RefreshCloudProfile();
        }catch{
            if(Interrupted())throw;
            status.Text="Cloud sync pending. Check Cloud saves after play.";
        }
        return true;
    }

    static Process? WatchCloud(bool enabled){
        if(!enabled)return null;
        try{
            var p=CloudProcess("watch");
            p.BeginErrorReadLine();
            p.BeginOutputReadLine();
            return p;
        }catch{return null;}
    }

    static string CloudCaption(){
        if(instance!=1)return "Cloud saves";
        var folder=Path.Combine(primaryRoot,"Cloud");
        try{
            var path=Path.Combine(folder,"link.json");
            if(!File.Exists(path))return "Sign in with Discord";
            var state=JsonSerializer.Deserialize<JsonElement>(File.ReadAllText(path));
            var note=Path.Combine(folder,"status.txt");
            if(File.Exists(note) && File.ReadAllText(note).StartsWith("Conflict"))return "Cloud saves  /  Review";
            return state.GetProperty("auto").GetBoolean()?"Cloud saves  /  On":"Cloud saves  /  Off";
        }catch{return "Cloud saves";}
    }

    void CloudPanel()=>CloudPanel(null);
    void CloudPanel(string? preview){
        if(instance!=1)return;
        using var dialog=new Form{Text="Champions Reborn | Cloud saves",StartPosition=FormStartPosition.CenterParent,
            ClientSize=new Size(586,414),BackColor=Color.FromArgb(23,23,30),ForeColor=Color.WhiteSmoke,
            AutoScaleDimensions=new SizeF(96,96),AutoScaleMode=AutoScaleMode.Dpi,Font=new Font("Segoe UI",10),
            FormBorderStyle=FormBorderStyle.FixedDialog,MaximizeBox=false,MinimizeBox=false,Icon=Icon};
        var muted=Color.FromArgb(194,195,209);
        var blue=Color.FromArgb(76,86,205);
        var surface=Color.FromArgb(47,48,61);
        int ScalePx(int n)=>(int)Math.Round(n*dialog.DeviceDpi/96d);
        T Place<T>(T c,int x,int y,int w,int h) where T:Control{
            c.SetBounds(ScalePx(x),ScalePx(y),ScalePx(w),ScalePx(h));dialog.Controls.Add(c);return c;
        }
        Label Caption(string text,int y,int h,float size,Color color,bool bold=false,int x=28)=>
            Place(new Label{Text=text,ForeColor=color,UseMnemonic=false,Font=new Font("Segoe UI",size,bold?FontStyle.Bold:FontStyle.Regular)},x,y,558-x,h);
        JsonElement state=default,review=default;
        string view="main",note="",pending="",key="";
        bool linked=false,automaticSync=false,conflict=false;
        TextBox? input=null;
        ListBox? versions=null;
        async Task Cancel(){
            if(pending=="signin"){
                try{await CloudCall("cancel");}catch{}
            }
        }
        dialog.FormClosing+=(_,e)=>{if(pending!=""){e.Cancel=true;_=Cancel();}};
        void ButtonAt(string title,string action,int x,int y,int width,bool primary=false){
            var b=Place(new Button{Text=title,FlatStyle=FlatStyle.Flat,BackColor=primary?blue:surface,
                ForeColor=Color.White,Cursor=Cursors.Hand,Font=new Font("Segoe UI",9.5f,FontStyle.Bold)},x,y,width,40);
            b.FlatAppearance.BorderSize=0;
            b.Click+=async (_,_)=>{
                if(action=="cancel"){await Cancel();return;}
                if(action=="close"){dialog.Close();return;}
                if(action is "main" or "manage" or "recovery"){
                    view=action;note="";key="";RenderPanel();return;
                }
                await Run(action);
            };
        }
        void RenderPanel(){
            dialog.SuspendLayout();
            foreach(var c in dialog.Controls.Cast<Control>().ToArray())c.Dispose();
            input=null;versions=null;
            Place(new PictureBox{Image=shield,SizeMode=PictureBoxSizeMode.Zoom},26,21,54,54);
            Caption("CHAMPIONS REBORN",21,20,9,gold,true,94);
            Caption(view switch{"manage"=>"Manage account","recovery"=>"Account recovery","compare"=>"Cloud backups",
                "choose"=>"Choose your progress","manual"=>"Manual sign-in",_=>"Cloud saves"},39,39,18,Color.White,true,92);
            if(linked){
                var name=state.TryGetProperty("display_name",out var value)?value.GetString():null;
                var identity=Caption(string.IsNullOrWhiteSpace(name)?"Discord connected":"Discord  "+name,92,26,10,muted);
                identity.Width=ScalePx(414);
                identity.AutoEllipsis=true;
                Caption(automaticSync?"Sync on":"Sync off",92,26,10,muted,false,454).TextAlign=ContentAlignment.TopRight;
            }else Caption("Local play    /    Discord disconnected",92,26,10,muted);
            if(pending!=""){
                Caption(pending=="signin"?"Approve access in your browser. This window will update automatically.":"Checking your account...",148,80,12,Color.White);
                if(pending=="signin")ButtonAt("Cancel","cancel",28,340,150);
            }else if(view=="compare" || view=="choose"){
                bool choose=view=="choose";
                Caption($"This device has {review.GetProperty("heroes")} characters and {review.GetProperty("worlds")} campaigns. "+
                    (choose?"Choose one complete profile for both devices.":"Select a backup to restore, newest first."),126,49,10,Color.White);
                versions=Place(new ListBox{BackColor=surface,ForeColor=Color.White,BorderStyle=BorderStyle.None,
                    IntegralHeight=false,Font=new Font("Segoe UI",10)},28,180,530,88);
                foreach(var v in review.GetProperty("versions").EnumerateArray()){
                    var dt=DateTimeOffset.FromUnixTimeSeconds(v.GetProperty("created").GetInt64()).LocalDateTime;
                    versions.Items.Add($"  {dt:g}     /     {v.GetProperty("size").GetInt64():N0} bytes     /     #{v.GetProperty("id")}");
                    if(choose)break;
                }
                if(versions.Items.Count>0)versions.SelectedIndex=0;
                ButtonAt(choose?"Use this device":"Upload local",choose?"use-local":"upload",28,345,171,true);
                if(versions.Items.Count>0)ButtonAt(choose?"Use cloud":"Restore backup",choose?"use-cloud":"download",208,345,170);
                ButtonAt("Back","main",388,345,170);
            }else if(view=="manage"){
                ButtonAt("Cloud backups","compare",28,140,257);
                ButtonAt("Undo last restore","undo",300,140,258);
                ButtonAt("Account recovery","recovery",28,193,257);
                ButtonAt("Sign in again","signin",300,193,258);
                ButtonAt("Sign out","unlink",28,345,170);
                ButtonAt("Manual sign-in","link",208,345,170);
                ButtonAt("Back","main",388,345,170);
            }else if(view=="manual"||view=="recovery"){
                bool manual=view=="manual";
                Caption(manual?"Enter the one-time code from your browser.":key!=""?"Save this one-use key privately. It will disappear when you leave this screen.":
                    "Create a key while signed in, or enter a previous key on a new Discord account to recover your saves.",130,62,11,Color.White);
                input=Place(new TextBox{UseSystemPasswordChar=key=="",ReadOnly=key!="",Text=key,MaxLength=64},28,200,530,35);
                if(key==""){
                    ButtonAt(manual?"Finish sign-in":"Recover account",manual?"exchange":"recover",28,345,170,true);
                    if(!manual)ButtonAt("Create key","recovery-key",208,345,170);
                }
                ButtonAt("Back",linked?"manage":"main",388,345,170);
            }else{
                Caption(!linked?"Play across devices":conflict?"Your saves need review":automaticSync?"Automatic sync is on":"Turn on cloud saves?",132,36,14,Color.White,true);
                Caption(!linked?"Discord confirms your identity. Sign in to back up your characters and continue on another device. You can always play offline.":
                    "Sync characters, campaigns, stats, achievements, titles, online profile and gameplay preferences with our server. Changes upload during play. Newer saves download before play. You choose if copies differ.",172,101,10.5f,muted);
                ButtonAt(!linked?"Sign in with Discord":conflict?"Review copies":automaticSync?"Pause sync":"Turn on cloud saves",!linked?"signin":automaticSync&&!conflict?"disable":"start",28,345,214,true);
                ButtonAt(!linked?"Manual sign-in":"Manage",!linked?"link":"manage",251,345,151);
                ButtonAt(linked&&!automaticSync?"Not now":"Done","close",411,345,147);
            }
            if(pending=="")Caption(note,276,65,9.5f,gold);
            dialog.ResumeLayout(true);
        }
        async Task Run(string action){
            if(pending!="")return;
            string? prompt=action switch{
                "undo"=>"Replace local progress with the previous backup and pause sync?",
                "use-local"=>"Replace the latest cloud profile with this device's copy and turn on sync?",
                "use-cloud"=>"Replace local progress with the latest cloud copy and turn on sync? A local backup will be kept.",
                "upload"=>"Use this entire local profile as the latest cloud copy?",
                "download"=>"Replace this device's profile with the selected backup?",
                "recovery-key"=>"Replace any previous recovery key?",
                "recover"=>"Move the saved account to this Discord login and revoke all earlier sessions?",
                "unlink"=>"Disconnect this device and keep both copies?",_=>null};
            if(prompt!=null && MessageBox.Show(dialog,prompt,"Cloud saves",MessageBoxButtons.YesNo,
                MessageBoxIcon.Warning,MessageBoxDefaultButton.Button2)!=DialogResult.Yes)return;
            object? data=null;
            if(action is "upload" or "download" or "use-local" or "use-cloud"){
                int i=versions?.SelectedIndex??-1;
                if(i<0 && action!="upload")return;
                data=new { @base=review.GetProperty("base"),local=review.GetProperty("local"),
                    revision=i<0?0L:review.GetProperty("versions")[i].GetProperty("id").GetInt64()};
            }
            if(action is "exchange" or "recover")data=new {code=input?.Text};
            pending=action;key="";RenderPanel();
            try{
                var result=await CloudCall(action,data);
                state=action=="status"?result:await CloudCall("status");
                linked=state.GetProperty("linked").GetBoolean();
                conflict=state.GetProperty("conflict").GetBoolean();
                automaticSync=state.GetProperty("auto").GetBoolean();
                note=result.TryGetProperty("message",out var msg)?msg.GetString()??"":"";
                view="main";
                if(result.TryGetProperty("versions",out _)){
                    review=result;view=action=="start"?"choose":"compare";
                }
                if(action=="link")view="manual";
                if(result.TryGetProperty("recovery",out var recovery)){
                    key=recovery.GetString()!;view="recovery";
                }
                if(action is "download" or "undo" or "use-cloud" or "start")RefreshCloudProfile();
            }catch(Exception e){note=e.Message;if(view=="choose"||view=="compare")view="main";}
            finally{pending="";RenderPanel();}
        }
        dialog.Shown+=async (_,_)=>{
            if(preview!=null){
                state=JsonSerializer.SerializeToElement(new {display_name="Faydark Ranger"});
                linked=true;
                review=JsonSerializer.SerializeToElement(new {heroes=3,worlds=2,versions=new[]{new {id=1,created=1700000000,size=1234}}});
                foreach(var screen in new[]{"main","manage","choose","recovery","manual","compare"}){
                    view=screen;
                    RenderPanel();
                    foreach(Control c in dialog.Controls)
                        if(!dialog.ClientRectangle.Contains(c.Bounds))
                            throw new InvalidOperationException("Cloud panel overflow: "+screen+" "+c.Text);
                    using var shot=new Bitmap(dialog.Width,dialog.Height);
                    dialog.DrawToBitmap(shot,new Rectangle(Point.Empty,dialog.Size));
                    shot.Save(Path.Combine(preview,"cloud-"+screen+".png"));
                }
                dialog.Close();
                return;
            }
            await Run("status");
            if(!linked && state.ValueKind==JsonValueKind.Object && !dialog.IsDisposed)await Run("signin");
        };
        if(preview!=null){dialog.Opacity=0;dialog.ShowInTaskbar=false;}
        dialog.ShowDialog(this);
        ShowPage(HomePage);
    }
}
