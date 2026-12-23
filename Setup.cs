using System;
using System.IO;
using System.IO.Compression;
using System.Diagnostics;
using System.Reflection;
using System.Windows.Forms;
[assembly: AssemblyTitle("WavePilot Setup")]
[assembly: AssemblyVersion("1.1.0.0")]
class Setup {
    static void Unpack(string folder, bool dry) {
        string root=Path.GetFullPath(folder)+Path.DirectorySeparatorChar;
        using (var stream=Assembly.GetExecutingAssembly().GetManifestResourceStream("Payload"))
        using (var zip=new ZipArchive(stream,ZipArchiveMode.Read)) {
            if(zip.GetEntry("WavePilot.exe")==null || zip.GetEntry("runtime/pythonw.exe")==null)
                throw new IOException("Неполная сборка.");
            foreach(var item in zip.Entries) {
                string path=Path.GetFullPath(Path.Combine(root,item.FullName));
                if(!path.StartsWith(root,StringComparison.OrdinalIgnoreCase))
                    throw new IOException("Недопустимый путь.");
                if(dry) {
                    using(var s=item.Open()) s.CopyTo(Stream.Null);
                } else {
                    Directory.CreateDirectory(Path.GetDirectoryName(path));
                    item.ExtractToFile(path,false);
                }
            }
        }
    }
    [STAThread] static int Main(string[] args) {
        bool dry=args.Length==1 && args[0]=="--verify";
        string parent=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"Programs");
        string dir=Path.Combine(parent,"WavePilot 1.1");
        try {
            if(dry) { Unpack(dir,true); return 0; }
            if(Directory.Exists(dir)) {
                if(!File.Exists(Path.Combine(dir,"WavePilot.exe")))
                    throw new IOException("Папка уже существует. Проверьте её содержимое перед установкой.\n"+dir);
                if(MessageBox.Show("WavePilot 1.1 уже установлен. Открыть его?","WavePilot",MessageBoxButtons.YesNo)==DialogResult.Yes)
                    Process.Start(Path.Combine(dir,"WavePilot.exe"));
                return 0;
            }
            if(MessageBox.Show("Установить WavePilot 1.1 для текущего пользователя?\n\n"+dir+
               "\n\nЗакройте предыдущую версию перед запуском. Старые записи сохранятся. В меню «Пуск» появится ярлык WavePilot 1.1.",
               "WavePilot   /   Установка",MessageBoxButtons.OKCancel,MessageBoxIcon.Question)!=DialogResult.OK) return 0;
            Directory.CreateDirectory(parent);
            string tmp=Path.Combine(parent,"WavePilot-"+Guid.NewGuid().ToString("N"));
            Unpack(tmp,false);
            Directory.Move(tmp,dir);
            string exe=Path.Combine(dir,"WavePilot.exe");
            try {
                dynamic shell=Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell"));
                string menu=Environment.GetFolderPath(Environment.SpecialFolder.Programs);
                dynamic link=shell.CreateShortcut(Path.Combine(menu,"WavePilot 1.1.lnk"));
                link.TargetPath=exe;
                link.WorkingDirectory=dir;
                link.Description="WavePilot 1.1";
                link.Save();
            } catch {
                MessageBox.Show("Не удалось создать ярлык. Приложение установлено в папку\n"+dir,"WavePilot");
            }
            if(MessageBox.Show("Установка завершена. Открыть WavePilot?","WavePilot",MessageBoxButtons.YesNo)==DialogResult.Yes)
                Process.Start(exe);
            return 0;
        } catch(Exception e) {
            if(!dry) MessageBox.Show(e.Message,"WavePilot");
            return 1;
        }
    }
}
