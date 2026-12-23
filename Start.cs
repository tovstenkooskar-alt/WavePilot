using System;
using System.IO;
using System.Diagnostics;
using System.Reflection;
using System.Windows.Forms;
[assembly: AssemblyTitle("WavePilot")]
[assembly: AssemblyVersion("1.1.0.0")]
class Start {
    [STAThread] static int Main(string[] args) {
        string dir=AppDomain.CurrentDomain.BaseDirectory;
        try {
            string path=Path.Combine(dir,"runtime","pythonw.exe");
            string script=Path.Combine(dir,"WavePilot.pyw");
            if(!File.Exists(path) || !File.Exists(script))
                throw new IOException("Извлеките все файлы сборки в одну папку.");
            if(args.Length==1 && args[0]=="--verify") return 0;
            var start=new ProcessStartInfo(path,"-B -I \""+script+"\"");
            start.UseShellExecute=false;
            start.WorkingDirectory=dir;
            Process.Start(start);
            return 0;
        } catch(Exception e) {
            if(args.Length==0) MessageBox.Show(e.Message,"WavePilot");
            return 1;
        }
    }
}
