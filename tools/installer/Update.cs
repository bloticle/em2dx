using System;
using System.IO;
using System.Net;
using System.Text;
using System.Diagnostics;
using System.Security.Cryptography;
using System.Reflection;
using System.Web.Script.Serialization;

internal static class Update {
    const string Releases = "https://github.com/bloticle/em2dx/releases/";
    const string Api="https://api.github.com/repos/bloticle/em2dx/releases/";
    sealed class Asset { public string name {get;set;} public long id {get;set;} }
    sealed class Release { public string tag_name {get;set;} public Asset[] assets {get;set;} }
    // A read-only token is optional for private distributions. Never ship a
    // maintainer credential or read the player's Git credentials.
    static Action<int> progress;
    static byte[] Download(string url,int limit) {
        string token=Environment.GetEnvironmentVariable("EM2DX_GITHUB_TOKEN");
        if(String.IsNullOrWhiteSpace(token)) return Fetch(url,limit,null,false);
        bool latest=url==Releases+"latest/download/EM2DX-Setup.sig";
        string tag=latest?null:url.Substring((Releases+"download/").Length).Split('/')[0];
        if(!latest) Number(tag.Substring(1));
        var meta=Fetch(Api+(latest?"latest":"tags/"+tag),1024*1024,token,false);
        var release=new JavaScriptSerializer().Deserialize<Release>(Encoding.UTF8.GetString(meta));
        if(release==null || release.assets==null || (!latest && release.tag_name!=tag))
            throw new InvalidDataException();
        string name=latest?"EM2DX-Setup.sig":"EM2DX-Setup.exe";
        foreach(var asset in release.assets)
            if(asset.name==name && asset.id>0)
                return Fetch(Api+"assets/"+asset.id,limit,token,true);
        throw new FileNotFoundException(name);
    }
    static byte[] Fetch(string url,int limit,string token,bool binary) {
        var req = (HttpWebRequest)WebRequest.Create(url);
        if(token!=null) {
            if(!url.StartsWith(Api,StringComparison.Ordinal)) throw new InvalidDataException();
            req.Headers[HttpRequestHeader.Authorization]="Bearer "+token;
            req.Accept=binary?"application/octet-stream":"application/vnd.github+json";
            req.AllowAutoRedirect=false;
        }
        req.UserAgent="EM2DX/"+Build.Version;
        req.Timeout=limit>1024*1024?120000:15000;
        req.ReadWriteTimeout=30000;
        req.MaximumAutomaticRedirections=4;
        using (var response=(HttpWebResponse)req.GetResponse()) {
        if(token!=null && binary && response.StatusCode==HttpStatusCode.Redirect) {
            var location=new Uri(response.Headers[HttpResponseHeader.Location]);
            if(location.Scheme!="https") throw new InvalidDataException();
            return Fetch(location.AbsoluteUri,limit,null,false);
        }
        using (var input=response.GetResponseStream())
        using (var bytes=new MemoryStream()) {
            if (response.StatusCode!=HttpStatusCode.OK || response.ResponseUri.Scheme!="https" ||
                response.ContentLength>limit) throw new InvalidDataException();
            var buffer=new byte[65536];
            int n,last=-1;
            while((n=input.Read(buffer,0,buffer.Length))>0) {
                if(bytes.Length+n>limit) throw new InvalidDataException();
                bytes.Write(buffer,0,n);
                if(progress!=null && limit>1024*1024 && response.ContentLength>0) {
                    int percent=(int)(bytes.Length*100/response.ContentLength);
                    if(percent!=last) {last=percent;progress(percent);}
                }
            }
            return bytes.ToArray();
        }
        }
    }
    internal static int Number(string version) {
        Version v = Version.Parse(version);
        if(v.Major>255 || v.Minor>255 || v.Build<0 || v.Build>255 ||
           v.ToString(3)!=version) throw new InvalidDataException();
        return (v.Major<<16)|(v.Minor<<8)|v.Build;
    }
    internal static int Run(string current, int requested, Func<string,int,byte[]> get, Action<byte[],string> queue) {
        string[] info=Encoding.ASCII.GetString(get(Releases+"latest/download/EM2DX-Setup.sig",2048)).Split('\n');
        if(info.Length!=4 || info[0]!="EM2DX") throw new InvalidDataException();
        using(var rsa=new RSACryptoServiceProvider(new CspParameters(24))) {
            rsa.PersistKeyInCsp=false;
            rsa.FromXmlString(Build.Key);
            var body=Encoding.ASCII.GetBytes("EM2DX\n"+info[1]+"\n"+info[2]+"\n");
            if(!rsa.VerifyData(body,"SHA256",Convert.FromBase64String(info[3]))) throw new InvalidDataException();
        }
        var version=Number(info[1]);
        if(version<=Number(current)) return requested==0 ? 0 : 1;
        if(requested==0) return 0x2a000000 | version;
        if(requested!=version) return 1;
        var data=get(Releases+"download/v"+info[1]+"/EM2DX-Setup.exe",64*1024*1024);
        using(var sha=SHA256.Create())
            if(Convert.ToBase64String(sha.ComputeHash(data))!=info[2]) throw new InvalidDataException();
        queue(data,info[1]);
        return 0;
    }

