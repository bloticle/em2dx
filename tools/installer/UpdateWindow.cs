using System;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Input;
using System.Windows.Threading;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Threading.Tasks;

internal sealed class UpdateWindow : Window {
    readonly Image heading = new Image {Height=40,Margin=new Thickness(0,6,0,12)};
    readonly TextBlock detail=new TextBlock {FontSize=16,Foreground=Brushes.White,HorizontalAlignment=HorizontalAlignment.Center};
    readonly StackPanel choices=new StackPanel {Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Center};
    readonly ProgressBar progress=new ProgressBar {Width=320,Height=12,Margin=new Thickness(0,25,0,25),
        Foreground=Brushes.DeepSkyBlue,Background=Brushes.MidnightBlue,BorderThickness=new Thickness(0)};
    readonly Button accept,skip;
    bool busy;
    internal bool staged;
    static BitmapImage Art(string name) {
        using(var stream=typeof(UpdateWindow).Assembly.GetManifestResourceStream(name)) {
            var img=new BitmapImage();
            img.BeginInit();img.CacheOption=BitmapCacheOption.OnLoad;img.StreamSource=stream;img.EndInit();
            img.Freeze();return img;
        }
    }
    static Button Choice(string text) {
        var layer=new Grid();
        layer.Children.Add(new Image {Source=Art("brush"),Stretch=Stretch.Fill});
        layer.Children.Add(new Image {Source=Art(text),Height=26,MaxWidth=155});
        var b=new Button {Width=206,Height=62,Content=layer,Padding=new Thickness(0),BorderThickness=new Thickness(0),
            Cursor=Cursors.Hand,Background=Brushes.Transparent,HorizontalContentAlignment=HorizontalAlignment.Stretch,
            VerticalContentAlignment=VerticalAlignment.Stretch,Template=new ControlTemplate(typeof(Button)){
                VisualTree=new FrameworkElementFactory(typeof(ContentPresenter))}};
        Action refresh=()=>b.Opacity=b.IsMouseOver||b.IsKeyboardFocused?1:0.65;
        b.MouseEnter+=delegate{refresh();};b.MouseLeave+=delegate{refresh();};
        b.GotKeyboardFocus+=delegate{refresh();};b.LostKeyboardFocus+=delegate{refresh();};
        refresh();return b;
    }
    internal UpdateWindow() {
        Title="EM2DX";Width=520;SizeToContent=SizeToContent.Height;WindowStartupLocation=WindowStartupLocation.CenterScreen;
        WindowStyle=WindowStyle.None;ResizeMode=ResizeMode.NoResize;AllowsTransparency=true;Background=Brushes.Transparent;
        var stack=new StackPanel {Margin=new Thickness(32,22,32,24)};
        Content=new Border {CornerRadius=new CornerRadius(24),Background=new RadialGradientBrush(
            Color.FromRgb(24,64,88),Color.FromRgb(5,16,32)),Child=stack};
        stack.Children.Add(new Image {Source=Art("logo"),Height=130});
        stack.Children.Add(heading);stack.Children.Add(detail);
        stack.Children.Add(choices);stack.Children.Add(progress);
        accept=Choice("now");skip=Choice("later");
        choices.Children.Add(accept);choices.Children.Add(skip);choices.Margin=new Thickness(0,12,0,0);
        Closing+=(s,e)=>e.Cancel=busy;
        skip.Click+=delegate{Close();};
        PreviewKeyDown+=(s,e)=>{
            if(busy)return;
            if(e.Key==Key.Left || e.Key==Key.Right) {if(accept.IsKeyboardFocused)skip.Focus();else accept.Focus();e.Handled=true;}
            if(e.Key==Key.Escape)Close();
        };
    }
    internal void Status(string art,string text,int value) {
        if(!Dispatcher.CheckAccess()) {Dispatcher.Invoke(()=>Status(art,text,value));return;}
        if(heading.Tag as string!=art){heading.Source=Art(art);heading.Tag=art;}
        detail.Text=text;
        choices.Visibility=busy?Visibility.Collapsed:Visibility.Visible;
        progress.Visibility=busy?Visibility.Visible:Visibility.Collapsed;
        progress.IsIndeterminate=value<0;
        if(value>=0)progress.Value=value;
    }
    [StructLayout(LayoutKind.Sequential)]
    struct Pad { public uint packet; public ushort buttons; public byte l,r; public short x,y,u,v; }
    [DllImport("xinput1_4.dll")] static extern int XInputGetState(uint index,out Pad state);
    internal bool Offer(string version,Action<UpdateWindow> download) {
        Status("title",version+"   ·   The game will restart.",0);
        var timer=new DispatcherTimer {Interval=TimeSpan.FromMilliseconds(50)};
        int previous=65535;
        timer.Tick+=delegate {
            if(busy || !IsActive)return;
            Pad pad;
            if(XInputGetState(0,out pad)!=0)return;
            int pressed=pad.buttons & ~previous; previous=pad.buttons;
            if((pressed&12)!=0){if(accept.IsKeyboardFocused)skip.Focus();else accept.Focus();}
            if((pressed&8192)!=0)Close();
            else if((pressed&4096)!=0)(skip.IsKeyboardFocused?skip:accept).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        };
        accept.Click+=async delegate {
            if(busy)return;
            busy=true;Status("get","",0);
            try {
                await Task.Run(()=>download(this));
                staged=true;busy=false;Close();
            } catch(Exception) {
                busy=false;Status("error","Check your connection and try again.",0);
                ((Image)((Grid)accept.Content).Children[1]).Source=Art("retry");
                accept.Focus();
            }
        };
        Loaded+=delegate{Activate();accept.Focus();timer.Start();};
        Topmost=true;ShowDialog();timer.Stop();return staged;
    }
    internal int Apply(Action<UpdateWindow> install) {
        int result=1;
        busy=true;Status("apply","Waiting for the game to close…",-1);
        Loaded+=async delegate {
            try {await Task.Run(()=>install(this));result=0;}
            catch(Exception e){MessageBox.Show(this,e.Message,"EM2DX",MessageBoxButton.OK,MessageBoxImage.Warning);}
            busy=false;Close();
        };
        ShowDialog();return result;
    }
}
