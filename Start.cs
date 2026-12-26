using System;
using System.IO;
using System.Diagnostics;
using System.Reflection;
using System.Windows.Forms;
[assembly: AssemblyTitle("WavePilot")]
[assembly: AssemblyVersion("2.6.9.0")]
[assembly: AssemblyInformationalVersion("2.6.9")]
class Start {
    [STAThread] static int Main(string[] args) {
        string dir=AppDomain.CurrentDomain.BaseDirectory;
        try {
            string path=Path.Combine(dir,"runtime","pythonw.exe");
            string script=Path.Combine(dir,"WavePilot.pyw");
            if(!File.Exists(path) || !File.Exists(script))
                throw new IOException("Извлеките все файлы сборки в одну папку.");
            bool verify=args.Length==1 && args[0]=="--verify";
            var start=new ProcessStartInfo(path,"-B -I \""+script+"\""+(verify ? " --verify" : ""));
            start.UseShellExecute=false;
            start.WorkingDirectory=dir;
            using(var child=Process.Start(start)) {
                if(verify) {
                    if(!child.WaitForExit(30000)) { child.Kill(); return 1; }
                    return child.ExitCode;
                }
            }
            return 0;
        } catch(Exception e) {
            if(args.Length==0) MessageBox.Show(e.Message,"WavePilot");
            return 1;
        }
    }
}
