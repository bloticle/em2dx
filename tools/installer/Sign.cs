using System;
using System.IO;
using System.Security.Cryptography;
using System.Text;

// Build-time only. Keep the signing key in the builder's Windows user profile.
class Sign {
    static void Main(string[] args) {
        var key = new CspParameters(24) { KeyContainerName = "Bloticle.EM2DX.Release.v1" };
        if (File.Exists(args[0])) key.Flags = CspProviderFlags.UseExistingKey;
        using (var rsa = new RSACryptoServiceProvider(3072,key)) {
            rsa.PersistKeyInCsp = true;
            string pub = rsa.ToXmlString(false);
            if (!File.Exists(args[0])) File.WriteAllText(args[0],pub);
            if (File.ReadAllText(args[0]).Trim()!=pub) throw new Exception("Release key mismatch.");
            if (args.Length==1) return;
            using (var sha = SHA256.Create())
            using (var file = File.OpenRead(args[1])) {
                var hash = Convert.ToBase64String(sha.ComputeHash(file));
                var body = "EM2DX\n"+args[2]+"\n"+hash+"\n";
                var sig = rsa.SignData(Encoding.ASCII.GetBytes(body),"SHA256");
                File.WriteAllText(Path.ChangeExtension(args[1],".sig"),body+Convert.ToBase64String(sig),Encoding.ASCII);
            }
        }
    }
}
