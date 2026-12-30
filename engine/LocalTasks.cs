// .NET Framework companion. Activated only for user-requested Windows OCR and ZIP operations.
using System;
using System.IO;
using FileAttributes = System.IO.FileAttributes;
using System.IO.Compression;
using System.Text;
using System.Text.RegularExpressions;
using System.Collections.Generic;
using System.Linq;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using Windows.Graphics.Imaging;
using Windows.Media.Ocr;
using Windows.Storage;
using Windows.Storage.Streams;
using Windows.Globalization;
using Windows.Foundation;

namespace YFBox {
    internal class Request {
        public string[] inputs { get; set; }
        public string[] groups { get; set; }
        public string name { get; set; }
        public string language { get; set; }
        public bool number { get; set; }
        public int start { get; set; }
    }
    internal static class LocalTasks {
        static readonly Encoding Utf8 = new UTF8Encoding(false);
        static readonly string Output = Path.GetFullPath("out");
        const long MaxBytes = 2147483648;
        static void Demand(bool ok, string why) {
            if (!ok) throw new InvalidDataException(why);
        }
        static bool Normal(string name) {
            return !String.IsNullOrWhiteSpace(name) && name.Length <= 190 &&
                name.IndexOfAny(Path.GetInvalidFileNameChars()) == -1 &&
                name!= "." && name!=".." && !name.EndsWith(".") && !name.EndsWith(" ") &&
                !Regex.IsMatch(name,@"^(?:con|prn|aux|nul|clock\$|conin\$|conout\$|com[1-9¹²³]|lpt[1-9¹²³]) *(?:\.|$)",RegexOptions.IgnoreCase) &&
                !Regex.IsMatch(name,@"[\u202A-\u202E\u2066-\u2069]");
        }
        static string Name(string name, string fallback) {
            if (String.IsNullOrWhiteSpace(name)) name = fallback;
            Demand(Normal(name),"请输入有效的文件名称。");
            return name;
        }
        static string Unique(string name, HashSet<string> existing, string prefix) {
            string ext = Path.GetExtension(name);
            string stem = Path.GetFileNameWithoutExtension(name);
            string candidate = name;
            for (int i=2; !existing.Add(prefix+candidate); ++i) candidate = stem + " ("+i+")"+ext;
            Demand(Normal(candidate),"文件名过长，请先缩短名称。");
            return prefix + candidate;
        }
        static string Target(string name) {
            Demand(Normal(name),"无效的输出文件名。");
            string path = Path.GetFullPath(Path.Combine(Output,name));
            Demand(Path.GetDirectoryName(path)==Output && !File.Exists(path) && !Directory.Exists(path),
                   "目标文件冲突，已停止写入。");
            return path;
        }
        static void Pack(Request req) {
            string name=Name(req.name,"文件合辑");
            if (!name.EndsWith(".zip",StringComparison.OrdinalIgnoreCase)) name+=".zip";
            var used=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            using(var stream=new FileStream(Target(name),FileMode.CreateNew,FileAccess.ReadWrite,FileShare.None))
            using(var archive=new ZipArchive(stream,ZipArchiveMode.Create,false,Encoding.UTF8)) {
                for(int i=0;i<req.inputs.Length;++i) {
                    string source=req.inputs[i];
                    string group=req.groups==null || i>=req.groups.Length ? "" : req.groups[i];
                    if(!String.IsNullOrEmpty(group)) group=Name(group,"其他")+"/";
                    var leaf=Name(Path.GetFileName(source),"文件");
                    if(req.number) leaf=(i+Math.Max(1,req.start)).ToString("D2")+" "+leaf;
                    string item=Unique(leaf,used,group);
                    var entry=archive.CreateEntry(item,CompressionLevel.Fastest);
                    var stamp=File.GetLastWriteTime(source);
                    if(stamp.Year>=1980 && stamp.Year<2107) entry.LastWriteTime=stamp;
                    using(var input=new FileStream(source,FileMode.Open,FileAccess.Read,FileShare.Read))
                    using(var dest=entry.Open()) input.CopyTo(dest,131072);
                }
            }
        }
        static void Unpack(Request req) {
            long total=0;
            int count=0;
            var used=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            var buffer=new byte[131072];
            foreach(string input in req.inputs) {
                using(var stream=File.OpenRead(input))
                using(var archive=new ZipArchive(stream,ZipArchiveMode.Read,false,Encoding.GetEncoding(936))) {
                    Demand(archive.Entries.Count<=2000,"压缩包目录过大。");
                    foreach(var entry in archive.Entries) {
                        string path=entry.FullName.Replace('\\','/');
                        var parts=path.TrimEnd('/').Split('/');
                        Demand(parts.Length<=32 && !parts.Any(p=>!Normal(p)),
                               "压缩包含不安全的路径，已停止。");
                        if(path.EndsWith("/")) continue;
                        string leaf=parts[parts.Length-1];
                        Demand(!Regex.IsMatch(leaf,@"\.(lnk|url|scf|website|search-ms|library-ms|exe|dll|cmd|bat|vbs|ps1|js|jse|wsf|msi|reg|com|scr|hta)$",RegexOptions.IgnoreCase),
                               "为保护原件，暂不解包程序、脚本及快捷方式。");
                        long n=entry.Length;
                        Demand(n>=0 && n <= 536870912 && count<500 && total+n<=MaxBytes &&
                               n<=Math.Max(4194304,entry.CompressedLength*300),
                               "超过解压限制。单个文件最多 512 MiB，合计最多 500 个文件和 2 GiB。");
                        total+=n;
                        ++count;
                        var name=Unique(leaf,used,"");
                        using(var src=entry.Open())
                        using(var dest=new FileStream(Target(name),FileMode.CreateNew,FileAccess.Write,FileShare.None)) {
                            long written=0;
                            for(;;) {
                                int read=src.Read(buffer,0,buffer.Length);
                                if(read==0)break;
                                written+=read;
                                Demand(written<=n,"解压长度异常，已停止。");
                                dest.Write(buffer,0,read);
                            }
                            Demand(written==n,"压缩包不完整。");
                        }
                    }
                }
            }
            Demand(count>0,"压缩包中没有普通文件。");
        }
        // The OS exposes split Windows.*.winmd reference assemblies. Use the public
        // IAsyncOperation API on this one-off MTA process without an SDK dependency.
        static T Finish<T>(IAsyncOperation<T> op) {
            try {
                while(op.Status==AsyncStatus.Started) System.Threading.Thread.Sleep(14);
                if(op.Status==AsyncStatus.Error && op.ErrorCode!=null) throw op.ErrorCode;
                return op.GetResults();
            } finally {op.Close();}
        }
        static string Recognize(string path,OcrEngine engine) {
            var file=Finish(StorageFile.GetFileFromPathAsync(Path.GetFullPath(path)));
            using(IRandomAccessStream data=Finish(file.OpenAsync(FileAccessMode.Read))) {
                var decoder=Finish(BitmapDecoder.CreateAsync(data));
                var width=decoder.OrientedPixelWidth;
                var height=decoder.OrientedPixelHeight;
                Demand(width>0 && height>0 && (long)width*height<=48000000 &&
                       width<=32000 && height<=32000,"图片超出文字识别尺寸上限。");
                var ratio=Math.Min(1.0,Math.Min(3200.0,(double)OcrEngine.MaxImageDimension)/Math.Max(width,height));
                var transform=new BitmapTransform();
                if(ratio<1) {
                    transform.ScaledWidth=(uint)Math.Max(1,Math.Floor(decoder.PixelWidth*ratio));
                    transform.ScaledHeight=(uint)Math.Max(1,Math.Floor(decoder.PixelHeight*ratio));
                }
                using(var pixels=Finish(decoder.GetSoftwareBitmapAsync(BitmapPixelFormat.Bgra8,
                         BitmapAlphaMode.Premultiplied,transform,ExifOrientationMode.RespectExifOrientation,
                         ColorManagementMode.DoNotColorManage))) {
                    var result=Finish(engine.RecognizeAsync(pixels));
                    return String.Join(Environment.NewLine,result.Lines.Select(l=>Regex.Replace(l.Text,
                        @"(?<=[\u3400-\u9fff\u3000-\u303f\uff00-\uffef]) +(?=[\u3400-\u9fff\u3000-\u303f\uff00-\uffef])",
                        "")).ToArray());
                }
            }
        }
        static void Ocr(Request req) {
            var recognizer=String.IsNullOrEmpty(req.language)?OcrEngine.TryCreateFromUserProfileLanguages():
                OcrEngine.TryCreateFromLanguage(new Language(req.language));
            if(recognizer==null && OcrEngine.AvailableRecognizerLanguages.Count>0)
                recognizer=OcrEngine.TryCreateFromLanguage(OcrEngine.AvailableRecognizerLanguages[0]);
            Demand(recognizer!=null,"未找到 Windows OCR 语言包，请在系统语言选项里安装文字识别。");
            var pieces=new List<string>();
            bool any=false;
            for(int i=0;i<req.inputs.Length;++i) {
                var content=Recognize(req.inputs[i],recognizer);
                if(!String.IsNullOrWhiteSpace(content))any=true;
                var title=req.inputs.Length==1?"":"第 "+(i+1)+" 页"+Environment.NewLine;
                pieces.Add(title+content);
            }
            Demand(any,"未识别出文字。请换用清晰的图片或检查 OCR 语言包。");
            File.WriteAllText(Target(Name(req.name,"文字识别")+".txt"),
                              String.Join(Environment.NewLine+Environment.NewLine,pieces.ToArray()),Utf8);
        }
        [MTAThread]
        public static int Main(string[] args) {
            try {
                if(args.Length!=1) return 2;
                if(args[0]=="--ocr-status") {
                    Console.WriteLine(String.Join(",",OcrEngine.AvailableRecognizerLanguages.Select(l=>l.LanguageTag)));
                    return 0;
                }
                if(!Directory.Exists(Output) || !File.Exists("request.json") ||
                   new FileInfo("request.json").Length>2097152) return 2;
                var req=new JavaScriptSerializer().Deserialize<Request>(File.ReadAllText("request.json",Utf8));
                if(req.inputs==null || req.inputs.Length==0 || req.inputs.Length>1000) return 2;
                foreach(string p in req.inputs) {
                    Demand(!String.IsNullOrEmpty(p) && Path.IsPathRooted(p) && !p.StartsWith(@"\\") &&
                          File.Exists(p) && (File.GetAttributes(p)&(FileAttributes.Directory|FileAttributes.ReparsePoint))==0,
                          "输入文件不可用。");
                }
                switch(args[0]) {
                    case "--zip":Pack(req);break;
                    case "--unzip":Unpack(req);break;
                    case "--ocr":Ocr(req);break;
                    default:return 2;
                }
                return 0;
            } catch(Exception e) {
                try {File.WriteAllText("error.txt",e.Message,Utf8);} catch{}
                return 1;
            }
        }
    }
}
