using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using Microsoft.Win32;

internal static class Setup {
    const string Retail="AEB0F4173156378F4E05811B97C2AEA0B3783404A53EE770F43D66D25A80931D";
    static readonly string Preference=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"EM2DX","game.txt");
    static Stream Resource(string key) {return typeof(Setup).Assembly.GetManifestResourceStream(key);}
    internal static bool Game(string dir) {
        return !String.IsNullOrWhiteSpace(dir) && dir.IndexOfAny(Path.GetInvalidPathChars())<0 &&
               Path.IsPathRooted(dir) && File.Exists(Path.Combine(dir,"DEM2.exe"));
    }
    internal static bool Installed(string dir) {return Game(dir) && File.Exists(Path.Combine(dir,"em2dx.dll"));}
    internal static string Mode(string dir) {
        if(!Installed(dir)) return "install";
        string receipt=Read(Path.Combine(dir,"em2dx_install.json"));
        var match=Regex.Match(receipt, @"""version""\s*:\s*""(\d+\.\d+\.\d+)""");
        Version previous;
        return match.Success && Version.TryParse(match.Groups[1].Value,out previous)
            && previous<Version.Parse(Build.Version) ? "update" : "uninstall";
    }
    static string Read(string file) {
        try {return File.ReadAllText(file).Trim();} catch {return "";}
    }
    internal static IEnumerable<string> Libraries(string root) {
        if(String.IsNullOrEmpty(root)) yield break;
        yield return root;
        foreach(Match match in Regex.Matches(Read(Path.Combine(root,"steamapps","libraryfolders.vdf")),
            "\"(?:path|[0-9]+)\"\\s*\"([^\"]+)\"",RegexOptions.IgnoreCase)) {
            string dir=match.Groups[1].Value.Replace(@"\\",@"\");
            if(Path.IsPathRooted(dir)) yield return dir;
        }
    }
    internal static string Find(string root) {
        foreach(string dir in Libraries(root)) {
            var apps=Path.Combine(dir,"steamapps");
            var m=Regex.Match(Read(Path.Combine(apps,"appmanifest_245300.acf")),"\"installdir\"\\s*\"([^\"/\\\\]+)\"",RegexOptions.IgnoreCase);
            string path=Path.Combine(apps,"common",m.Success?m.Groups[1].Value:"Disney Epic Mickey 2");
            if(Game(path)) return path;
        }
        return "";
    }
    internal static string Detect() {
        string saved=Read(Preference);
        if(Game(saved)) return saved;
        foreach(var key in new[]{@"HKEY_CURRENT_USER\Software\Valve\Steam",@"HKEY_LOCAL_MACHINE\SOFTWARE\WOW6432Node\Valve\Steam",@"HKEY_LOCAL_MACHINE\SOFTWARE\Valve\Steam"}) {
            string path=Find(Registry.GetValue(key,key.StartsWith("HKEY_CURRENT")?"SteamPath":"InstallPath","") as string);
            if(Game(path)) return Path.GetFullPath(path);
        }
        return Find(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86),"Steam"));
    }
    static void Remember(string dir) {
        try {
            Directory.CreateDirectory(Path.GetDirectoryName(Preference));
            File.WriteAllText(Preference,dir);
        } catch(IOException) {} catch(UnauthorizedAccessException) {}
    }
    static void Closed(string dir) {
        foreach(string name in new[]{"DEM2","em2dx_render64","em2dx_update"}) {
            foreach(var p in Process.GetProcessesByName(name)) using(p) {
                try {
                    if(!p.HasExited && String.Equals(Path.GetDirectoryName(p.MainModule.FileName),dir,StringComparison.OrdinalIgnoreCase))
                        throw new IOException("Close Epic Mickey 2 first.");
                } catch(InvalidOperationException) {}
            }
        }
    }
    internal static void Apply(string dir,string mode) { ApplyCore(dir,mode,null); }
    static void ApplyCore(string dir,string mode,UpdateWindow ui) {
        if(!Game(dir)) throw new IOException("Choose the folder containing DEM2.exe.");
        dir=Path.GetFullPath(dir).TrimEnd('\\','/');
        Closed(dir);
        using(var game=File.Open(Path.Combine(dir,"DEM2.exe"),FileMode.Open,FileAccess.Read,FileShare.None))
        using(var sha=SHA256.Create()) {
            if(BitConverter.ToString(sha.ComputeHash(game)).Replace("-","")!=Retail)
                throw new IOException("Unsupported DEM2.exe. Verify Epic Mickey 2 in Steam.");
            foreach(string name in new[]{"em2dx.dll","em2dx_render64.exe","em2dx_update.exe","dinput8.dll"}) {
                string file=Path.Combine(dir,name);
                if(File.Exists(file)) File.Open(file,FileMode.Open,FileAccess.Read,FileShare.None).Dispose();
            }
            string temp=Path.Combine(Path.GetTempPath(),"em2dx-"+Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(temp);
            try {
                if(ui!=null)ui.Status("apply","Checking requirements…",-1);
                if(mode!="uninstall") Runtimes.Ensure(temp);
                if(ui!=null)ui.Status("apply","Unpacking files…",-1);
                using(var stream=Resource("payload"))
                using(var archive=new ZipArchive(stream,ZipArchiveMode.Read))
                    archive.ExtractToDirectory(temp);
                if(ui!=null)ui.Status("apply","Updating game files…",-1);
                var start=new ProcessStartInfo(Path.Combine(temp,"InstallCore.exe"),"\""+dir+"\" "+mode) {
                    WorkingDirectory=temp,UseShellExecute=false,CreateNoWindow=true,
                    RedirectStandardError=true,StandardErrorEncoding=Encoding.UTF8
                };
                using(var p=Process.Start(start)) {
                    string message=p.StandardError.ReadToEnd().Trim();
                    p.WaitForExit();
                    if(p.ExitCode!=0) throw new IOException(message.Length==0?"Setup failed.":message);
                }
            } finally {
                try { Directory.Delete(temp,true); } catch(IOException) {} catch(UnauthorizedAccessException) {}
            }
        }
    }
    internal static Window Panel(string initial) {
        Window w=(Window)XamlReader.Parse(new StreamReader(Resource("ui")).ReadToEnd());
        var logo=(Image)w.FindName("Logo");
        var primary=(Button)w.FindName("Primary");
        var advanced=(Button)w.FindName("Advanced");
        var chooser=(Grid)w.FindName("Chooser");
        var location=(TextBox)w.FindName("Folder");
        var browse=(Button)w.FindName("Browse");
        var close=(Button)w.FindName("Close");
        var image=new BitmapImage();
        using(var stream=Resource("logo")) {
            image.BeginInit();image.CacheOption=BitmapCacheOption.OnLoad;image.StreamSource=stream;image.EndInit();
        }
        logo.Source=image;
        bool busy=false;
        string mode=null;
        Action refresh=delegate {
            mode=Mode(location.Text.Trim().Trim('"'));
            primary.Content=mode=="install"?"Install":mode=="update"?"Update":"Uninstall";
        };
        location.TextChanged+=delegate {refresh();};
        location.Text=initial;refresh();
        Action choose=delegate {
            using(var dialog=new System.Windows.Forms.FolderBrowserDialog()) {
                dialog.ShowNewFolderButton=false;
                if(Directory.Exists(location.Text)) dialog.SelectedPath=location.Text;
                if(dialog.ShowDialog()==System.Windows.Forms.DialogResult.OK) location.Text=dialog.SelectedPath;
            }
        };
        browse.Click+=delegate {choose();};
        advanced.Click+=delegate {
            bool expand=chooser.Visibility!=Visibility.Visible;
            chooser.Visibility=expand?Visibility.Visible:Visibility.Collapsed;
            if(expand) {location.Focus();location.SelectAll();}
        };
        w.MouseLeftButtonDown+=delegate {if(Mouse.LeftButton==MouseButtonState.Pressed) w.DragMove();};
        w.Closing+=(s,e)=>e.Cancel=busy;
        close.Click+=delegate {w.Close();};
        w.KeyDown+=(s,e)=>{if(e.Key==Key.Escape && !busy) w.Close();};
        primary.Click+=async delegate {
            if(busy)return;
            string dir=location.Text.Trim().Trim('"');
            if(!Game(dir)) {
                chooser.Visibility=Visibility.Visible;
                choose();
                return;
            }
            if(Mode(dir)!=mode) {refresh();return;}
            string action=mode;
            busy=true;primary.IsEnabled=advanced.IsEnabled=chooser.IsEnabled=close.IsEnabled=false;
            primary.Content=action=="install"?"Installing…":action=="update"?"Updating…":"Uninstalling…";
            try {
                await Task.Run(()=>Apply(dir,action));
                Remember(dir);
                primary.Content=action=="install"?"Installed":action=="update"?"Updated":"Uninstalled";
                await Task.Delay(1000);
            } catch(Exception ex) {
                MessageBox.Show(w,ex.Message,"EM2DX",MessageBoxButton.OK,MessageBoxImage.Warning);
            } finally {
                busy=false;primary.IsEnabled=advanced.IsEnabled=chooser.IsEnabled=close.IsEnabled=true;
                refresh();
            }
        };
        return w;
    }

    [STAThread] static int Main(string[] args) {
        try {
            if(args.Length==0) return new Application().Run(Panel(Detect()));
            if(args.Length!=4 || (args[0]!="--update" && args[0]!="--restart") || args[3]!=Build.Version) return 1;
            string dir=Path.GetFullPath(args[2]);
            int pid=Int32.Parse(args[1]);
            if(args[0]=="--restart") {
                return new UpdateWindow().Apply(ui=>{
                    using(var parent=Process.GetProcessById(pid)) {
                        if(!String.Equals(parent.MainModule.FileName,Path.Combine(dir,"DEM2.exe"),StringComparison.OrdinalIgnoreCase))
                            throw new IOException("Game folder changed.");
                        using(var ready=EventWaitHandle.OpenExisting("EM2DX.Ready."+pid))ready.Set();
                        if(!parent.WaitForExit(60000))throw new IOException("Close the game and run Setup again.");
                    }
                    if(Mode(dir)!="update")throw new IOException("This installation has changed. Run Setup again.");
                    for(int i=0;i<40;i++) {
                        try {Closed(dir);break;} catch(IOException) {Thread.Sleep(500);}
                    }
                    ApplyCore(dir,"update",ui);
                    ui.Status("play",Build.Version,100);
                    using(var gameProcess=Process.Start(new ProcessStartInfo(Path.Combine(dir,"DEM2.exe")){
                        WorkingDirectory=dir,UseShellExecute=false})) {
                        if(gameProcess==null) throw new IOException("Updated. Start the game from Steam.");
                    }
                });
            }
            Process game=null;
            try { game=Process.GetProcessById(pid); } catch(ArgumentException) {}
            if(game!=null) using(game) {
                if(!game.HasExited && !String.Equals(game.MainModule.FileName,Path.Combine(dir,"DEM2.exe"),StringComparison.OrdinalIgnoreCase)) return 1;
                game.WaitForExit();
            }
            if(!Installed(dir) || !File.Exists(Path.Combine(dir,"em2dx_install.json"))) return 0;
            for(int i=0;i<40;i++) {
                try {Closed(dir);break;} catch(IOException) {Thread.Sleep(500);}
            }
            Apply(dir,"update");
            return 0;
        } catch(Exception e) {
            MessageBox.Show(e.Message,"EM2DX",MessageBoxButton.OK,MessageBoxImage.Warning);
            return 1;
        }
    }
}
