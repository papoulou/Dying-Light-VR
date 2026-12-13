using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Input;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Platform.Storage;
using Avalonia.Themes.Fluent;
using Avalonia.Threading;
using System.Diagnostics;
using System.Globalization;

namespace Harran;

sealed class App : Application
{
    [STAThread]
    public static void Main(string[] args)
    {
        string instance = args.Contains("--preview") ? @"Local\DLVRPreview-" + Environment.ProcessId : @"Local\DyingLightVRPortable21";
        using var mutex = new Mutex(true, instance, out bool first);
        if (!first) return;
        AppBuilder.Configure<App>().UseWin32().UseSkia().UseHarfBuzz().StartWithClassicDesktopLifetime(args);
    }

    public override void Initialize()
    {
        RequestedThemeVariant = Avalonia.Styling.ThemeVariant.Dark;
        Styles.Add(new FluentTheme());
    }

    public override void OnFrameworkInitializationCompleted()
    {
        if (ApplicationLifetime is IClassicDesktopStyleApplicationLifetime desktop)
        {
            desktop.MainWindow = new MainWindow(desktop.Args?.Contains("--preview") == true);
        }
        base.OnFrameworkInitializationCompleted();
    }
}

public partial class MainWindow : Window
{
    readonly string docs = Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments);
    Deploy game;
    bool ready, loading, afw, originalAfw, busy;
    int originalPreset;
    bool driverMismatch;
    int scale, originalScale, originalQuality;
    Func<Task> command;
    bool Pending => game != null && File.Exists(game.pending);
    bool Changed => (Quality.SelectedIndex>0 && (driverMismatch || originalPreset != Preset.SelectedIndex)) || afw != originalAfw || originalQuality != Quality.SelectedIndex || scale != originalScale;
    static IBrush ColorOf(string hex) => Brush.Parse(hex);
    public MainWindow() : this(false) {}
    public MainWindow(bool preview)
    {
        InitializeComponent();
        Preset.ItemsSource=new[]{"K","M"};
        Preset.SelectionChanged+=(_,_)=>Refresh();
        Lang.Load();
        if(preview)Lang.Set(Environment.GetCommandLineArgs().Contains("--en"),false);
        UpdateLanguage();
        French.Click+=(_,_)=>SwitchLanguage(false);
        English.Click+=(_,_)=>SwitchLanguage(true);
        Quality.SelectionChanged += (_,_)=>Refresh();
        Less.Click += (_,_)=>{scale=Math.Max(25,scale-5);Refresh();};
        More.Click += (_,_)=>{scale=Math.Min(200,scale+5);Refresh();};
        Afw.Click += (_,_)=>{afw=!afw;Refresh();};
        Quit.Click += (_,_)=>Close();
        Min.Click += (_,_)=>WindowState=WindowState.Minimized;
        Closing += (_,e)=>e.Cancel=busy;
        Cancel.Click += (_,_)=>Dismiss();
        KeyDown += (_,e)=>{if(e.Key==Key.Escape && Shade.IsVisible && !busy)Dismiss();};
        Confirm.Click += async (_,_)=>{
            var action=command;
            command=null;
            if(action!=null)await Safe(action);
        };
        Detect.Click += (_,_)=>{Dismiss();Locate();};
        Browse.Click += async (_,_)=>await Safe(Pick);
        OpenFolder.Click += async (_,_)=>await Safe(()=>Start(game.root));
        About.Click += (_,_)=>Dialog("Dying Light VR  /  2.5.0",Lang.T("Mod de bymodify-ux v1.1 • GPL v3\nDXVK 3.2.1 • Deux passes SMAA spatial ou DLSS K/M • Biais −1\nFiltrage 16× • Bloom et miroir désactivés.\n\nProfil Steam pour NVIDIA RTX avec OpenXR. Connectez votre casque avant de lancer le jeu. Ce pack ne contient ni OFXR ni génération d’images.","Mod by bymodify-ux v1.1 • GPL v3\nDXVK 3.2.1 • Two spatial SMAA passes or DLSS K/M • Bias −1\n16× filtering • Bloom and desktop mirror off.\n\nSteam profile for NVIDIA RTX and OpenXR. Connect your headset before starting the game. This package does not include OFXR or frame generation."));
        Tools.Click += (_,_)=>Dialog(Lang.T("Outils du lanceur","Launcher tools"), Lang.T("Les sauvegardes sont conservées dans le dossier .dlvr-portable-22 du jeu.","Backups are stored in the .dlvr-portable-22 folder inside the game directory."),tools:true);
        Redist.Click += (_,_)=>Dialog("Microsoft Visual C++ x64",Lang.T("Ouvrir l’installateur Microsoft intégré au pack ? Windows peut demander votre autorisation.","Open the bundled Microsoft installer? Windows may ask for permission."),async ()=>{
            var temp=Directory.CreateTempSubdirectory("DLVR-");
            string file=Path.Combine(temp.FullName,"vc_redist.x64.exe");
            await File.WriteAllBytesAsync(file,await Task.Run(()=>Deploy.Resource("@vc",null)));
            await Start(file);
            Dismiss();
        });
        Restore.Click += (_,_)=>Ask(true);
        Install.Click += (_,_)=>Ask(false);
        Primary.Click += async (_,_)=>await Safe(async ()=>{
            if(game==null){await Pick();return;}
            if(Pending||!ready||Changed){if(!Pending&&!ready&&Quality.SelectedIndex==0&&game.CleanInstall())await InstallProfile(false,false);else Ask(false);return;}
            if(!Ready()) {LoadGame(game.root);return;}
            if(NeuralStatus()==1){
                Dialog(Lang.T("NeuralRenderingVR est activé","NeuralRenderingVR is enabled"),Lang.T("Ce traitement externe peut ralentir la VR. Pour reproduire le profil fluide, désactivez son option DLSS dans NeuralRenderingVR. Le launcher ne change aucun réglage global.\n\nContinuer avec le réglage actuel ?","This external processing can slow down VR. To use the recommended profile, turn off the DLSS option in NeuralRenderingVR. The launcher leaves global settings unchanged.\n\nContinue with the current setting?"),async ()=>{Dismiss(); await Start("steam://rungameid/239140");});
                return;
            }
            await Start("steam://rungameid/239140");
        });
        Activated += (_,_)=>ShowNeural();
        Opened += async (_,_)=>{
            if(!preview && Screens.ScreenFromWindow(this) is {} display){
                double ratio=Math.Min(1,Math.Min((display.WorkingArea.Width-24)/(1120*display.Scaling),(display.WorkingArea.Height-24)/(700*display.Scaling)));
                if(ratio<1){
                    Width=1120*ratio;Height=700*ratio;
                    Position=new PixelPoint(display.WorkingArea.X+(int)((display.WorkingArea.Width-Width*display.Scaling)/2),display.WorkingArea.Y+(int)((display.WorkingArea.Height-Height*display.Scaling)/2));
                }
            }
            Locate();
            if(preview){
                var old=Quality.SelectedIndex;
                var expected=Lang.English;
                SwitchLanguage(!expected); SwitchLanguage(expected);
                if(Quality.SelectedIndex!=old || Lang.English!=expected)throw new InvalidOperationException();
                File.WriteAllText("verification.txt",ActionText.Text+" / "+Quality.SelectedItem+" / "+State.Text);
                var files=new Dictionary<string,byte[]>();
                Deploy.Resource(null, files);
                if(files.Count!=Seal.Count || Deploy.Hash(files[Deploy.Core])!=Deploy.Stable)throw new IOException(Lang.T("Pack endommagé","Damaged package"));
                await Task.Delay(650);
                using var bitmap=new RenderTargetBitmap(new PixelSize(1120,700),new Vector(96,96));
                bitmap.Render((Control)Content);
                bitmap.Save("apercu.png",PngBitmapEncoderOptions.Default);
                Close();
            }
        };
        if(preview){Opacity=0;ShowInTaskbar=false;}
    }
    void SwitchLanguage(bool english)
    {
        if(busy||loading||Lang.English==english)return;
        Lang.Set(english,!Environment.GetCommandLineArgs().Contains("--preview"));
        UpdateLanguage();
        Refresh();
    }
    void UpdateLanguage()
    {
        bool previous=loading;
        loading=true;
        int selected=Quality.SelectedIndex;
        Quality.ItemsSource = new[]{"SMAA ×2",Lang.T("DLSS Qualité","DLSS Quality"),Lang.T("DLSS Équilibré","DLSS Balanced"),"DLSS Performance","DLSS Ultra perf."};
        Quality.SelectedIndex=selected;
        French.Background=ColorOf(Lang.English?"#161616":"#FF762A");
        English.Background=ColorOf(Lang.English?"#FF762A":"#161616");
        French.Foreground=ColorOf(Lang.English?"#FFFFFF":"#151515");
        English.Foreground=ColorOf(Lang.English?"#151515":"#FFFFFF");
        if(game==null)Folder.Text=Lang.T("Choisissez DyingLightGame.exe","Choose DyingLightGame.exe");
        ToolTip.SetTip(Min,Lang.T("Réduire","Minimize"));
        ToolTip.SetTip(Quit,Lang.T("Fermer","Close"));
        Caption6.Text=Lang.T("Anticrénelage","Anti-aliasing");
        Caption7.Text=Lang.T("Résolution","Resolution");
        ToolTip.SetTip(Caption7,Lang.T("Échelle du rendu par œil","Render scale per eye"));
        ToolTip.SetTip(Less,Lang.T("Réduire de 5 points","Decrease by 5 points"));
        ToolTip.SetTip(More,Lang.T("Augmenter de 5 points","Increase by 5 points"));
        BaseLabel.Text=Lang.T("MOD DE BASE","BASE MOD");
        Caption13.Text=Lang.T("OPENXR   /   STÉRÉO   /   V2.5.0","OPENXR   /   STEREO   /   V2.5.0");
        ToolTip.SetTip(Preset,Lang.T("Mod et profil NVIDIA de Dying Light","Mod and NVIDIA profile for Dying Light"));
        Caption16.Text=Lang.T("Alternance des yeux","Alternate eye rendering");
        ToolTip.SetTip(Afw,Lang.T("Reconstruire la vue opposée à chaque image","Reconstruct the other view on each frame"));
        Caption20.Text=Lang.T("Outils","Tools");
        Caption21.Text=Lang.T("INSTALLATION STEAM","STEAM INSTALLATION");
        Browse.Content=Lang.T("Parcourir…","Browse…");
        OpenFolder.Content=Lang.T("Ouvrir le dossier","Open folder");
        Detect.Content=Lang.T("Détecter le jeu dans Steam","Find game on Steam");
        Restore.Content=Lang.T("Restaurer la sauvegarde initiale","Restore original backup");
        Redist.Content=Lang.T("Installer Microsoft Visual C++ x64","Install Microsoft Visual C++ x64");
        About.Content=Lang.T("À propos du mod","About the mod");
        Confirm.Content=Lang.T("Confirmer","Confirm");
        loading=previous;
    }
    void Drag(object sender,PointerPressedEventArgs e)
    {
        if(e.GetCurrentPoint(this).Properties.IsLeftButtonPressed) BeginMoveDrag(e);
    }
    static Task Start(string path)
    {
        Process.Start(new ProcessStartInfo(path){UseShellExecute=true});
        return Task.CompletedTask;
    }
    async Task Safe(Func<Task> action)
    {
        try{await action();}
        catch(Exception e){Dialog(Lang.T("Opération impossible","Operation failed"),e.Message);}
    }
    void Locate()
    {
        try{LoadGame(Deploy.Find());}
        catch(Exception e){LoadGame("");Dialog(Lang.T("Détection Steam","Steam detection"),e.Message);}
    }
    async Task Pick()
    {
        var result=await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions{
            Title=Lang.T("Choisir DyingLightGame.exe","Select DyingLightGame.exe"),AllowMultiple=false,
            FileTypeFilter=new[]{new FilePickerFileType("Dying Light"){Patterns=new[]{"DyingLightGame.exe"}}}
        });
        if(result.FirstOrDefault()?.TryGetLocalPath() is not string path)return;
        var folder=Path.GetDirectoryName(path);
        if(!Deploy.Valid(folder))throw new IOException(Lang.T("Sélectionnez le dossier Steam de Dying Light.","Select the Dying Light Steam folder."));
        LoadGame(folder);
    }
    bool Ready()=>game!=null && !Pending && Deploy.Digest(game.Target(Deploy.Core))==Deploy.Stable
        && Deploy.Digest(game.Target("xinput1_3.dll"))=="fdb388ff2de8a01f1ed0db91c0f85324d05e0d294ada898e51f02f9e16fd1341"
        && Deploy.Digest(game.Target("DW/Data3.pak"))=="13d6db08e7811c5b098a113ad4aaf60ebe205ead6d101d126f57b559bfcadb44"
        && Deploy.Digest(game.Target("dlvr/dxvk/ngx/dlvr_lab.dll"))=="5e66f36f0fe249f41f06ac8f8ec2a5ad5cca61e8c4c13f85654b9ecf61ffa6e0"
        && Deploy.Base12.All(x=>Deploy.Digest(game.Target(x.Key))==x.Value)
        && new[]{"dlvr/dxvk/d3d11.dll","dlvr/dxvk/dxgi.dll","dlvr/dxvk/ngx/DLVR.json","dlvr/dxvk/ngx/dlvr_lab.dll","dlvr/dlss_mip_bias.txt","dlvr/fxaa_strength.txt","xinput1_3.dll","DW/Data3.pak","nvngx_dlss.dll",Deploy.Config}.All(k=>File.Exists(game.Target(k))) && File.Exists(game.video);
    void LoadGame(string path)
    {
        loading=true;
        try{
            game=Deploy.Valid(path)?new Deploy(path,docs):null;
            ready=Ready();
            scale=90;afw=false;int quality=0;
            if(game!=null){
                if(File.Exists(game.Target(Deploy.Config))){
                    string t=File.ReadAllText(game.Target(Deploy.Config));
                    if(double.TryParse(Deploy.Get(t,"render_scale","0.9"),NumberStyles.Float,CultureInfo.InvariantCulture,out double val))
                        scale=Math.Clamp((int)Math.Round(val*100),25,200);
                    afw=false;
                }
                if(!File.Exists(game.Target(Deploy.Native)) && File.Exists(game.Target(Deploy.Quality)) && int.TryParse(File.ReadAllText(game.Target(Deploy.Quality)),out int q) && q>=1 && q<=4)quality=q;
            }
            originalPreset=0;
            driverMismatch=false;
            if(game!=null){
                var pathPreset=game.Target(Deploy.Preset);
                string id=File.Exists(pathPreset)?File.ReadAllText(pathPreset).Trim():"";
                originalPreset=id=="13"?1:0;
                if(ready){
                    try{
                        int driver=NvPreset.Read();
                        driverMismatch=(id!="11" && id!="13") || (driver!=-1 && driver!=(originalPreset==1?13:11));
                    }catch{driverMismatch=true;}
                }
            }
            Preset.SelectedIndex=originalPreset;
            originalAfw=afw;originalScale=scale;originalQuality=quality;
            Quality.SelectedIndex=ready && File.Exists(game.Target(Deploy.Method)) && File.ReadAllText(game.Target(Deploy.Method)).Trim()=="dlss" && !File.Exists(game.Target(Deploy.Native))?quality:0;
            if(ready && (!File.Exists(game.Target(Deploy.Method)) ||
               File.ReadAllText(game.Target(Deploy.Method)).Trim()!=(quality==0?"none":"dlss") ||
               (quality==0 && (!File.Exists(game.Target(Deploy.Native))||File.ReadAllText(game.Target(Deploy.Native)).Trim()!="smaa2"))))
                originalQuality=-1;
            Folder.Text=game?.root??Lang.T("Choisissez DyingLightGame.exe","Choose DyingLightGame.exe");
            ToolTip.SetTip(Folder,Folder.Text);
        }finally{loading=false;Refresh();}
    }
    static int NeuralStatus(){
        try{
            string ini=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"NeuralRenderingVR","config.ini");
            if(!File.Exists(ini))return -1;
            bool general=false;
            foreach(string raw in File.ReadLines(ini)){
                string line=raw.Split(';')[0].Trim();
                if(line.StartsWith("["))general=line.Equals("[general]",StringComparison.OrdinalIgnoreCase);
                if(!general)continue;
                string[] kv=line.Split('=',2);
                if(kv.Length==2&&kv[0].Trim().Equals("enabled",StringComparison.OrdinalIgnoreCase))
                    return kv[1].Trim() switch {"0"=>0,"1"=>1,_=>-2};
            }
        }catch{}
        return -2;
    }
    void ShowNeural(){
        int n=NeuralStatus();
        Neural.Text=n switch {0=>"NEURALRENDERINGVR   /   OFF",1=>"NEURALRENDERINGVR   /   ON",-1=>Lang.T("RÉGLAGES VR","VR SETTINGS"),_=>Lang.T("NEURALRENDERINGVR   /   INCONNU","NEURALRENDERINGVR   /   UNKNOWN")};
        Neural.Foreground=ColorOf(n==0?"#95E4AC":n==1?"#FF853D":"#DADADA");
        ToolTip.SetTip(Neural,Lang.T("État global lu dans config.ini. Le DLSS du mod se règle séparément.","Global setting read from config.ini. The mod’s DLSS option is separate."));
        return;
    }
    void Refresh()
    {
        if(loading)return;
        ShowNeural();
        bool play=ready&&!Changed&&!Pending;
        State.Text=game==null?Lang.T("Jeu non détecté","Game not found"):Pending?Lang.T("Restauration en attente","Recovery pending"):!ready?Lang.T("Mod prêt à installer","Mod ready to install"):Changed?Lang.T("Réglages modifiés","Settings changed"):Lang.T("Mod installé  •  Prêt à jouer","Mod installed  •  Ready to play");
        Dot.Fill=ColorOf(play?"#95E4AC":"#FF853D");
        ActionText.Text=game==null?Lang.T("PARCOURIR","BROWSE"):Pending?Lang.T("RÉCUPÉRER","RECOVER"):!ready?Lang.T("INSTALLER","INSTALL"):Changed?Lang.T("APPLIQUER","APPLY"):Lang.T("JOUER EN VR","PLAY IN VR");
        PlayMark.Data=Geometry.Parse(play?"M0,0 L0,24 L20,12 Z":"M8 0H13V13H21L10.5 24L0 13H8Z");
        ScaleText.Text=scale+" %";
        AfwLabel.Text=afw?Lang.T("Activé","Enabled"):Lang.T("Désactivé","Disabled");
        Track.Background=ColorOf(afw?"#E7641E":"#5A5D60");
        Thumb.HorizontalAlignment=afw?Avalonia.Layout.HorizontalAlignment.Right:Avalonia.Layout.HorizontalAlignment.Left;
        Install.Content=Changed?Lang.T("Appliquer","Apply"):Lang.T("Réinstaller","Reinstall");
        Install.IsEnabled=game!=null&&!Pending&&ready;
        Afw.IsEnabled=false;Quality.IsEnabled=game!=null&&!Pending;
        Preset.IsEnabled=Quality.IsEnabled&&Quality.SelectedIndex>0;
        Preset.IsVisible=Quality.SelectedIndex>0;
        PresetLabel.Text=Quality.SelectedIndex>0?Lang.T("Preset DLSS","DLSS preset"):Lang.T("Miroir PC    /    OFF","PC mirror    /    OFF");
        Grid.SetColumnSpan(PresetLabel,Quality.SelectedIndex>0?1:2);
        Less.IsEnabled=Quality.IsEnabled&&scale>25;More.IsEnabled=Quality.IsEnabled&&scale<200;
        Restore.IsEnabled=game!=null&&File.Exists(game.baseline)&&!Pending;
        OpenFolder.IsEnabled=game!=null;
    }
    void Dialog(string title,string text,Func<Task> action=null,bool tools=false)
    {
        Heading.Text=title;Message.Text=text;Options.IsVisible=tools;
        command=action;Confirm.IsVisible=action!=null;
        Progress.IsVisible=busy;Cancel.IsVisible=!busy;
        Cancel.Content=action==null?Lang.T("Fermer","Close"):Lang.T("Annuler","Cancel");
        Shade.IsVisible=true;
        ((Grid)Shade.Parent).Children.Where(c=>c!=Shade).ToList().ForEach(c=>c.IsEnabled=false);
        Cancel.Focus();
    }
    void Dismiss()
    {
        if(busy)return;
        Shade.IsVisible=false;command=null;
        foreach(var c in ((Grid)Shade.Parent).Children)c.IsEnabled=true;
        Refresh();
    }
    void Ask(bool restore)
    {
        bool recovery=Pending;
        string text=recovery?Lang.T("Rétablir les fichiers de l’opération interrompue ?","Recover files from the interrupted operation?"):restore?
            Lang.T("Rétablir les fichiers présents avant la première installation ? Les réglages actuels seront archivés.","Restore the files from before the first installation? Your current settings will be archived."):
            Lang.T("Les fichiers du jeu concernés, y compris DW\\Data3.pak et video.scr, seront sauvegardés avant le déploiement. Les autres mods qui les utilisent peuvent être remplacés.\n\n","Affected game files, including DW\\Data3.pak and video.scr, will be backed up before installation. Other mods using these files may be overwritten.\n\n")+game.root;
        int preset=Preset.SelectedIndex==1?13:11;
        if(!recovery&&!restore&&Quality.SelectedIndex==0)text=Lang.T("Deux passes SMAA spatial par œil, sans historique temporel. Le profil NVIDIA reste inchangé.\n\n","Two spatial SMAA passes per eye with no temporal history. The NVIDIA profile will stay unchanged.\n\n")+text;
        else if(!recovery&&!restore)text=Lang.T("Preset DLSS ","DLSS preset ")+(preset==13?"M":"K")+Lang.T(" pour le mod et le profil NVIDIA de Dying Light.\n\n"," for the mod and the Dying Light NVIDIA profile.\n\n")+text;
        if(restore&&File.Exists(Path.Combine(game.store,"nv-initial.txt")))text+=Lang.T("\nLe preset NVIDIA sauvegardé sera également restauré.","\nThe saved NVIDIA preset will also be restored.");
        Dialog(recovery?Lang.T("Récupération","Recovery"):restore?Lang.T("Restaurer le profil initial","Restore original profile"):Lang.T("Appliquer le profil VR","Apply VR profile"),text,()=>InstallProfile(restore,recovery));
    }
    async Task InstallProfile(bool restore,bool recovery)
    {
            int preset=Preset.SelectedIndex==1?13:11;
            busy=true;
            Dialog(Lang.T("Déploiement","Installing"),Lang.T("Vérification du profil…","Checking profile…"));
            int q=Quality.SelectedIndex;
            var progress=new Progress<string>(s=>{if(busy)Message.Text=s;});
            game.report=((IProgress<string>)progress).Report;
            try{await Task.Run(()=>game.Run(restore,scale,q,afw,preset));}
            finally{busy=false;LoadGame(game.root);}
            Dialog(Lang.T("Opération terminée","Operation complete"),recovery?Lang.T("Les fichiers précédents ont été récupérés.","Previous files recovered."):restore?Lang.T("Sauvegarde restaurée.","Backup restored."):Lang.T("Profil installé et vérifié. Connectez votre casque et cliquez sur Jouer en VR.","Profile installed and verified. Connect your headset and select Play in VR."));
    }
}
