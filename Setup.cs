using System;
using System.IO;
using System.IO.Compression;
using System.Diagnostics;
using System.Reflection;
using System.Windows.Forms;
using System.Drawing;
using System.ComponentModel;
using System.Collections.Generic;
[assembly: AssemblyTitle("WavePilot Setup")]
[assembly: AssemblyVersion("5.0.0.202")]
[assembly: AssemblyInformationalVersion("5.0.0-rc.20.2")]
class Setup {
    static readonly string AppName="WavePilot 5.0 RC 20.2";
    static readonly string DefaultDir=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"Programs",AppName);
    static string Destination(string input) {
        string s=Environment.ExpandEnvironmentVariables(input.Trim().Trim('"')).Replace('/','\\');
        if(s.Length<3||!Char.IsLetter(s[0])||s[1]!=':'||s[2]!='\\'||s.IndexOf(':',2)>=0)
            throw new IOException(@"Введите полный путь, например D:\Игры\"+AppName);
        string root=Path.GetPathRoot(s);
        foreach(string part in s.Substring(3).Split('\\'))
            if(part.EndsWith(".")||part.EndsWith(" ")||part.IndexOfAny(Path.GetInvalidFileNameChars())>=0)
                throw new IOException("Проверьте название папки и символы в пути.");
        string folder=Path.GetFullPath(s);
        return folder.Length==root.Length?Path.Combine(root,AppName):folder.TrimEnd('\\');
    }
    static string Chosen(string path){
        string dir=Destination(path);
        if(Directory.Exists(dir)&&Directory.GetFileSystemEntries(dir).Length>0&&
           !String.Equals(Path.GetFileName(dir),AppName,StringComparison.OrdinalIgnoreCase))
            return Path.Combine(dir,AppName);
        return dir;
    }
    static void Unpack(string folder,bool dry,bool local){
        string root=Destination(folder);
        string prefix=root+"\\";
        var files=new Stack<string>();
        var dirs=new Stack<string>();
        Action<string> ensure=null;
        ensure=delegate(string dir){
            if(Directory.Exists(dir))return;
            if(dir!=root)ensure(Path.GetDirectoryName(dir));
            Directory.CreateDirectory(dir);
            dirs.Push(dir);
        };
        try {
            using(var stream=Assembly.GetExecutingAssembly().GetManifestResourceStream("Payload"))
            using(var zip=new ZipArchive(stream,ZipArchiveMode.Read)){
                foreach(string required in new[]{"WavePilot.exe","Qt6Core.dll","Qt6Widgets.dll","Qt6Gui.dll","platforms/qwindows.dll","compat/WavePilot.exe","compat/runtime/pythonw.exe","compat/runtime/python315.zip","compat/WavePilot.pyw","onnxruntime.dll"})
                    if(zip.GetEntry(required)==null)throw new IOException("Неполная сборка. Отсутствует "+required);
                long bytes=0;
                foreach(var item in zip.Entries){
                    string path=Path.GetFullPath(Path.Combine(prefix,item.FullName));
                    if(!path.StartsWith(prefix,StringComparison.OrdinalIgnoreCase))throw new IOException("Недопустимый путь.");
                    if(path.Length>=258)throw new IOException("Слишком длинный путь. Выберите папку ближе к корню диска.");
                    bytes+=item.Length;
                    if(dry)using(var s=item.Open())s.CopyTo(Stream.Null);
                }
                if(dry)return;
                if(File.Exists(root))throw new IOException("По этому пути уже есть файл. Выберите другую папку.");
                if(Directory.Exists(root)&&Directory.GetFileSystemEntries(root).Length>0)
                    throw new IOException("Папка уже занята. Выберите пустую или новую папку. Существующие файлы сохранены.");
                var drive=new DriveInfo(Path.GetPathRoot(root));
                if(!drive.IsReady)throw new IOException("Выбранный диск недоступен.");
                if(drive.AvailableFreeSpace<bytes+16L*1024*1024)throw new IOException("На диске недостаточно места для установки.");
                ensure(root);
                foreach(var item in zip.Entries){
                    string path=Path.GetFullPath(Path.Combine(prefix,item.FullName));
                    ensure(Path.GetDirectoryName(path));
                    using(var output=new FileStream(path,FileMode.CreateNew,FileAccess.Write,FileShare.None)){
                        files.Push(path);
                        using(var source=item.Open())source.CopyTo(output);
                        if(output.Length!=item.Length)throw new IOException("Не удалось распаковать "+item.FullName);
                    }
                }
                if(local){
                    ensure(Path.Combine(root,"Data"));
                    const string lessons="teacher-endless-v1.txt";
                    var parent=Directory.GetParent(root);
                    if(parent!=null){
                        string old=Path.Combine(parent.FullName,"WavePilot 5.0 RC 20.1","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 5.0 RC 20","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 5.0 RC 18","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 5.0 RC 17","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 5.0 RC 16","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 5.0 RC 15","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 5.0 RC 14","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 5.0 RC 13 (build 3)","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 5.0 RC 13 (build 2)","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 5.0 RC 13","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 5.0 RC 12","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 5.0 RC 11","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 5.0 RC 10","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 5.0 RC 9","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 5.0 RC 8","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 5.0 RC 7","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 5.0 RC 6","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 5.0 RC 5","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 5.0 RC 4","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 5.0 RC 3","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 5.0 RC 2","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 5.0 RC 1","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 4.9.7","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 4.9.6","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 4.9.5","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 4.9.4","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 4.9.3","Data",lessons);
                        if(!File.Exists(old))old=Path.Combine(parent.FullName,"WavePilot 4.9.2","Data",lessons);
                        if(File.Exists(old)&&new FileInfo(old).Length<=20000000){
                            string dest=Path.Combine(root,"Data",lessons);
                            using(var input=File.OpenRead(old))
                            using(var target=new FileStream(dest,FileMode.CreateNew,FileAccess.Write)){
                                files.Push(dest);
                                input.CopyTo(target);
                            }
                        }
                    }
                    string marker=Path.Combine(root,"local-data.flag");
                    using(new FileStream(marker,FileMode.CreateNew,FileAccess.Write))files.Push(marker);
                }
            }
        } catch {
            // Roll back only entries created in this attempt. Never delete a tree.
            foreach(var file in files)try{File.Delete(file);}catch{}
            foreach(var dir in dirs)try{Directory.Delete(dir,false);}catch{}
            throw;
        }
    }
    static void Shortcut(string dir){
        try {
            dynamic shell=Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell"));
            string menu=Environment.GetFolderPath(Environment.SpecialFolder.Programs);
            dynamic link=shell.CreateShortcut(Path.Combine(menu,AppName+".lnk"));
            link.TargetPath=Path.Combine(dir,"WavePilot.exe");
            link.WorkingDirectory=dir;
            link.Description=AppName;
            link.Save();
        } catch {
            MessageBox.Show("Не удалось создать ярлык. Приложение установлено в папку\n"+dir,"WavePilot");
        }
    }
    static Form Dialog(){
        var form=new Form{Text="Установка "+AppName,StartPosition=FormStartPosition.CenterScreen,
            BackColor=Color.White,Font=new Font("Segoe UI",10),FormBorderStyle=FormBorderStyle.FixedDialog,
            MinimizeBox=false,MaximizeBox=false,Icon=Icon.ExtractAssociatedIcon(Application.ExecutablePath)};
        form.SuspendLayout();
        form.AutoScaleDimensions=new SizeF(96,96);
        form.AutoScaleMode=AutoScaleMode.Dpi;
        form.ClientSize=new Size(626,350);
        var title=new Label{Text="Установка "+AppName,Font=new Font("Segoe UI",16,FontStyle.Bold),ForeColor=Color.FromArgb(21,40,59),AutoSize=true,Location=new Point(24,18)};
        var caption=new Label{Text="Папка установки",AutoSize=true,Location=new Point(26,69)};
        var path=new TextBox{Text=DefaultDir,Location=new Point(29,95),Width=456,AccessibleName="Папка установки"};
        var browse=new Button{Text="Обзор…",Location=new Point(497,92),Size=new Size(103,32)};
        var space=new Label{Location=new Point(26,130),Size=new Size(575,24),ForeColor=Color.DimGray};
        var local=new CheckBox{Text="Хранить новые данные и обучение рядом с программой",Location=new Point(28,164),AutoSize=true};
        var desc=new Label{Location=new Point(46,195),Size=new Size(553,68),ForeColor=Color.FromArgb(60,79,98)};
        var install=new Button{Text="Установить",Location=new Point(328,290),Size=new Size(151,38),
            BackColor=Color.FromArgb(14,101,93),ForeColor=Color.White,FlatStyle=FlatStyle.Flat};
        install.FlatAppearance.BorderSize=0;
        var cancel=new Button{Text="Отмена",Location=new Point(490,290),Size=new Size(107,38),DialogResult=DialogResult.Cancel};
        var progress=new ProgressBar{Location=new Point(29,266),Size=new Size(568,9),Visible=false,Style=ProgressBarStyle.Marquee};
        form.Controls.AddRange(new Control[]{title,caption,path,browse,space,local,desc,progress,install,cancel});
        form.AcceptButton=install;form.CancelButton=cancel;
        Action update=delegate{
            desc.Text=local.Checked?
                "Новый профиль будет в подпапке Data. Скопируются только маршруты из соседней папки WavePilot 5.0 RC 15, RC 14, RC 13 (включая сборки 3 и 2), RC 12, RC 11, RC 10, RC 9, RC 8, RC 7, RC 6, RC 5, RC 4, RC 3, RC 2, RC 1 или 4.9.7–4.9.2. Архиву обучения нужно до 2 ГБ.":
                "Будут использоваться прежние настройки и обучение из %LOCALAPPDATA%\\WavePilot4. Архиву обучения нужно до 2 ГБ.";
            try{
                var drive=new DriveInfo(Path.GetPathRoot(Destination(path.Text)));
                space.Text=String.Format("Для установки нужно около 150 МБ. На диске {0} свободно {1:F1} ГБ.",drive.Name,drive.AvailableFreeSpace/1073741824.0);
            }catch{space.Text="Укажите диск и новую или пустую папку.";}
        };
        path.TextChanged+=delegate{update();};
        local.CheckedChanged+=delegate{update();};
        update();
        browse.Click+=delegate{
            using(var picker=new FolderBrowserDialog{Description="Выберите диск или папку для установки WavePilot",ShowNewFolderButton=true}){
                try{
                    string dir=Destination(path.Text);
                    while(dir!=null&&!Directory.Exists(dir))dir=Path.GetDirectoryName(dir);
                    if(dir!=null)picker.SelectedPath=dir;
                }catch{}
                if(picker.ShowDialog(form)!=DialogResult.OK)return;
                try{path.Text=Chosen(picker.SelectedPath);path.SelectionStart=path.TextLength;path.ScrollToCaret();}
                catch(Exception ex){MessageBox.Show(form,ex.Message,"WavePilot");}
            }
        };
        bool installing=false;
        form.FormClosing+=delegate(object sender,FormClosingEventArgs e){if(installing)e.Cancel=true;};
        install.Click+=delegate{
            string dir;
            try{dir=Destination(path.Text);path.Text=dir;}
            catch(Exception ex){MessageBox.Show(form,ex.Message,"WavePilot");return;}
            bool separate=local.Checked;
            installing=true;install.Enabled=cancel.Enabled=browse.Enabled=local.Enabled=path.Enabled=false;
            progress.Visible=true;install.Text="Установка…";
            var worker=new BackgroundWorker();
            worker.DoWork+=delegate{Unpack(dir,false,separate);};
            worker.RunWorkerCompleted+=delegate(object sender,RunWorkerCompletedEventArgs e){
                worker.Dispose();
                installing=false;progress.Visible=false;
                if(e.Error!=null){
                    install.Enabled=cancel.Enabled=browse.Enabled=local.Enabled=path.Enabled=true;
                    install.Text="Установить";
                    MessageBox.Show(form,e.Error.Message+"\n\n"+dir,"Не удалось установить WavePilot",MessageBoxButtons.OK,MessageBoxIcon.Warning);
                    return;
                }
                Shortcut(dir);
                if(MessageBox.Show(form,"Установлено в папку\n"+dir+"\n\nЗапустить WavePilot?",AppName,MessageBoxButtons.YesNo,MessageBoxIcon.Information)==DialogResult.Yes){
                    try{Process.Start(new ProcessStartInfo(Path.Combine(dir,"WavePilot.exe")){WorkingDirectory=dir});}
                    catch(Exception ex){MessageBox.Show(form,ex.Message,"Не удалось запустить WavePilot");}
                }
                form.Close();
            };
            worker.RunWorkerAsync();
        };
        form.ResumeLayout(true);
        return form;
    }
    [STAThread] static int Main(string[] args){
        bool dry=args.Length==1&&args[0]=="--verify";
        try{
            if(dry){Unpack(DefaultDir,true,false);return 0;}
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            using(var form=Dialog())Application.Run(form);
            return 0;
        }catch(Exception e){
            if(!dry)MessageBox.Show(e.Message,"WavePilot");
            return 1;
        }
    }
}
