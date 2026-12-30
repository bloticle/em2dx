using System;
using System.IO;
using System.Reflection;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Text;

class Test {
    static void Check(bool ok) {if(!ok) throw new Exception("Check failed");}
    static Type setup;
    static object Call(string name,params object[] args) {
        try {return setup.GetMethod(name,BindingFlags.NonPublic|BindingFlags.Static).Invoke(null,args);}
        catch(TargetInvocationException ex){throw ex.InnerException;}
    }
    static void Save(Window w,string file) {
        var view=(FrameworkElement)w.Content;
        view.Measure(new Size(w.Width,Double.PositiveInfinity));
        view.Arrange(new Rect(0,0,w.Width,view.DesiredSize.Height));
        view.UpdateLayout();
        var img=new RenderTargetBitmap((int)w.Width,(int)view.ActualHeight,96,96,PixelFormats.Pbgra32);
        img.Render(view);
        var enc=new PngBitmapEncoder();
        enc.Frames.Add(BitmapFrame.Create(img));
        using(var s=File.Create(file)) enc.Save(s);
    }
    static void Releases(string path) {
        byte[] meta=File.ReadAllBytes(Path.ChangeExtension(path,".sig")),file=File.ReadAllBytes(path);
        int fetched=0,queued=0;
        Func<string,int,byte[]> get=delegate(string url,int limit){
            Check(url.StartsWith("https://github.com/bloticle/em2dx/releases/"));
            if(url.EndsWith("latest/download/EM2DX-Setup.sig")) return meta;
            Check(url.EndsWith("download/v"+Build.Version+"/EM2DX-Setup.exe"));
            ++fetched;return file;
        };
        Action<byte[],string> queue=delegate(byte[] b,string v){Check(v==Build.Version);++queued;};
        int n=Update.Number(Build.Version);
        Check(Update.Run(Build.Version,0,get,queue)==0);
        Check(Update.Run("0.0.1",0,get,queue)==(0x2a000000|n));
        Check(Update.Run("0.0.1",n+1,get,queue)==1);
        Check(fetched==0 && queued==0);
        Check(Update.Run("0.0.1",n,get,queue)==0 && queued==1);
        file[1024]^=1;
        try {Update.Run("0.0.1",n,get,queue);throw new Exception("Accepted modified installer");}
        catch(InvalidDataException){}
        meta[6]^=1;
        try {Update.Run("0.0.1",0,get,queue);throw new Exception("Accepted modified release");}
        catch(InvalidDataException){}
        Check(queued==1 && fetched==2);
        Console.WriteLine("Release selection, consent, version race, tampering passed");
    }
    static void Prerequisites() {
        var type=setup.Assembly.GetType("Runtimes");
        var flags=BindingFlags.NonPublic|BindingFlags.Static;
        var probe=type.GetMethod("Required",flags);
        foreach(string id in new[]{"net48","x86","x64","dx"})
            if(probe.Invoke(null,new object[]{id})!=null)
                throw new Exception("Install "+id+" before testing. Tests must not change system runtimes.");
        var run=type.GetMethod("Check",flags);
        foreach(string mode in new[]{"current","missing","repair","restart","cancel","failed","falseSuccess"}) {
            string temp=Directory.CreateDirectory(Path.Combine(Path.GetTempPath(),Guid.NewGuid().ToString("N"))).FullName;
            string done="";
            int count=0;
            Func<string,string> needed=delegate(string id) {
                if(mode=="current" || done.Contains(id) || (mode!="missing" && id!="x86")) return null;
                return mode=="repair"?"repair":"";
            };
            Func<string,string,int> launch=delegate(string path,string args) {
                if(path.EndsWith("DXSETUP.exe")) {
                    Check(args=="/silent" && Directory.GetFiles(Path.GetDirectoryName(path)).Length==6);
                    ++count;done+="dx";
                    return 0;
                }
                Check(args.Contains("/norestart") && new FileInfo(path).Length>1000000);
                ++count;
                string id=path.EndsWith("ndp48-web.exe")?"net48":(path.EndsWith("x64.exe")?"x64":"x86");
                Check(args.StartsWith(id=="net48"?"/q ":mode=="repair"?"/repair ":"/install "));
                if(mode=="restart") return 3010;
                if(mode=="cancel") throw new System.ComponentModel.Win32Exception(1223);
                if(mode=="failed") return 1603;
                if(mode!="falseSuccess") done+=id;
                return 0;
            };
            try {
                run.Invoke(null,new object[]{temp,needed,launch});
                Check(mode=="current"?count==0:mode=="missing"?count==4 && done=="net48x86x64dx":
                      mode=="repair" && count==1 && done=="x86");
            } catch(TargetInvocationException e) {
                Check(count==1 && (mode=="cancel"?e.InnerException is System.ComponentModel.Win32Exception:
                      mode=="restart"?e.InnerException.Message.Contains("Restart Windows"):
                      (mode=="failed" || mode=="falseSuccess") && e.InnerException.Message.Contains("needs repair")));
            } finally {Directory.Delete(temp,true);}
        }
        Console.WriteLine("Runtime probes, embedded hashes, install, repair, restart, cancel and failure checks passed");
    }
    [STAThread] static int Main(string[] args) {
        try {
            setup=Assembly.LoadFile(Path.GetFullPath(args[0])).GetType("Setup");
            if(args[1]=="panel") {
                Prerequisites();
                new Application();
                string actual=(string)Call("Detect");
                Console.WriteLine("Detected "+actual);
                var w=(Window)Call("Panel",actual);
                var btn=(Button)w.FindName("Primary");
                Console.WriteLine(btn.Content);
                Save(w,"detected.png");
                var tb=(TextBox)w.FindName("Folder");
                tb.Text="";
                Check(btn.Content.ToString()=="Install");
                Save(w,"panel.png");
                ((Button)w.FindName("Advanced")).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                tb.Text=actual;
                Check(String.Equals(btn.Content.ToString(),(string)Call("Mode",actual),StringComparison.OrdinalIgnoreCase));
                Save(w,"advanced.png");
                Releases(args[0]);
                return 0;
            }
            if(args[1]=="find") {Check((string)Call("Find",args[2])==args[3]);return 0;}
            Check(Path.GetFileName(args[2])=="EM2DX test copy");
            if(args[1]=="handoff") {
                Check((string)Call("Mode",args[2])=="update");
                var root=Directory.GetParent(args[2]).FullName;
                int accepted=0;
                int result=Update.Run("0.0.1",Update.Number(Build.Version),
                    (url,limit)=>File.ReadAllBytes(Path.ChangeExtension(args[0],Path.GetExtension(url))),
                    delegate(byte[] data,string version) {
                        using(var child=Update.Stage(root,args[2],Int32.MaxValue,data,version)) {
                            Check(child.WaitForExit(120000) && child.ExitCode==0);
                            ++accepted;
                        }
                    });
                Check(result==0 && accepted==1);
                Check((string)Call("Mode",args[2])=="uninstall");
                return 0;
            }
            Call("Apply",args[2],args[1]);
            Check((bool)Call("Installed",args[2])==(args[1]!="uninstall"));
            return 0;
        } catch(Exception e) { Console.Error.WriteLine(e);return 1; }
    }
}
