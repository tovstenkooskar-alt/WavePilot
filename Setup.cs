using System;
using System.IO;
using System.IO.Compression;
using System.Diagnostics;
using System.Reflection;
using System.Windows.Forms;
[assembly: AssemblyTitle("WavePilot Setup")]
[assembly: AssemblyVersion("4.3.0.0")]
[assembly: AssemblyInformationalVersion("4.3.0")]
class Setup {
    static readonly string AppName="WavePilot "+typeof(Setup).Assembly.GetName().Version.ToString(3);
    static void Unpack(string folder, bool dry) {
        string root=Path.GetFullPath(folder)+Path.DirectorySeparatorChar;
        using (var stream=Assembly.GetExecutingAssembly().GetManifestResourceStream("Payload"))
        using (var zip=new ZipArchive(stream,ZipArchiveMode.Read)) {
            foreach(string required in new[]{"WavePilot.exe","Qt6Core.dll","Qt6Widgets.dll","Qt6Gui.dll","platforms/qwindows.dll","compat/WavePilot.exe","compat/runtime/pythonw.exe","compat/runtime/python315.zip","compat/WavePilot.pyw","onnxruntime.dll"})
                if(zip.GetEntry(required)==null)
                    throw new IOException("Неполная сборка. Отсутствует "+required);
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
        string dir=Path.Combine(parent,AppName);
        try {
            if(dry) { Unpack(dir,true); return 0; }
            if(Directory.Exists(dir)) {
                if(!File.Exists(Path.Combine(dir,"WavePilot.exe")))
                    throw new IOException("Папка уже существует. Проверьте её содержимое перед установкой.\n"+dir);
                if(MessageBox.Show(AppName+" уже установлен. Открыть его?","WavePilot",MessageBoxButtons.YesNo)==DialogResult.Yes)
                    Process.Start(Path.Combine(dir,"WavePilot.exe"));
                return 0;
            }
            if(MessageBox.Show("Установить "+AppName+" для текущего пользователя?\n\n"+dir+
               "\n\nВерсия 3.0.0 и старые записи сохранятся. Закройте 3.0.0 перед запуском автопрохода. В меню «Пуск» появится ярлык "+AppName+".",
               "WavePilot   /   Установка",MessageBoxButtons.OKCancel,MessageBoxIcon.Question)!=DialogResult.OK) return 0;
            Directory.CreateDirectory(parent);
            string tmp=Path.Combine(parent,"WavePilot-"+Guid.NewGuid().ToString("N"));
            Unpack(tmp,false);
            Directory.Move(tmp,dir);
            string exe=Path.Combine(dir,"WavePilot.exe");
            try {
                dynamic shell=Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell"));
                string menu=Environment.GetFolderPath(Environment.SpecialFolder.Programs);
                dynamic link=shell.CreateShortcut(Path.Combine(menu,AppName+".lnk"));
                link.TargetPath=exe;
                link.WorkingDirectory=dir;
                link.Description=AppName;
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
