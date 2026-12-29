// Remembers what a compiler has made, so that the same source with the same headers and the same switches is compiled once on this
// PC and not again in every tree, suite and copy of the lab. Used by build-common.ps1 when there is a folder for it; without one
// everything is compiled as ever.
//
// <folder>/<k>/<key>/<entry>.txt    what the object was made from: every file that the compiler has read, with its SHA-256
//                    <entry>.obj    the object
// The key is the compiler, its switches and the source; an entry is right when all its files have the same content here.
// Folders are named by their part (the tree, the first -I, ...), never by their path, so one tree finds what another has made.
// An object that has the path of its tree in it anywhere but in the debug information (__FILE__) is given to that tree only.
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;

namespace Coop {

public sealed class CompileJob {
    public string Exe, Source, Object, Deps, Command, Root;
    public string[] Args;
}

public sealed class CompileCache {
    const string Version = "1";
    readonly string folder_;   // null: only UpToDate
    readonly ConcurrentDictionary<string, long> times_ = new(StringComparer.OrdinalIgnoreCase);
    readonly ConcurrentDictionary<string, bool> asks_ = new(StringComparer.OrdinalIgnoreCase);   // files with __has_include
    readonly ConcurrentDictionary<string, (long time, long size, string hash)> hashes_ = new(StringComparer.OrdinalIgnoreCase);
    readonly ConcurrentDictionary<string, Dictionary<string, List<string>>> names_ = new(StringComparer.OrdinalIgnoreCase);
    readonly ConcurrentDictionary<string, string> compilers_ = new(StringComparer.OrdinalIgnoreCase);
    public int Found, Stored, Private;

    public CompileCache(string folder) {
        folder_ = string.IsNullOrEmpty(folder) ? null : Path.GetFullPath(folder);
    }

    // ---- up to date: the same question as Test-UpToDate, but every header is looked at once and not once for each object

    long Time(string path) => times_.GetOrAdd(path, p => { var f = new FileInfo(p); return f.Exists ? f.LastWriteTimeUtc.Ticks : long.MaxValue; });

    /// When an object was begun stands in its .cmd file, behind the command: the object itself may be a link that several trees share.
    static string Note(CompileJob j, DateTime begun) => j.Command + "\n@" + begun.Ticks;

    bool UpToDate(CompileJob j) {
        if (!File.Exists(j.Object) || !File.Exists(j.Deps) || !File.Exists(j.Object + ".cmd")) return false;
        string note = File.ReadAllText(j.Object + ".cmd");
        long built;
        if (note == j.Command) built = File.GetLastWriteTimeUtc(j.Object).Ticks;   // made without a cache
        else if (!note.StartsWith(j.Command + "\n@", StringComparison.Ordinal) || !long.TryParse(note.AsSpan(j.Command.Length + 2), out built)) return false;
        foreach (string d in Dependencies(j.Deps)) if (Time(d) > built) return false;
        return true;
    }

    /// The jobs that have something to do.
    public CompileJob[] OutOfDate(CompileJob[] jobs) {
        times_.Clear();
        return jobs.AsParallel().AsOrdered().WithDegreeOfParallelism(2).Where(j => !UpToDate(j)).ToArray();
    }

    /// The files that the compiler has read, without those of the NDK and of Visual Studio.
    static List<string> Dependencies(string file) {
        string text = File.ReadAllText(file);
        var all = new List<string>();
        if (text.StartsWith('{')) {   // cl /sourceDependencies
            using var doc = JsonDocument.Parse(text);
            JsonElement data = doc.RootElement.GetProperty("Data");
            all.Add(data.GetProperty("Source").GetString());
            foreach (JsonElement i in data.GetProperty("Includes").EnumerateArray()) {
                string s = i.GetString();
                if (s.Contains(@"\program files", StringComparison.OrdinalIgnoreCase) || s.Contains(@"\windows kits", StringComparison.OrdinalIgnoreCase)) continue;
                all.Add(s);
            }
            return all;
        }
        var one = new StringBuilder();   // clang -MD: "object: source header header", a blank in a name is "\ "
        for (int i = text.IndexOf(": ", StringComparison.Ordinal) + 2; i <= text.Length; i++) {
            char c = i < text.Length ? text[i] : '\n';
            if (c == '\\' && i + 1 < text.Length && text[i + 1] == ' ') { one.Append(' '); i++; continue; }
            if (c == '\\' && i + 1 < text.Length && (text[i + 1] == '\n' || text[i + 1] == '\r')) continue;
            if (!char.IsWhiteSpace(c)) { one.Append(c); continue; }
            if (one.Length > 0 && !one.ToString().Contains("android-ndk")) all.Add(one.ToString());
            one.Clear();
        }
        return all;
    }

