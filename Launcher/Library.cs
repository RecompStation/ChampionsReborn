using System.Diagnostics;

partial class Champions {
    async Task PrepareLibrary(ProcessStartInfo game, string path){
        game.Environment["RTA_LIBRARY_GAME"]=profile!.game;
        game.Environment["RTA_LIBRARY_SESSION"]=Guid.NewGuid().ToString("N");
        if(instance!=1 || game.Environment.ContainsKey("RTA_NATIVE_FIVE") ||
           game.Environment.ContainsKey("RTA_NATIVE_PARTY") &&
           (!game.Environment.TryGetValue("RTA_NATIVE_PARTY_SAVES",out var savesEnabled) || savesEnabled!="1")){
            game.Environment["RTA_LIBRARY_BASE"]="";
            return;
        }
        var start=new ProcessStartInfo(Path.Combine(engine,@"tools\portable\python\python.exe")){
            UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true};
        foreach(var arg in new[]{"-I","-B","-S",Path.Combine(engine,"scripts","rta_library.py"),path})
            start.ArgumentList.Add(arg);
        start.ArgumentList.Add("--launcher");
        foreach(var key in new[]{"RTA_CON_LIBRARY","RTA_CON_ASSETS","RTA_CON_CHECKPOINTS",
                                 "RTA_CON_ROUTE_CHECKPOINTS","RTA_CON_TRAVEL","RTA_CON_TEST_HUB"})
            if(game.Environment.TryGetValue(key,out var value))start.Environment[key]=value;
            else start.Environment.Remove(key);
        foreach(var key in new[]{"RTA_CONTENT_HASH","RTA_CONTENT_V1"})
            start.Environment[key]=game.Environment[key];
        using var process=Process.Start(start)!;
        var errors=process.StandardError.ReadToEndAsync();
        var result=await process.StandardOutput.ReadToEndAsync();
        await process.WaitForExitAsync();
        if(process.ExitCode!=0)throw new InvalidDataException((await errors).Trim());
        var notice=(await errors).Trim();
        if(notice.StartsWith("Recovered ",StringComparison.Ordinal))
            MessageBox.Show(this,notice,"Save recovery",MessageBoxButtons.OK,MessageBoxIcon.Information);
        game.Environment["RTA_LIBRARY_BASE"]=result.Trim();
    }
}
