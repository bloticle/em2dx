using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Security.Cryptography;
using Microsoft.Win32;

internal static class Runtimes {
    static readonly Version Minimum=new Version(14,50,35719,0);
    static string Name(string id) {
        if(id=="dx") return "DirectX (D3DX9 and XInput)";
        return id=="net48"?".NET Framework 4.8":"Microsoft Visual C++ ("+id+")";
    }
    // Null means ready. An empty string means a fresh install.
    internal static string Required(string id) {
        if(id=="dx") {
            string dir=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Windows),"SysWOW64");
            return File.Exists(Path.Combine(dir,"d3dx9_39.dll")) && File.Exists(Path.Combine(dir,"xinput1_3.dll"))?null:"";
        }
        using(var machine=RegistryKey.OpenBaseKey(RegistryHive.LocalMachine,RegistryView.Registry32)) {
            if(id=="net48") {
                using(var key=machine.OpenSubKey(@"SOFTWARE\Microsoft\NET Framework Setup\NDP\v4\Full"))
                    return key!=null && Convert.ToInt32(key.GetValue("Release"))>=528040?null:"";
            }
            using(var key=machine.OpenSubKey(@"SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\"+id)) {
                Version version;
                if(key==null || Convert.ToInt32(key.GetValue("Installed"))!=1 ||
                   !Version.TryParse(Convert.ToString(key.GetValue("Version")).TrimStart('v','V'),out version)
                   || version<Minimum) return "";
            }
        }
        string sys=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Windows),
                                id=="x86"?"SysWOW64":"System32");
        foreach(string dll in new[]{"msvcp140.dll","vcruntime140.dll",
                id=="x86"?"msvcp140_atomic_wait.dll":"vcruntime140_1.dll"}) {
            var path=Path.Combine(sys,dll);
            if(!File.Exists(path)) return "repair";
            var v=FileVersionInfo.GetVersionInfo(path);
            if(new Version(v.FileMajorPart,v.FileMinorPart,v.FileBuildPart,v.FilePrivatePart)<Minimum)
                return "repair";
        }
        return null;
    }

    static int Launch(string file,string args) {
        var start=new ProcessStartInfo(file,args) {
            WorkingDirectory=Path.GetDirectoryName(file),UseShellExecute=true,Verb="runas"
        };
        using(var child=Process.Start(start)) {
            child.WaitForExit();
            return child.ExitCode;
        }
    }
    internal static void Ensure(string temp) {Check(temp,Required,Launch);}
    internal static void Check(string temp,Func<string,string> required,Func<string,string,int> launch) {
        foreach(string id in new[]{"net48","x86","x64","dx"}) {
            var need=required(id);
            if(need==null) continue;
            string folder=Directory.CreateDirectory(Path.Combine(temp,id)).FullName;
            string file=Path.Combine(folder,id=="dx"?"DXSETUP.exe":id=="net48"?"ndp48-web.exe":"vc_redist."+id+".exe");
            string args=id=="dx"?"/silent":id=="net48"?"/q /norestart /ChainingPackage EM2DX":
                (need=="repair"?"/repair":"/install")+" /quiet /norestart";
            int exit;
            var locks=new List<FileStream>();
            try {
            using(var sha=SHA256.Create()) {
                foreach(var item in RuntimeHashes.Files) {
                    if(id=="dx"?!item.Key.Contains("."):item.Key!=id) continue;
                    string path=id=="dx"?Path.Combine(folder,item.Key):file;
                    using(var src=typeof(Runtimes).Assembly.GetManifestResourceStream(item.Key))
                    using(var dest=new FileStream(path,FileMode.CreateNew,FileAccess.Write,FileShare.None))
                        src.CopyTo(dest);
                    var stream=File.OpenRead(path);
                    locks.Add(stream);
                    if(BitConverter.ToString(sha.ComputeHash(stream)).Replace("-","")!=item.Value)
                        throw new InvalidDataException(Name(id)+" installer verification failed.");
                }
                exit=launch(file,args);
            }
            } finally {foreach(var stream in locks) stream.Dispose();}
            if(exit==3010 || exit==1641 || (id=="dx" && exit==1))
                throw new IOException("Restart Windows to finish installing "+Name(id)+", then run EM2DX Setup again.");
            // A parallel installer may have completed while the UAC prompt was open.
            if(required(id)!=null)
                throw new IOException(Name(id)+" is still missing or needs repair (0x"+exit.ToString("X8")+"). "+
                    (id=="net48"?"Check your internet connection. ":"")+"Run EM2DX Setup again.");
        }
    }
}