    // ---- names without the place of the tree

    static string Slashes(string s) => s.Replace('\\', '/');

    sealed class Place {
        public readonly List<(string path, string name)> Roots = new();
        /// "C:/x/coop-a/src/base/log.hpp" -> "<I0>/base/log.hpp"
        public string Name(string path) {
            foreach (var (root, name) in Roots)
                if (path.StartsWith(root, StringComparison.OrdinalIgnoreCase) && (path.Length == root.Length || path[root.Length] == '/')) return name + path[root.Length..];
            return path;
        }
        public string Path(string name) {
            if (name[0] != '<') return name;
            foreach (var (root, n) in Roots) if (name.StartsWith(n, StringComparison.Ordinal)) return root + name[n.Length..];
            return null;
        }
        /// The places of this kind: "<tree>=c:/x/coop-a|..."
        public string Where(Func<string, bool> which) => string.Join("|", Roots.Where(r => which(r.name)).OrderBy(r => r.name, StringComparer.Ordinal).Select(r => r.name + "=" + r.path.ToLowerInvariant()));
    }

    static Place PlaceOf(CompileJob j) {
        var p = new Place();
        int n = 0;
        foreach (string a in j.Args)
            if ((a.StartsWith("-I") || a.StartsWith("/I")) && a.Length > 2) p.Roots.Add((Slashes(System.IO.Path.GetFullPath(a[2..])).TrimEnd('/'), $"<I{n++}>"));
        p.Roots.Add((Slashes(System.IO.Path.GetFullPath(j.Root)).TrimEnd('/'), "<tree>"));
        var sorted = p.Roots.OrderByDescending(r => r.path.Length).ToList();   // the innermost first
        p.Roots.Clear();
        p.Roots.AddRange(sorted);
        return p;
    }

    // ---- content

    static readonly byte[][] Clocks = { "__DATE__"u8.ToArray(), "__TIME__"u8.ToArray(), "__TIMESTAMP__"u8.ToArray() };

    /// SHA-256 of a file; "" when there is none. "clock" for one that asks for the time of the compilation.
    string Hash(string path) {
        var f = new FileInfo(path);
        if (!f.Exists) return "";
        if (hashes_.TryGetValue(path, out var known) && known.time == f.LastWriteTimeUtc.Ticks && known.size == f.Length) return known.hash;
        byte[] data = File.ReadAllBytes(path);
        string hash = Convert.ToHexString(SHA256.HashData(data));
        foreach (byte[] c in Clocks) if (data.AsSpan().IndexOf(c) >= 0) hash = "clock";
        asks_[path] = data.AsSpan().IndexOf("__has_include"u8) >= 0;
        hashes_[path] = (f.LastWriteTimeUtc.Ticks, f.Length, hash);
        return hash;
    }

