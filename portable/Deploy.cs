using System;
using System.IO;
using System.IO.Compression;
using System.Diagnostics;
using System.Text;
using System.Text.RegularExpressions;
using System.Collections.Generic;
using System.Linq;
using System.Security.Cryptography;
using System.Reflection;
using Microsoft.Win32;

sealed class Deploy {
    public static readonly Dictionary<string,string> Base12=new(){
        ["DW/Data/dlvr_marks_PC.rpack"]="d2a17bb614bbd53ed0684dcbdb07c7966446850f0b9674c495be629b8afc3df6",
        ["DW/Data/dlvr_objmarks_PC.rpack"]="206ca5ddc0c8312ce2ecb5437958bf1c4f5cc376bffffa0db20dc2dfdd3ac481",
        ["DW/Data/dlvr_vismarks_PC.rpack"]="505223d0ebbe1054995a947688d0131c47ea73c73a1adc06dd47a72b1503f791",
        ["DW/Data/optimized_DLC26_dx11.mp"]="798241f264afcd216729372c93155b7f8b465cde98abe8abea4a31ac9952bf2b",
        ["DW/Data/optimized_DLC27_dx11.mp"]="129637b53263f1b7f3d460fb95776ca024966319afad0ff3d45703d7553d0e67",
        ["DW/Data/optimized_DLC28_dx11.mp"]="9ef3de90464caca3f77f75e7df381c58cfdb1c22b82292053be711c5451abc74",
    };
    public const string Native="dlvr/aa_native.txt", Method="dlvr/aa_method.txt";
    public const string Preset="dlvr/dlss_preset.txt", Core="LibOVRRT64_1.dll", Config="dlvr/ovr2xr.txt", Quality="dlvr/dlss_quality.txt";
    public const string Stable="042f1e8abf01e07505baefa57107ae92aaf33192c870db60c87bd504c861244e";
    public readonly string root, video, store, baseline, pending;
    public Action<string> report=delegate {};
    readonly Dictionary<string,byte[]> files=new Dictionary<string,byte[]>();
    public Deploy(string folder,string docs){
        if(!Valid(folder)||String.IsNullOrEmpty(docs)) throw new IOException(Lang.T("Sélectionnez le dossier Steam de Dying Light. Le dossier Documents doit être accessible.","Select the Dying Light Steam folder. The Documents folder must be accessible."));
        root=Path.GetFullPath(folder);
        video=Path.Combine(docs,@"DyingLight\out\settings\video.scr");
        store=Path.Combine(root,".dlvr-portable-22");
        baseline=Path.Combine(store,"initial.txt");
        pending=Path.Combine(store,"operation.txt");
    }
    public static bool Valid(string p){
        return !String.IsNullOrWhiteSpace(p)&&File.Exists(Path.Combine(p,"DyingLightGame.exe"))&&File.Exists(Path.Combine(p,@"DW\Data0.pak"))&&File.Exists(Path.Combine(p,"steam_api64.dll"));
    }
    public bool CleanInstall(){
        if(File.Exists(baseline)||File.Exists(pending)||Directory.Exists(Target("dlvr")))return false;
        string original=Target("DW/Data3.pak");
        if(!File.Exists(original)||new FileInfo(original).Length!=132||
          !Convert.ToHexString(SHA1.HashData(File.ReadAllBytes(original))).Equals("2339ED5EC4D9B1BC2651E489EEF287B317AE72C9"))return false;
        using var pack=Assembly.GetExecutingAssembly().GetManifestResourceStream("payload");
        using var zip=new ZipArchive(pack,ZipArchiveMode.Read);
        return !zip.Entries.Any(e=>!e.FullName.StartsWith("@") && e.FullName!="DW/Data3.pak" && File.Exists(Target(e.FullName)));
    }
    public static string Find(){
        string steam=Registry.GetValue(@"HKEY_CURRENT_USER\Software\Valve\Steam","SteamPath","") as string;
        var dirs=new List<string>();
        if(!String.IsNullOrEmpty(steam)){
            dirs.Add(steam);
            string vdf=Path.Combine(steam,@"steamapps\libraryfolders.vdf");
            if(File.Exists(vdf))foreach(Match m in Regex.Matches(File.ReadAllText(vdf),"\"path\"\\s+\"([^\"]+)\"")) dirs.Add(m.Groups[1].Value.Replace(@"\\",@"\"));
        }
        foreach(var drive in DriveInfo.GetDrives())if(drive.DriveType==DriveType.Fixed)dirs.Add(Path.Combine(drive.Name,"SteamLibrary"));
        foreach(string dir in dirs){
            string acf=Path.Combine(dir,@"steamapps\appmanifest_239140.acf");
            if(!File.Exists(acf))continue;
            var m=Regex.Match(File.ReadAllText(acf),"\"installdir\"\\s+\"([^\"]+)\"");
            if(!m.Success)continue;
            string p=Path.Combine(dir,@"steamapps\common",m.Groups[1].Value);
            if(Valid(p))return Path.GetFullPath(p);
        }
        return "";
    }
    public static string Hash(Stream s){using(var h=SHA256.Create())return BitConverter.ToString(h.ComputeHash(s)).Replace("-","").ToLowerInvariant();}
    public static string Hash(byte[] b){using(var s=new MemoryStream(b))return Hash(s);}
    public static string Digest(string f){if(!File.Exists(f))return "-";using(var s=File.OpenRead(f))return Hash(s);}
    public string Target(string k){return k=="@video"?video:Path.Combine(root,k.Replace('/','\\'));}
    static void CheckPath(string p){
        for(string q=p;!String.IsNullOrEmpty(q);q=Path.GetDirectoryName(q)){
            if((File.Exists(q)||Directory.Exists(q))&&(File.GetAttributes(q)&FileAttributes.ReparsePoint)!=0)
                throw new IOException(Lang.T("Lien de dossier ou de fichier détecté. Vérifiez le chemin ","File or folder link detected. Check the path ") + q);
        }
    }
    static void Closed(){
        foreach(string n in new[]{"DyingLightGame","DyingLightVR_Launcher"})
            if(Process.GetProcessesByName(n).Length!=0)throw new IOException(Lang.T("Fermez le jeu et le lanceur d’origine avant de continuer.","Close the game and the original launcher before proceeding."));
    }
    public static byte[] Resource(string one,Dictionary<string,byte[]> all){
        using(var s=Assembly.GetExecutingAssembly().GetManifestResourceStream("payload")){
            if(Hash(s)!=Seal.Hash)throw new IOException(Lang.T("Contenu du lanceur endommagé.","The launcher package is damaged."));
            s.Position=0;
            using(var z=new ZipArchive(s,ZipArchiveMode.Read)){
                foreach(var e in z.Entries){
                    if(one!=null ? e.FullName!=one : e.FullName.StartsWith("@")&&e.FullName!="@video")continue;
                    using(var input=e.Open())using(var buf=new MemoryStream()){
                        input.CopyTo(buf);
                        if(one!=null)return buf.ToArray();
                        all.Add(e.FullName,buf.ToArray());
                    }
                }
            }
        }
        if(one!=null)throw new IOException(Lang.T("Ressource manquante.","Missing resource."));
        return null;
    }
    public static string Set(string t,string key,string v){
        string pat=@"(?m)^[ \t]*"+key+@"[ \t]*=[^\r\n]*";
        return Regex.IsMatch(t,pat)?Regex.Replace(t,pat,key+"="+v):t+"\r\n"+key+"="+v+"\r\n";
    }
    public static string Get(string t,string key,string fallback){
        var m=Regex.Match(t,@"(?m)^[ \t]*"+key+@"[ \t]*=([^\r\n]+)");
        return m.Success?m.Groups[1].Value.Trim():fallback;
    }
    void Configure(int scale,int quality,bool afw){
        var enc=Encoding.GetEncoding(28591);
        string t=enc.GetString(File.Exists(Target(Config))?File.ReadAllBytes(Target(Config)):files[Config]);
        t=Set(t,"render_scale",(scale/100.0).ToString("0.00",System.Globalization.CultureInfo.InvariantCulture));
        t=Set(t,"afw_enable","0");
        t=Set(t,"afw_alt_eye","0");
        t=Set(t,"mirror","0");
        t=Set(t,"submit_drawn_image","1");
        foreach(var k in new[]{"mirror","texture_aniso","lod_override","lod_objects_range","lod_mesh_cull_size","stream_budget_mb","stream_budget_reserve_mb"}){
            string value=Get(enc.GetString(files[Config]),k,"");
            if(value!="")t=Set(t,k,value);
        }
        files[Config]=enc.GetBytes(t);
        files[Native]=quality==0?Encoding.ASCII.GetBytes("smaa2\r\n"):null;
        files[Method]=Encoding.ASCII.GetBytes(quality==0?"none\r\n":"dlss\r\n");
        files[Quality]=Encoding.ASCII.GetBytes((quality==0?3:quality)+"\r\n");
        if(File.Exists(video)){
            string v=enc.GetString(File.ReadAllBytes(video));
            foreach(string item in new[]{"OculusEnabled()","VSync(0)","MotionBlur(0)"}){
                string pat=@"(?m)^[ \t]*"+item.Split('(')[0]+@"\([^\r\n]*";
                v=Regex.IsMatch(v,pat)?Regex.Replace(v,pat,item):v+"\r\n"+item+"\r\n";
            }
            files["@video"]=enc.GetBytes(v);
        }
    }
    static void Write(string file,byte[] b){
        Directory.CreateDirectory(Path.GetDirectoryName(file));
        string tmp=Path.Combine(Path.GetDirectoryName(file),Path.GetRandomFileName());
        try{
            using(var stream=new FileStream(tmp,FileMode.CreateNew,FileAccess.Write)){stream.Write(b,0,b.Length);stream.Flush(true);}
            if(File.Exists(file))File.Replace(tmp,file,null);else File.Move(tmp,file);
        }finally{if(File.Exists(tmp))File.Delete(tmp);}
    }
    Dictionary<string,string> Snapshot(){
        var data=new Dictionary<string,string>();
        foreach(string k in files.Keys){
            string f=Target(k),h=Digest(f);
            if(h!="-"){
                string copy=Path.Combine(store,h);
                CheckPath(copy);
                if(!File.Exists(copy))Write(copy,File.ReadAllBytes(f));
                if(Digest(copy)!=h)throw new IOException(Lang.T("Sauvegarde non vérifiée pour ","Backup verification failed for ")+k);
            }
            data[k]=h;
        }
        return data;
    }
    void Save(string p,Dictionary<string,string> data){
        Write(p,Encoding.UTF8.GetBytes(video+"\n"+String.Join("\n",data.Select(k=>k.Value+" "+k.Key))));
    }
    Dictionary<string,string> Read(string path){
        string[] lines=File.ReadAllLines(path);
        bool before12=lines.Length==files.Count-5 || lines.Length==files.Count-6;
        bool legacy=lines.Length==files.Count || lines.Length==files.Count-6;
        if((!legacy && !before12 && lines.Length!=files.Count+1)||lines[0]!=video)throw new IOException(Lang.T("Sauvegarde incomplète ou liée à un autre dossier Documents.","The backup is incomplete or linked to another Documents folder."));
        var data=new Dictionary<string,string>();
        foreach(string l in lines.Skip(1)){
            int pos=l.IndexOf(' ');
            string k=l.Substring(pos+1),h=l.Substring(0,pos);
            if(!files.ContainsKey(k)||!Regex.IsMatch(h,"^(-|[0-9a-f]{64})$"))throw new IOException(Lang.T("Index de sauvegarde invalide.","Invalid backup index."));
            if(h!="-"){
                string f=Path.Combine(store,h);
                CheckPath(f);
                if(Digest(f)!=h)throw new IOException(Lang.T("Sauvegarde corrompue pour ","Corrupt backup for ")+k);
            }
            data.Add(k,h);
        }
        if(!data.Keys.ToHashSet().SetEquals(files.Keys.Where(k=>!(legacy && k==Native) && !(before12 && Base12.ContainsKey(k)))))throw new IOException(Lang.T("Index incomplet.","Incomplete index."));
        return data;
    }
#if TEST
    public int failAt=-1;
#endif
    void Apply(Dictionary<string,string> wanted,Dictionary<string,string> before){
        int i=0;
        foreach(var kv in wanted){
            string f=Target(kv.Key),h=kv.Value;
            string current=Digest(f);
            if(current==h)continue;
            if(before!=null&&before[kv.Key]!=current)throw new IOException(Lang.T("Fichier changé pendant la copie ","File changed during deployment ")+kv.Key);
            Closed();
            report(Lang.T("Écriture de ","Writing ")+kv.Key);
            if(h=="-")File.Delete(f);
            else Write(f,files[kv.Key]!=null && Hash(files[kv.Key])==h?files[kv.Key]:File.ReadAllBytes(Path.Combine(store,h)));
            if(Digest(f)!=h)throw new IOException(Lang.T("Échec du contrôle de ","Verification failed for ")+kv.Key);
            ++i;
#if TEST
            if(i==failAt){failAt=-1;throw new IOException("test interruption");}
#endif
        }
    }
    public void Run(bool restore,int scale,int quality,bool afw,int preset=11){
        if(quality<0||quality>4)throw new ArgumentOutOfRangeException(nameof(quality));
        if(preset!=11 && preset!=13)throw new ArgumentException(Lang.T("Preset DLSS invalide.","Invalid DLSS preset."));
        string initialNv=Path.Combine(store,"nv-initial.txt"), pendingNv=Path.Combine(store,"nv-pending.txt");
        CheckPath(initialNv);CheckPath(pendingNv);
        Closed();
        report(Lang.T("Contrôle du pack embarqué…","Checking embedded package…"));
        files.Clear();Resource(null,files);
        if(files.Count!=Seal.Count||Hash(files[Core])!=Stable)throw new IOException(Lang.T("Profil V2.5.0 invalide.","Invalid V2.5.0 profile."));
        files.Add(Native,null);
        foreach(string k in files.Keys)CheckPath(Target(k));
        CheckPath(store);CheckPath(pending);CheckPath(baseline);
        Directory.CreateDirectory(store);
        if(File.Exists(pending)){
            report(Lang.T("Récupération de l’opération interrompue…","Recovering interrupted operation…"));
            Apply(Read(pending),null);
            if(File.Exists(pendingNv))NvPreset.Set(int.Parse(File.ReadAllText(pendingNv)));
            File.Delete(pending);File.Delete(pendingNv);
            return;
        }
        if(!restore){
            Configure(scale,quality,afw);
            files[Preset]=Encoding.ASCII.GetBytes(preset+"\r\n");
        }
        report(Lang.T("Vérification et sauvegarde des fichiers actuels…","Checking and backing up existing files…"));
        var target=restore?Read(baseline):files.ToDictionary(x=>x.Key,x=>x.Value==null?"-":Hash(x.Value));
        var prior=File.Exists(baseline)&&!restore?Read(baseline):null;
        var old=Snapshot();
        if(!File.Exists(baseline))Save(baseline,old);
        else if(prior!=null&&prior.Count!=old.Count){
            foreach(var entry in old)prior.TryAdd(entry.Key,entry.Value);
            Save(baseline,prior);
        }
        bool nv=restore?File.Exists(initialNv):quality!=0;
        int previous=nv?NvPreset.Read():0;
        if(nv&&!File.Exists(initialNv))Write(initialNv,Encoding.ASCII.GetBytes(previous.ToString()));
        int desired=restore&&nv?int.Parse(File.ReadAllText(initialNv)):preset;
        if(nv)Write(pendingNv,Encoding.ASCII.GetBytes(previous.ToString()));
        else File.Delete(pendingNv);
        Save(pending,old);
        try{
            Apply(target,old);
            Closed();
            if(nv)NvPreset.Set(desired);
            File.Move(pending,Path.Combine(store,"avant-"+Guid.NewGuid().ToString("N")+".txt"));
        }catch{
            report(Lang.T("Annulation des modifications…","Rolling back changes…"));
            Apply(old,null);if(nv)NvPreset.Set(previous);File.Delete(pending);File.Delete(pendingNv);throw;
        }
        File.Delete(pendingNv);
        if(restore)File.Delete(initialNv);
        if(restore)File.Move(baseline,Path.Combine(store,"restaure-"+Guid.NewGuid().ToString("N")+".txt"));
    }
}

internal static class Lang
{
    static string FileName => Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"DyingLightVR-Portable","language.txt");
    public static bool English {get; private set;}
    public static string T(string fr,string en)=>English?en:fr;
    public static void Load(){
        try{English=File.ReadAllText(FileName).Trim()=="en";}
        catch(IOException){English=false;}
        catch(UnauthorizedAccessException){English=false;}
    }
    public static void Set(bool english,bool save){
        English=english;
        if(!save)return;
        try{
            Directory.CreateDirectory(Path.GetDirectoryName(FileName));
            File.WriteAllText(FileName,english?"en":"fr");
        }catch(IOException){}catch(UnauthorizedAccessException){}
    }
}