    static string Cache {
        get {return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"EM2DX","Updates");}
    }
    static void Cleanup() {
        try {
            foreach(var folder in Directory.GetDirectories(Cache)) {
                Guid id;
                if(!Guid.TryParseExact(Path.GetFileName(folder),"N",out id) ||
                   (File.GetAttributes(folder)&FileAttributes.ReparsePoint)!=0) continue;
                var old=Path.Combine(folder,"EM2DX-Setup.exe");
                if(File.GetLastWriteTimeUtc(old)>DateTime.UtcNow.AddDays(-1)) continue;
                File.Delete(old);
                Directory.Delete(folder,false);
            }
        } catch(IOException) {} catch(UnauthorizedAccessException) {}
    }
    internal static Process Stage(string cache,string dir,int pid,byte[] data,string target,bool restart=false) {
        string folder=Path.Combine(cache,Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(folder);
        string path=Path.Combine(folder,"EM2DX-Setup.exe");
        using(var f=new FileStream(path,FileMode.CreateNew,FileAccess.Write,FileShare.None))
            f.Write(data,0,data.Length);
        return Process.Start(new ProcessStartInfo(path,
            (restart?"--restart ":"--update ")+pid+" \""+dir+"\" "+target) {UseShellExecute=false,WorkingDirectory=folder});
    }
    [STAThread] static int Main(string[] args) {
        try {
            if(args.Length!=3 || (args[0]!="--check" && args[0]!="--queue" && args[0]!="--prompt")) return 1;
            bool check=args[0]=="--check";
            string dir=Path.GetDirectoryName(Assembly.GetExecutingAssembly().Location);
            if(!File.Exists(Path.Combine(dir,"em2dx_install.json"))) return 1;
            int pid=int.Parse(args[1]), version=int.Parse(args[2]);
            if(!check && version<=Number(Build.Version)) return 1;
            if(check) Cleanup();
            ServicePointManager.SecurityProtocol=SecurityProtocolType.Tls12;
            if(args[0]=="--prompt") {
                string label=(version>>16)+"."+((version>>8)&255)+"."+(version&255);
                var window=new UpdateWindow();
                return window.Offer(label,ui=>{
                    progress=p=>ui.Status("get",p+"%",p);
                    int status=Run(Build.Version,version,Download,(data,target)=>{
                        ui.Status("verify",target,-1);
                        using(var ready=new System.Threading.EventWaitHandle(false,System.Threading.EventResetMode.AutoReset,"EM2DX.Ready."+pid))
                        using(var child=Stage(Cache,dir,pid,data,target,true)) {
                            if(child==null || !ready.WaitOne(20000)) throw new IOException();
                        }
                    });
                    if(status!=0)throw new IOException();
                })?0x2b000000:0;
            }
            return Run(Build.Version,check?0:version,Download,delegate(byte[] data,string target) {
                using(var child=Stage(Cache,dir,pid,data,target)) {
                    if(child==null) throw new IOException();
                }
            });
        } catch { return 1; }
    }
}