    static string Hash(StringBuilder text) => Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(text.ToString())))[..40];

    string Compiler(string exe) => compilers_.GetOrAdd(exe, e => {
        string path = e;
        if (!Path.IsPathRooted(path)) {
            path = (Environment.GetEnvironmentVariable("PATH") ?? "").Split(';').Where(d => d != "").Select(d => Path.Combine(d, e)).FirstOrDefault(File.Exists);
            if (path == null) return null;
        }
        // The driver and what lies beside it with nearly its name: clang++.exe starts clang-23.exe, cl.exe loads c1xx.dll and c2.dll.
        var text = new StringBuilder(Slashes(path).ToLowerInvariant());
        foreach (string pattern in new[] { "cl*.exe", "c1*.dll", "c2*.dll", "*LLVM*.dll", "*clang*.dll" })
            foreach (var f in new DirectoryInfo(Path.GetDirectoryName(path)).GetFiles(pattern).OrderBy(f => f.Name, StringComparer.Ordinal)) text.Append($"|{f.Name} {f.Length} {f.LastWriteTimeUtc.Ticks}");
        foreach (string v in new[] { "INCLUDE", "EXTERNAL_INCLUDE", "CL", "_CL_", "CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH", "CCC_OVERRIDE_OPTIONS" }) text.Append($"|{v}={Environment.GetEnvironmentVariable(v)}");
        return text.ToString();
    });

    /// null: this one is always compiled.
    string Key(CompileJob j, Place place) {
        string compiler = Compiler(j.Exe), source = Hash(j.Source);
        if (compiler == null || source.Length < 40 || asks_[j.Source]) return null;
        var text = new StringBuilder(Version).Append('\n').Append(compiler).Append('\n');
        string objectName = Slashes(j.Object), deps = Slashes(j.Deps);
        foreach (string a in j.Args) {
            string s = Slashes(a);
            if (s == objectName || s == deps || s == "/Fo" + objectName) continue;   // where it goes does not change what it is
            if ((s.StartsWith("-I") || s.StartsWith("/I")) && s.Length > 2) s = "-I" + place.Name(Slashes(Path.GetFullPath(a[2..])).TrimEnd('/'));
            else if (s.Length > 2 && s[1] == ':') s = place.Name(s);
            else if (s.StartsWith("-fmacro-prefix-map=")) s = "-fmacro-prefix-map=" + place.Name(s[19..s.LastIndexOf('=')]) + s[s.LastIndexOf('=')..];
            else foreach (var (root, name) in place.Roots) if (s.Contains(root, StringComparison.OrdinalIgnoreCase)) return null;   // a path in a place that nobody has thought of
            text.Append(s).Append('\n');
        }
        return Hash(text.Append(source));
    }

    string Folder(string key) => Path.Combine(folder_, key[..2], key);

    /// Where else a header of this name lies: one that is new and stands before the old one in the search would be read in its place.
    Dictionary<string, List<string>> Names(string root) => names_.GetOrAdd(root, r => {
        var all = new Dictionary<string, List<string>>(StringComparer.OrdinalIgnoreCase);
        if (!Directory.Exists(r)) return all;
        var todo = new Stack<string>();
        todo.Push(r);
        while (todo.Count > 0) {
            string d = todo.Pop();
            foreach (string f in Directory.EnumerateFiles(d)) {
                string e = Path.GetExtension(f);
                if (e is not (".hpp" or ".h" or ".inc" or ".hh" or ".hxx")) continue;
                string n = Path.GetFileName(f);
                if (!all.TryGetValue(n, out var list)) all[n] = list = new();
                list.Add(Slashes(f[r.Length..]));
            }
            foreach (string s in Directory.EnumerateDirectories(d)) if (Path.GetFileName(s) is not ("build" or ".git" or "docs" or "dist" or "gen")) todo.Push(s);
        }
        return all;
    });

    string Namesakes(Place place, IEnumerable<string> names) {
        var text = new StringBuilder();
        var looked = names.Select(n => n[(n.LastIndexOf('/') + 1)..]).Distinct(StringComparer.OrdinalIgnoreCase).Order(StringComparer.OrdinalIgnoreCase).ToList();
        foreach (var (root, name) in place.Roots.OrderBy(r => r.name, StringComparer.Ordinal)) {
            var all = Names(root);
            foreach (string n in looked)
                if (all.TryGetValue(n, out var where)) foreach (string w in where.Order(StringComparer.OrdinalIgnoreCase)) text.Append(name).Append(w.ToLowerInvariant()).Append('\n');
        }
        return Hash(text);
    }

    // ---- finding and keeping

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern bool CreateHardLinkW(string link, string file, IntPtr none);

    static void Give(string from, string to, bool link) {
        File.Delete(to);
        if (!link || !CreateHardLinkW(to, from, IntPtr.Zero)) File.Copy(from, to);
    }

    /// clang writes a new file and puts it in the place of the old one, so its objects can be links; cl writes into the old one.
    static bool Links(CompileJob j) => !Path.GetFileName(j.Exe).StartsWith("cl.", StringComparison.OrdinalIgnoreCase);

    bool Fetch(CompileJob j) {
        DateTime now = DateTime.UtcNow;   // before the headers are read: one that is saved meanwhile counts as newer
        Place place = PlaceOf(j);
        string key = Key(j, place);
        if (key == null || !Directory.Exists(Folder(key))) return false;
        foreach (FileInfo e in new DirectoryInfo(Folder(key)).GetFiles("*.txt").OrderByDescending(f => f.LastWriteTimeUtc)) {
            string[] lines;
            try { lines = File.ReadAllLines(e.FullName); } catch (IOException) { continue; }
            // object hash | place it belongs to | namesakes, then: hash | name
            string[] head = lines[0].Split('\t');
            if (head.Length != 3 || head[1] != place.Where(n => head[1].Contains(n + "="))) continue;
            var paths = new List<string>();
            bool same = true;
            foreach (string l in lines.Skip(1)) {
                string path = place.Path(l[65..]);
                if (path == null || Hash(path) != l[..64]) { same = false; break; }
                paths.Add(path);
            }
            if (!same || Namesakes(place, lines.Skip(1).Select(l => l[65..])) != head[2]) continue;
            string stored = Path.ChangeExtension(e.FullName, ".obj");
            try {
                if (Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(stored))) != head[0]) { File.Delete(e.FullName); File.Delete(stored); continue; }
                Directory.CreateDirectory(Path.GetDirectoryName(j.Object));
                File.Delete(j.Object + ".cmd");
                Give(stored, j.Object, Links(j));
                File.WriteAllText(j.Deps, Written(j, paths));
                File.WriteAllText(j.Object + ".cmd", Note(j, now));
                File.SetLastWriteTimeUtc(e.FullName, now);   // what is not used any more goes first
            } catch (IOException) { continue; }
            return true;
        }
        return false;
    }

    static string Written(CompileJob j, List<string> paths) {
        if (!Links(j)) return JsonSerializer.Serialize(new { Version = "1.2", Data = new { Source = paths[0].Replace('/', '\\'), Includes = paths.Skip(1).Select(p => p.Replace('/', '\\')).ToArray() } });
        return j.Object.Replace(" ", "\\ ") + ": " + string.Join(" \\\n  ", paths.Select(p => p.Replace(" ", "\\ "))) + "\n";
    }

    /// Those that nobody has compiled yet; the others lie there now as if they had been.
    public CompileJob[] Missing(CompileJob[] jobs) {
        if (folder_ == null) return jobs;
        var here = new bool[jobs.Length];
        Parallel.For(0, jobs.Length, new ParallelOptions { MaxDegreeOfParallelism = 2 }, i => here[i] = Fetch(jobs[i]));
        Found += here.Count(h => h);
        return jobs.Where((_, i) => !here[i]).ToArray();
    }

    /// Notes what has just been compiled, and keeps it. begun: when its compiler was started.
    public void Keep(CompileJob j, DateTime begun) {
        File.WriteAllText(j.Object + ".cmd", Note(j, begun));
        if (folder_ == null) return;
        Place place = PlaceOf(j);
        string key = Key(j, place);
        if (key == null) return;
        var files = Dependencies(j.Deps).Select(d => Slashes(Path.GetFullPath(d))).Distinct(StringComparer.OrdinalIgnoreCase).ToList();
        var lines = new List<string>();
        foreach (string f in files) {
            if (File.GetLastWriteTimeUtc(f) >= begun) return;   // saved meanwhile: nobody knows which of the two the compiler has read
            string hash = Hash(f);
            if (hash.Length != 64) return;
            if (asks_[f] && place.Name(f)[0] == '<') return;   // what it was made from is also a file that was not there
            lines.Add(hash + "\t" + place.Name(f));
        }
        byte[] made = File.ReadAllBytes(j.Object);
        string own = Named(made, place), namesakes = Namesakes(place, lines.Select(l => l[65..]));
        if (own != "") Interlocked.Increment(ref Private);
        string name = Hash(new StringBuilder(string.Join("\n", lines)).Append(own).Append(namesakes));
        lines.Insert(0, Convert.ToHexString(SHA256.HashData(made)) + "\t" + own + "\t" + namesakes);
        string folder = Folder(key), entry = Path.Combine(folder, name);
        Directory.CreateDirectory(folder);
        string mine = entry + "." + Environment.ProcessId + "-" + Environment.CurrentManagedThreadId;
        try {
            if (Links(j)) { if (!CreateHardLinkW(mine + ".o", j.Object, IntPtr.Zero)) File.WriteAllBytes(mine + ".o", made); }
            else File.WriteAllBytes(mine + ".o", made);
            File.WriteAllLines(mine + ".t", lines);
            File.Move(mine + ".o", entry + ".obj", true);
            File.Move(mine + ".t", entry + ".txt", true);
            Interlocked.Increment(ref Stored);
        } catch (IOException) {   // somebody else keeps the same one in this moment
            File.Delete(mine + ".o");
            File.Delete(mine + ".t");
        }
    }

    // ---- does an object say where its tree is?

    static string Named(byte[] made, Place place) {
        byte[] data = (byte[])made.Clone();
        foreach (var (at, size) in DebugSections(data)) Array.Clear(data, at, size);
        for (int i = 0; i < data.Length; i++) data[i] = data[i] == '\\' ? (byte)'/' : data[i] is >= (byte)'A' and <= (byte)'Z' ? (byte)(data[i] + 32) : data[i];
        return place.Where(n => data.AsSpan().IndexOf(Encoding.UTF8.GetBytes(place.Path(n).ToLowerInvariant())) >= 0);
    }

    /// Where the debug information lies in an object for Android (ELF) or Windows (COFF, also the big one).
    static List<(int, int)> DebugSections(byte[] b) {
        var all = new List<(int, int)>();
        uint U4(long at) => BitConverter.ToUInt32(b, (int)at);
        ulong U8(long at) => BitConverter.ToUInt64(b, (int)at);
        ushort U2(long at) => BitConverter.ToUInt16(b, (int)at);
        if (b.Length < 64) return all;
        if (b[0] == 0x7f && b[1] == 'E') {
            long table = (long)U8(40);
            int size = U2(58), count = U2(60), names = U2(62);
            if (count == 0) { count = (int)U8(table + 32); names = names == 0xffff ? (int)U4(table + 40) : names; }   // more than 65279 sections
            long strings = (long)U8(table + (long)names * size + 24);
            for (int i = 0; i < count; i++) {
                long s = table + (long)i * size, n = strings + U4(s);
                if (U4(s + 4) == 8) continue;   // takes no place in the file
                if (Encoding.ASCII.GetString(b, (int)n, 7) == ".debug_") all.Add(((int)U8(s + 24), (int)U8(s + 32)));
            }
            return all;
        }
        bool big = U2(0) == 0 && U2(2) == 0xffff;
        int sections = big ? (int)U4(44) : U2(2), first = big ? 56 : 20 + U2(16);
        for (int i = 0; i < sections; i++) {
            int s = first + 40 * i;
            if (Encoding.ASCII.GetString(b, s, 7) == ".debug$" && U4(s + 20) != 0) all.Add(((int)U4(s + 20), (int)U4(s + 16)));
        }
        return all;
    }

    // ---- no more than so many GB: what has not been used for the longest time goes

    public void TidyOnceADay(double gigabytes) {
        string mark = Path.Combine(folder_, "tidied");
        if (File.Exists(mark) && DateTime.UtcNow - File.GetLastWriteTimeUtc(mark) < TimeSpan.FromDays(1)) return;
        File.WriteAllText(mark, "");
        Tidy(gigabytes);
    }

    public string Tidy(double gigabytes) {
        var all = new DirectoryInfo(folder_).EnumerateFiles("*.txt", SearchOption.AllDirectories).Select(t => (t, o: new FileInfo(Path.ChangeExtension(t.FullName, ".obj")))).ToList();
        foreach (var x in all.Where(x => !x.o.Exists)) x.t.Delete();
        long sum = 0, gone = 0, n = 0;
        foreach (var (t, o) in all.Where(x => x.o.Exists).OrderByDescending(x => x.t.LastWriteTimeUtc)) {
            sum += o.Length;
            if (sum <= gigabytes * 1e9) continue;
            gone += o.Length; n++;
            try { t.Delete(); o.Delete(); } catch (IOException) { }
        }
        return $"{all.Count} objects, {(sum - gone) / 1e9:0.0} GB kept, {n} gone";
    }
}

}  // namespace Coop
