// ============================================================================
//  NANICO — editor de texto de terminal, estilo nano, com fechamento automático
//
//  Compilar:   g++ -O2 -std=c++17 -o nanico nanico.cpp
//  Instalar:   cp nanico /usr/local/bin/        (ou ~/bin, se preferir)
//  Usar:       nanico arquivo.html      nanico +20 arquivo.py (abre na linha 20)
//
//  Sem dependências (não precisa de ncurses): só termios + sequências ANSI.
//  Dentro do editor, ^G abre a ajuda com todos os atalhos.
// ============================================================================
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>

using std::string;
using std::vector;

static const char* VERSION = "2.0";
static int TAB_STOP = 4;         // largura visual de um TAB
static int INDENT = 4;           // espaços por nível de indentação
static const int MSG_SECS = 5;   // quanto tempo a mensagem de status fica na tela
static const size_t UNDO_MAX = 300;

// ----------------------------------------------------------------------------
//  Utilidades de texto (UTF-8)
// ----------------------------------------------------------------------------
static bool isCont(unsigned char c) { return (c & 0xC0) == 0x80; }

static int prevChar(const string& s, int i) {
    if (i <= 0) return 0;
    i--;
    while (i > 0 && isCont(s[i])) i--;
    return i;
}
static int nextChar(const string& s, int i) {
    int n = (int)s.size();
    if (i >= n) return n;
    i++;
    while (i < n && isCont(s[i])) i++;
    return i;
}
static int charWidth(const string& s, size_t i) {  // 0, 1 ou 2 colunas
    unsigned char c = s[i];
    if (c < 0xC0) return 1;
    int len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
    unsigned u = c & (0x7F >> len);
    for (int k = 1; k < len && i + k < s.size(); k++) u = (u << 6) | (s[i + k] & 0x3F);
    auto in = [u](unsigned a, unsigned b) { return u >= a && u <= b; };
    if (in(0x300, 0x36F) || in(0x200B, 0x200F) || in(0xFE00, 0xFE0F)) return 0;
    if (in(0x1100, 0x115F) || in(0x2E80, 0xA4CF) || in(0xAC00, 0xD7A3) || in(0xF900, 0xFAFF) || in(0xFE30, 0xFE4F) ||
        in(0xFF00, 0xFF60) || in(0xFFE0, 0xFFE6) || in(0x1F300, 0x1F64F) || in(0x1F900, 0x1F9FF) ||
        in(0x20000, 0x3FFFD) || u == 0x2705 || u == 0x274C || u == 0x2B50 || u == 0x26A1) return 2;
    return 1;
}
static int dispWidth(const string& s) {
    int w = 0;
    for (size_t i = 0; i < s.size(); i++) if (!isCont(s[i])) w += charWidth(s, i);
    return w;
}
static string fitStr(const string& s, int w) {  // corta/preenche até w colunas
    string r;
    int cnt = 0;
    for (size_t i = 0; i < s.size() && cnt < w;) {
        size_t e = i + 1;
        while (e < s.size() && isCont(s[e])) e++;
        if (cnt + charWidth(s, i) > w) break;
        r.append(s, i, e - i);
        cnt += charWidth(s, i);
        i = e;
    }
    while (cnt < w) { r += ' '; cnt++; }
    return r;
}
static string tailStr(const string& s, int w) {  // últimas w colunas
    int total = dispWidth(s);
    if (total <= w) return s;
    int skip = total - w, cnt = 0;
    size_t i = 0;
    while (i < s.size() && cnt < skip) { cnt += charWidth(s, i); i = nextChar(s, (int)i); }
    return s.substr(i);
}
static bool isWordByte(unsigned char c) { return isalnum(c) || c == '_' || c >= 0x80; }
static string lowerAscii(string s) {
    for (auto& c : s) if ((unsigned char)c < 0x80) c = (char)tolower((unsigned char)c);
    return s;
}
static int digitsOf(int n) { int d = 1; while (n >= 10) { n /= 10; d++; } return d; }

static int cxToRx(const string& s, int cx) {
    int rx = 0;
    for (int i = 0; i < cx && i < (int)s.size();) {
        if (s[i] == '\t') { rx += TAB_STOP - (rx % TAB_STOP); i++; }
        else { rx += charWidth(s, i); i = nextChar(s, i); }
    }
    return rx;
}
static int rxToCx(const string& s, int target) {
    int rx = 0, i = 0, n = (int)s.size();
    while (i < n) {
        int w = (s[i] == '\t') ? TAB_STOP - (rx % TAB_STOP) : charWidth(s, i);
        if (rx + w > target) break;
        rx += w;
        i = (s[i] == '\t') ? i + 1 : nextChar(s, i);
    }
    return i;
}
static string renderLine(const string& s) {  // expande TABs e mostra controles como '?'
    string r;
    int col = 0;
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char c = s[i];
        if (c == '\t') { int n = TAB_STOP - (col % TAB_STOP); r.append(n, ' '); col += n; }
        else if (c < 32 || c == 127) { r += '?'; col++; }
        else { r += (char)c; if (!isCont(c)) col += charWidth(s, i); }
    }
    return r;
}

// ----------------------------------------------------------------------------
//  Terminal
// ----------------------------------------------------------------------------
static termios g_orig;
static bool g_raw = false;
static volatile sig_atomic_t g_winch = 0;
static volatile sig_atomic_t g_kill = 0;
static void emergency();  // salva cópia de recuperação e sai

static void rawWrite(const char* s) { ssize_t r = write(STDOUT_FILENO, s, strlen(s)); (void)r; }
static void writeAll(const string& s) {
    size_t off = 0;
    while (off < s.size()) {
        ssize_t n = write(STDOUT_FILENO, s.data() + off, s.size() - off);
        if (n < 0) { if (errno == EINTR) continue; break; }
        off += (size_t)n;
    }
}
static void disableRaw() {
    if (!g_raw) return;
    g_raw = false;
    rawWrite("\x1b[0m\x1b[?2004l\x1b[?25h\x1b[?1049l");
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &g_orig);
}
static void enableRaw() {
    tcgetattr(STDIN_FILENO, &g_orig);
    termios raw = g_orig;
    raw.c_iflag &= ~(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
    raw.c_oflag &= ~(OPOST);
    raw.c_cflag |= CS8;
    raw.c_lflag &= ~(ECHO | ICANON | IEXTEN | ISIG);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 1;  // read() devolve 0 após 0,1 s sem tecla
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
    g_raw = true;
    rawWrite("\x1b[?1049h\x1b[?2004h");  // tela alternativa + colar protegido (bracketed paste)
}
static void onWinch(int) { g_winch = 1; }
static void onFatal(int sig) { g_kill = sig; }
static void getSize(int& rows, int& cols) {
    winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == -1 || ws.ws_col == 0 || ws.ws_row == 0) { rows = 24; cols = 80; }
    else { rows = ws.ws_row; cols = ws.ws_col; }
}

// ----------------------------------------------------------------------------
//  Teclas
// ----------------------------------------------------------------------------
enum Key {
    K_NONE = 0, K_TAB = 9, K_ENTER = 13, K_ESC = 27, K_BACKSPACE = 127,
    K_CHAR = 1000,
    K_UP, K_DOWN, K_LEFT, K_RIGHT, K_HOME, K_END, K_PGUP, K_PGDN, K_DEL,
    K_CLEFT, K_CRIGHT, K_STAB, K_PASTE_BEGIN, K_PASTE_END
};
struct Input { int key = K_NONE; string text; };

static int readByte() {
    if (g_kill) emergency();
    unsigned char c;
    ssize_t n = read(STDIN_FILENO, &c, 1);
    return n == 1 ? (int)c : -1;
}

static Input readInput() {
    Input in;
    int c = readByte();
    if (c < 0) return in;
    if (c == 27) {
        int c1 = readByte();
        if (c1 < 0) { in.key = K_ESC; return in; }
        if (c1 == '[') {
            string seq;
            while (true) {
                int d = readByte();
                if (d < 0) break;
                seq += (char)d;
                if (d >= 0x40 && d <= 0x7E) break;
                if (seq.size() > 12) break;
            }
            if (seq == "A") in.key = K_UP;
            else if (seq == "B") in.key = K_DOWN;
            else if (seq == "C") in.key = K_RIGHT;
            else if (seq == "D") in.key = K_LEFT;
            else if (seq == "H" || seq == "1~" || seq == "7~") in.key = K_HOME;
            else if (seq == "F" || seq == "4~" || seq == "8~") in.key = K_END;
            else if (seq == "3~") in.key = K_DEL;
            else if (seq == "5~") in.key = K_PGUP;
            else if (seq == "6~") in.key = K_PGDN;
            else if (seq == "Z") in.key = K_STAB;
            else if (seq == "1;5C" || seq == "1;3C") in.key = K_CRIGHT;
            else if (seq == "1;5D" || seq == "1;3D") in.key = K_CLEFT;
            else if (seq == "200~") in.key = K_PASTE_BEGIN;
            else if (seq == "201~") in.key = K_PASTE_END;
            return in;
        }
        if (c1 == 'O') {
            int d = readByte();
            if (d == 'H') in.key = K_HOME;
            else if (d == 'F') in.key = K_END;
            else if (d == 'A') in.key = K_UP;
            else if (d == 'B') in.key = K_DOWN;
            else if (d == 'C') in.key = K_RIGHT;
            else if (d == 'D') in.key = K_LEFT;
            return in;
        }
        return in;  // Alt+tecla: ignorado
    }
    if (c == 10 || c == 13) { in.key = K_ENTER; in.text = string(1, (char)c); return in; }
    if (c == 8) { in.key = K_BACKSPACE; return in; }
    if (c >= 0xC0) {
        int len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
        in.text = string(1, (char)c);
        for (int i = 1; i < len; i++) {
            int d = readByte();
            if (d < 0) break;
            in.text += (char)d;
        }
        in.key = K_CHAR;
        return in;
    }
    if (c >= 32 && c != 127) { in.key = K_CHAR; in.text = string(1, (char)c); return in; }
    in.key = c;  // TAB, Backspace(127) e demais Ctrl+letra
    return in;
}

// ----------------------------------------------------------------------------
//  Linguagens e realce de sintaxe
// ----------------------------------------------------------------------------
enum { HL_NORMAL = 0, HL_COMMENT = 90, HL_KEYWORD = 35, HL_TYPE = 36, HL_STRING = 32,
       HL_NUMBER = 33, HL_TAG = 94, HL_PREPROC = 95 };

struct LangDef {
    string name;
    std::unordered_set<string> kw, types;
    string lineComment;
    bool block = false, preproc = false, html = false;
    string quotes;
};

static std::unordered_set<string> words(const char* s) {
    std::unordered_set<string> r;
    std::istringstream is(s);
    string w;
    while (is >> w) r.insert(w);
    return r;
}

static const LangDef* langFor(const string& ext) {
    static std::map<string, LangDef> L;
    static bool init = false;
    if (!init) {
        init = true;
        LangDef c;
        c.name = "C"; c.lineComment = "//"; c.block = true; c.preproc = true; c.quotes = "\"'";
        c.kw = words("if else for while do switch case default break continue return goto sizeof typedef struct "
                     "enum union static const inline extern volatile register");
        c.types = words("int long short char float double void unsigned signed size_t bool uint8_t uint16_t "
                        "uint32_t uint64_t int8_t int16_t int32_t int64_t FILE NULL");
        L["C"] = c;
        LangDef cpp = c;
        cpp.name = "C++";
        for (auto& w : words("class namespace using template typename public private protected virtual override "
                             "final constexpr new delete try catch throw operator this auto nullptr true false "
                             "explicit friend mutable noexcept static_cast dynamic_cast reinterpret_cast const_cast"))
            cpp.kw.insert(w);
        for (auto& w : words("string vector map set unordered_map unordered_set optional wchar_t"))
            cpp.types.insert(w);
        L["C++"] = cpp;
        LangDef py;
        py.name = "Python"; py.lineComment = "#"; py.quotes = "\"'";
        py.kw = words("def class if elif else for while return import from as try except finally raise with lambda "
                      "pass break continue yield in is not and or None True False global nonlocal assert del async "
                      "await match case");
        py.types = words("int str float bool list dict set tuple self cls print len range");
        L["Python"] = py;
        LangDef js;
        js.name = "JavaScript"; js.lineComment = "//"; js.block = true; js.quotes = "\"'`";
        js.kw = words("function const let var if else for while do return switch case default break continue new "
                      "delete try catch finally throw class extends import export from async await yield typeof "
                      "instanceof in of this super null undefined true false interface type enum implements "
                      "static public private");
        js.types = words("number string boolean any void Promise Array Object Map Set");
        L["JavaScript"] = js;
        LangDef sh;
        sh.name = "Shell"; sh.lineComment = "#"; sh.quotes = "\"'";
        sh.kw = words("if then else elif fi for while do done case esac function in return exit echo export local "
                      "source alias unset");
        L["Shell"] = sh;
        LangDef css;
        css.name = "CSS"; css.block = true; css.quotes = "\"'";
        L["CSS"] = css;
        LangDef json;
        json.name = "JSON"; json.quotes = "\""; json.kw = words("true false null");
        L["JSON"] = json;
        LangDef html;
        html.name = "HTML"; html.html = true;
        L["HTML"] = html;
    }
    static const std::map<string, string> byExt = {
        {"c", "C"}, {"h", "C"},
        {"cpp", "C++"}, {"cc", "C++"}, {"cxx", "C++"}, {"hpp", "C++"}, {"hh", "C++"}, {"hxx", "C++"},
        {"py", "Python"},
        {"js", "JavaScript"}, {"mjs", "JavaScript"}, {"cjs", "JavaScript"}, {"ts", "JavaScript"},
        {"jsx", "JavaScript"}, {"tsx", "JavaScript"},
        {"sh", "Shell"}, {"bash", "Shell"}, {"zsh", "Shell"},
        {"css", "CSS"}, {"json", "JSON"},
        {"html", "HTML"}, {"htm", "HTML"}, {"xhtml", "HTML"}, {"xml", "HTML"}, {"svg", "HTML"},
        {"vue", "HTML"}, {"php", "HTML"}};
    auto it = byExt.find(ext);
    if (it == byExt.end()) return nullptr;
    return &L[it->second];
}

static void fillHl(vector<unsigned char>& h, int a, int b, unsigned char v) {
    for (int i = a; i < b && i < (int)h.size(); i++) h[i] = v;
}

static vector<unsigned char> highlightLine(const string& r, const LangDef* L, int& st) {
    int n = (int)r.size();
    vector<unsigned char> h(n, HL_NORMAL);
    if (!L) return h;
    int i = 0;
    static const char* ENDS[] = {"", "*/", "\"\"\"", "\'\'\'", "-->", "`"};
    // pinta até o fim do bloco 'kind'; se não fechar, o estado segue para a próxima linha
    auto span = [&](int from, int skip, int kind) {
        size_t e = r.find(ENDS[kind], from + skip);
        int end = e == string::npos ? n : (int)(e + strlen(ENDS[kind]));
        fillHl(h, from, end, kind == 1 || kind == 4 ? HL_COMMENT : HL_STRING);
        st = e == string::npos ? kind : 0;
        return end;
    };
    if (st) i = span(0, 0, st);
    if (L->html) {
        while (i < n) {
            if (r.compare(i, 4, "<!--") == 0) { i = span(i, 4, 4); continue; }
            if (r[i] == '<' && i + 1 < n && (isalpha((unsigned char)r[i + 1]) || r[i + 1] == '/' ||
                                              r[i + 1] == '!' || r[i + 1] == '?')) {
                int j = i;
                char q = 0;
                while (j < n) {
                    char ch = r[j];
                    if (q) { h[j] = HL_STRING; if (ch == q) q = 0; }
                    else if (ch == '"' || ch == '\'') { q = ch; h[j] = HL_STRING; }
                    else { h[j] = HL_TAG; if (ch == '>') { j++; break; } }
                    j++;
                }
                i = j;
                continue;
            }
            i++;
        }
        return h;
    }
    if (L->preproc && i == 0) {
        int k = 0;
        while (k < n && r[k] == ' ') k++;
        if (k < n && r[k] == '#') {
            int e = k + 1;
            while (e < n && isalpha((unsigned char)r[e])) e++;
            fillHl(h, k, e, HL_PREPROC);
            i = e;
            if (r.compare(k, 8, "#include") == 0) {
                size_t a = r.find('<', e);
                if (a != string::npos) {
                    size_t b = r.find('>', a);
                    int end = b == string::npos ? n : (int)b + 1;
                    fillHl(h, (int)a, end, HL_STRING);
                    i = end;
                }
            }
        }
    }
    while (i < n) {
        char c = r[i];
        if (!L->lineComment.empty() && r.compare(i, L->lineComment.size(), L->lineComment) == 0) {
            fillHl(h, i, n, HL_COMMENT);
            break;
        }
        if (L->block && r.compare(i, 2, "/*") == 0) { i = span(i, 2, 1); continue; }
        if (L->name == "Python" && (r.compare(i, 3, ENDS[2]) == 0 || r.compare(i, 3, ENDS[3]) == 0)) {
            i = span(i, 3, c == '"' ? 2 : 3);
            continue;
        }
        if (c == '`' && L->name == "JavaScript") { i = span(i, 1, 5); continue; }
        if (L->quotes.find(c) != string::npos) {
            int j = i + 1;
            while (j < n && r[j] != c) { if (r[j] == '\\' && j + 1 < n) j++; j++; }
            if (j < n) j++;
            fillHl(h, i, j, HL_STRING);
            i = j;
            continue;
        }
        if (isdigit((unsigned char)c) && (i == 0 || !isWordByte(r[i - 1]))) {
            int j = i;
            while (j < n && (isalnum((unsigned char)r[j]) || r[j] == '.' || r[j] == '_')) j++;
            fillHl(h, i, j, HL_NUMBER);
            i = j;
            continue;
        }
        if (isalpha((unsigned char)c) || c == '_') {
            int j = i;
            while (j < n && isWordByte(r[j])) j++;
            string w = r.substr(i, j - i);
            if (L->kw.count(w)) fillHl(h, i, j, HL_KEYWORD);
            else if (L->types.count(w)) fillHl(h, i, j, HL_TYPE);
            i = j;
            continue;
        }
        i++;
    }
    return h;
}

static bool isVoidTag(const string& name) {
    static const std::unordered_set<string> v = words(
        "area base br col embed hr img input link meta param source track wbr");
    return v.count(lowerAscii(name)) > 0;
}

// ----------------------------------------------------------------------------
//  Editor
// ----------------------------------------------------------------------------
struct Snapshot { vector<string> lines; int cx, cy; };

struct Editor {
    vector<string> lines{""};
    int cx = 0, cy = 0;
    int rowoff = 0, coloff = 0;
    int rows = 24, cols = 80;
    string filename, ext, base;
    const LangDef* lang = nullptr;
    bool markup = false, jsx = false, pairQuotes = true, useTabs = false;
    bool dirty = false, crlf = false, quitting = false;
    string msg; time_t msgTime = 0; bool msgShown = false;
    static inline string clip, tag;
    static inline bool clipLines = true, numbers = true;
    bool cutChain = false, sel = false;
    int ax = 0, ay = 0, request = 0;  // âncora da seleção; 1 = próximo, 2 = abrir
    string lastSearch;
    int wantRx = -1;
    bool prompting = false; string promptLabel, promptInput;
    vector<Snapshot> undo, redo;
    int lastEdit = 0;  // 0 nenhum, 1 digitando, 2 apagando
    bool inPaste = false, pasteLastCR = false;

    // ---- mensagens ----
    void setMsg(const string& m) { msg = m; msgTime = time(nullptr); msgShown = true; }

    // ---- arquivo / linguagem ----
    void detectLang() {
        size_t slash = filename.find_last_of('/');
        base = slash == string::npos ? filename : filename.substr(slash + 1);
        size_t dot = base.find_last_of('.');
        ext = (dot == string::npos || dot == 0) ? "" : lowerAscii(base.substr(dot + 1));
        lang = langFor(ext);
        markup = lang && lang->html;
        jsx = (ext == "jsx" || ext == "tsx");
        pairQuotes = !(ext == "txt" || ext == "md" || ext == "rst");
        useTabs = (base == "Makefile" || base == "makefile" || ext == "mk");
    }

    bool load(const string& path, string& err) {
        filename = path;
        detectLang();
        FILE* f = fopen(path.c_str(), "rb");
        if (!f) {
            if (errno == ENOENT) { setMsg("Novo arquivo"); return true; }
            err = strerror(errno);
            return false;
        }
        struct stat st;
        if (fstat(fileno(f), &st) == 0 && S_ISDIR(st.st_mode)) { fclose(f); err = "é um diretório"; return false; }
        string data;
        char buf[65536];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0) data.append(buf, n);
        fclose(f);
        size_t lf = 0, crlfN = 0;
        for (size_t i = 0; i < data.size(); i++)
            if (data[i] == '\n') { lf++; if (i > 0 && data[i - 1] == '\r') crlfN++; }
        crlf = lf > 0 && crlfN * 2 > lf;
        lines.clear();
        size_t start = 0;
        while (start <= data.size()) {
            size_t e = data.find('\n', start);
            if (e == string::npos) { if (start < data.size()) lines.push_back(data.substr(start)); break; }
            string l = data.substr(start, e - start);
            if (!l.empty() && l.back() == '\r') l.pop_back();
            lines.push_back(l);
            start = e + 1;
        }
        if (lines.empty()) lines.push_back("");
        return true;
    }

    bool writeFile(const string& name) {
        string data;
        for (auto& l : lines) { data += l; data += crlf ? "\r\n" : "\n"; }
        auto fail = [&]() { setMsg(string("Erro ao salvar: ") + strerror(errno)); return false; };
        string target = name;
        if (char* real = realpath(name.c_str(), nullptr)) { target = real; free(real); }  // preserva links simbólicos
        struct stat st;
        bool exists = stat(target.c_str(), &st) == 0;
        if (exists && !S_ISREG(st.st_mode)) { errno = EINVAL; return fail(); }
        if (exists && access(target.c_str(), W_OK) != 0) return fail();
        mode_t um = umask(0); umask(um);
        string tmp = target + ".XXXXXX";
        int fd = mkstemp(&tmp[0]);
        if (fd < 0) return fail();
        if (exists) { int r = fchown(fd, st.st_uid, st.st_gid); (void)r; }
        bool ok = fchmod(fd, exists ? (st.st_mode & 07777) : (0666 & ~um)) == 0;
        for (size_t off = 0; ok && off < data.size();) {
            ssize_t n = write(fd, data.data() + off, data.size() - off);
            if (n > 0) off += (size_t)n;
            else if (errno != EINTR) ok = false;
        }
        if (ok && fsync(fd) != 0) ok = false;
        if (close(fd) != 0) ok = false;
        if (ok && rename(tmp.c_str(), target.c_str()) != 0) ok = false;
        if (!ok) { int e = errno; unlink(tmp.c_str()); errno = e; return fail(); }
        return true;
    }

    bool save(bool ask) {
        string name = filename;
        if (ask || name.empty()) {
            auto n = prompt("Salvar como: ", filename);
            if (!n || n->empty()) { setMsg("Cancelado"); return false; }
            name = *n;
            struct stat st;
            if (name != filename && stat(name.c_str(), &st) == 0) {
                int a = askYNC("Arquivo já existe. Sobrescrever? (S/N)");
                if (a != 1) { setMsg("Cancelado"); return false; }
            }
        }
        if (!writeFile(name)) return false;
        if (name != filename) { filename = name; detectLang(); }
        dirty = false;
        setMsg("Gravado: " + std::to_string(lines.size()) + (lines.size() == 1 ? " linha" : " linhas"));
        return true;
    }

    // ---- prompts ----
    bool pollResize() { if (g_winch) { g_winch = 0; return true; } return false; }

    std::optional<string> prompt(const string& label, const string& initial = "") {
        prompting = true; promptLabel = label; promptInput = initial;
        bool need = true;
        while (true) {
            if (pollResize()) need = true;
            if (need) { refresh(); need = false; }
            Input in = readInput();
            if (in.key == K_NONE) continue;
            need = true;
            if (in.key == K_ENTER) { prompting = false; return promptInput; }
            if (in.key == K_ESC || in.key == 3 || in.key == 24 || in.key == 7) { prompting = false; return std::nullopt; }
            if (in.key == K_BACKSPACE) {
                if (!promptInput.empty()) promptInput.erase(prevChar(promptInput, (int)promptInput.size()));
            } else if (in.key == K_CHAR) promptInput += in.text;
            else if (in.key == 21) promptInput.clear();  // ^U limpa
        }
    }

    int askYNC(const string& q, bool all = false) {  // 2 = todas  // 1 = sim, 0 = não, -1 = cancelar
        prompting = true; promptLabel = q + " "; promptInput.clear();
        bool need = true;
        int result = -2;
        while (result == -2) {
            if (pollResize()) need = true;
            if (need) { refresh(); need = false; }
            Input in = readInput();
            if (in.key == K_NONE) continue;
            need = true;
            if (in.key == K_CHAR && in.text.size() == 1) {
                char c = (char)tolower((unsigned char)in.text[0]);
                if (c == 's' || c == 'y') result = 1;
                else if (c == 'n') result = 0;
                else if (c == 't' && all) result = 2;
            } else if (in.key == K_ESC || in.key == 3 || in.key == 7) result = -1;
        }
        prompting = false;
        return result;
    }

    // ---- desfazer / refazer ----
    void pushUndo(int kind) {
        if (kind != 0 && kind == lastEdit) { dirty = true; return; }
        undo.push_back({lines, cx, cy});
        size_t bytes = 1;
        for (auto& l : lines) bytes += l.size() + sizeof(string);
        size_t maxN = std::max<size_t>(20, std::min<size_t>(UNDO_MAX, (50u << 20) / bytes));
        while (undo.size() > maxN) undo.erase(undo.begin());
        redo.clear();
        lastEdit = kind;
        dirty = true;
    }
    void doUndo() {
        if (undo.empty()) { setMsg("Nada para desfazer"); return; }
        redo.push_back({lines, cx, cy});
        Snapshot s = std::move(undo.back());
        undo.pop_back();
        lines = std::move(s.lines); cx = s.cx; cy = s.cy;
        dirty = true; lastEdit = 0;
        setMsg("Desfeito");
    }
    void doRedo() {
        if (redo.empty()) { setMsg("Nada para refazer"); return; }
        undo.push_back({lines, cx, cy});
        Snapshot s = std::move(redo.back());
        redo.pop_back();
        lines = std::move(s.lines); cx = s.cx; cy = s.cy;
        dirty = true; lastEdit = 0;
        setMsg("Refeito");
    }

    // ---- edição básica ----
    void insertText(const string& t) { lines[cy].insert(cx, t); cx += (int)t.size(); }
    void splitLineRaw() {
        string rest = lines[cy].substr(cx);
        lines[cy].erase(cx);
        lines.insert(lines.begin() + cy + 1, rest);
        cy++; cx = 0;
    }

    static bool isPair(char a, char b) {
        return (a == '(' && b == ')') || (a == '[' && b == ']') || (a == '{' && b == '}') ||
               (a == '"' && b == '"') || (a == '\'' && b == '\'') || (a == '`' && b == '`');
    }

    // Digitação com fechamento automático
    void typeChar(const string& t) {
        pushUndo(1);
        if (t.size() > 1) { insertText(t); return; }
        char ch = t[0];
        string& ln = lines[cy];
        char next = cx < (int)ln.size() ? ln[cx] : 0;
        char prev = cx > 0 ? ln[cx - 1] : 0;
        auto nextOK = [&]() {
            return cx >= (int)ln.size() || isspace((unsigned char)next) || strchr(")]},;:", next) != nullptr;
        };
        const char* openers = "([{";
        const char* closers = ")]}";
        const char* po = strchr(openers, ch);
        if (po) {
            if (nextOK()) { ln.insert(cx, string{ch, closers[po - openers]}); cx++; }
            else { ln.insert(cx, 1, ch); cx++; }
            return;
        }
        if (strchr(closers, ch)) {
            if (next == ch) { cx++; return; }  // pula o fechamento que já existe
            if (ch == '}' && cx > 0 && ln.find_first_not_of(' ') >= (size_t)cx) {  // desindenta ao fechar bloco
                int n = std::min(cx, INDENT);
                ln.erase(cx - n, n);
                cx -= n;
            }
            ln.insert(cx, 1, ch); cx++;
            return;
        }
        if (ch == '"' || ch == '\'' || ch == '`') {
            if (!pairQuotes) { ln.insert(cx, 1, ch); cx++; return; }
            if (next == ch) { cx++; return; }
            if (lang && lang->name == "Python" && ch != '`' && cx >= 2 && ln[cx - 1] == ch && ln[cx - 2] == ch &&
                !(cx >= 3 && ln[cx - 3] == ch)) {  // """ ou ''' do Python
                ln.insert(cx, string(4, ch)); cx++;
                return;
            }
            bool prevWord = cx > 0 && isWordByte((unsigned char)prev);
            if (prevWord || !nextOK()) { ln.insert(cx, 1, ch); cx++; return; }
            ln.insert(cx, string(2, ch)); cx++;
            return;
        }
        if (ch == '>' && markup) {
            string before = ln.substr(0, cx);
            size_t p = before.rfind('<');
            bool prevIsWord = p != string::npos && p > 0 && isWordByte((unsigned char)before[p - 1]);
            if (p != string::npos && !prevIsWord && before.find('>', p) == string::npos) {
                string inner = before.substr(p + 1);
                if (inner.empty() && jsx) { ln.insert(cx, "></>"); cx++; return; }
                if (!inner.empty() && isalpha((unsigned char)inner[0]) && inner.back() != '/') {
                    size_t e = 0;
                    while (e < inner.size() && (isalnum((unsigned char)inner[e]) || inner[e] == ':' ||
                                                inner[e] == '-' || inner[e] == '.' || inner[e] == '_')) e++;
                    string name = inner.substr(0, e);
                    string closing = "</" + name + ">";
                    if (!isVoidTag(name) && ln.compare(cx, closing.size(), closing) != 0) {
                        ln.insert(cx, ">" + closing); cx++;
                        return;
                    }
                }
            }
        }
        ln.insert(cx, 1, ch); cx++;
    }

    // Retorna o nome da última tag aberta (não-void) que termina em 'before', ou ""
    string openTagBefore(const string& before) const {
        size_t te = before.find_last_not_of(" \t");
        if (te == string::npos || before[te] != '>') return "";
        string b = before.substr(0, te + 1);
        size_t p = b.rfind('<');
        if (p == string::npos) return "";
        string inner = b.substr(p + 1, b.size() - p - 2);
        if (inner.empty() || !isalpha((unsigned char)inner[0]) || inner.back() == '/') return "";
        size_t e = 0;
        while (e < inner.size() && (isalnum((unsigned char)inner[e]) || inner[e] == ':' || inner[e] == '-' ||
                                    inner[e] == '.' || inner[e] == '_')) e++;
        string name = inner.substr(0, e);
        return isVoidTag(name) ? "" : name;
    }

    void typeEnter() {
        pushUndo(0);
        string before = lines[cy].substr(0, cx), after = lines[cy].substr(cx);
        string indent;
        for (char c : before) { if (c == ' ' || c == '\t') indent += c; else break; }
        size_t te = before.find_last_not_of(" \t");
        char last = te == string::npos ? 0 : before[te];
        bool between = false;
        string extra;
        size_t af = after.find_first_not_of(" \t");
        if (last == '{' || last == '(' || last == '[') {
            extra = string(INDENT, ' ');
            char cl = last == '{' ? '}' : last == '(' ? ')' : ']';
            if (af != string::npos && after[af] == cl) between = true;
        } else if (lang && lang->name == "Python" && last == ':') {
            extra = string(INDENT, ' ');
        } else if (markup && last == '>') {
            if (!openTagBefore(before).empty()) {
                extra = string(INDENT, ' ');
                if (af != string::npos && after.compare(af, 2, "</") == 0) between = true;
            }
        }
        if (before.find_first_not_of(" \t") == string::npos) before.clear();
        if (between) {
            string closer = after.substr(af);
            lines[cy] = before;
            lines.insert(lines.begin() + cy + 1, indent + extra);
            lines.insert(lines.begin() + cy + 2, indent + closer);
            cy++;
            cx = (int)(indent.size() + extra.size());
        } else {
            if (af == string::npos) after.clear(); else after.erase(0, af);
            lines[cy] = before;
            lines.insert(lines.begin() + cy + 1, indent + extra + after);
            cy++;
            cx = (int)(indent.size() + extra.size());
        }
    }

    void backspace() {
        if (cx == 0 && cy == 0) return;
        pushUndo(2);
        if (cx == 0) {
            cx = (int)lines[cy - 1].size();
            lines[cy - 1] += lines[cy];
            lines.erase(lines.begin() + cy);
            cy--;
            return;
        }
        string& ln = lines[cy];
        if (cx < (int)ln.size() && isPair(ln[cx - 1], ln[cx])) { ln.erase(cx - 1, 2); cx--; return; }
        if (ln.find_first_not_of(' ') >= (size_t)cx) {  // só espaços à esquerda: apaga um "nível"
            int n = cx % INDENT == 0 ? INDENT : cx % INDENT;
            ln.erase(cx - n, n);
            cx -= n;
            return;
        }
        int p = prevChar(ln, cx);
        ln.erase(p, cx - p);
        cx = p;
    }

    void del() {
        string& ln = lines[cy];
        if (cx >= (int)ln.size()) {
            if (cy + 1 < (int)lines.size()) {
                pushUndo(2);
                lines[cy] += lines[cy + 1];
                lines.erase(lines.begin() + cy + 1);
            }
            return;
        }
        pushUndo(2);
        int n = nextChar(ln, cx);
        ln.erase(cx, n - cx);
    }

    void tab() {
        pushUndo(0);
        if (useTabs) { insertText("\t"); return; }
        int rx = cxToRx(lines[cy], cx);
        insertText(string(INDENT - (rx % INDENT), ' '));
    }
    void untab() {
        string& ln = lines[cy];
        int n = 0;
        if (!ln.empty() && ln[0] == '\t') n = 1;
        else while (n < INDENT && n < (int)ln.size() && ln[n] == ' ') n++;
        if (n == 0) return;
        pushUndo(0);
        ln.erase(0, n);
        cx = std::max(0, cx - n);
    }

    void bounds(int& y0, int& x0, int& y1, int& x1) const {
        y0 = ay; x0 = ax; y1 = cy; x1 = cx;
        if (y0 > y1 || (y0 == y1 && x0 > x1)) { std::swap(y0, y1); std::swap(x0, x1); }
        y0 = std::min(y0, (int)lines.size() - 1); y1 = std::min(y1, (int)lines.size() - 1);
        x0 = std::min(x0, (int)lines[y0].size()); x1 = std::min(x1, (int)lines[y1].size());
    }
    void copySel() {
        int y0, x0, y1, x1; bounds(y0, x0, y1, x1);
        clip.clear(); clipLines = false;
        for (int y = y0; y <= y1; y++) {
            int a = y == y0 ? x0 : 0, b = y == y1 ? x1 : (int)lines[y].size();
            clip += lines[y].substr(a, b - a);
            if (y < y1) clip += '\n';
        }
    }
    void deleteSel() {
        int y0, x0, y1, x1; bounds(y0, x0, y1, x1);
        pushUndo(0);
        lines[y0] = lines[y0].substr(0, x0) + lines[y1].substr(x1);
        lines.erase(lines.begin() + y0 + 1, lines.begin() + y1 + 1);
        cy = y0; cx = x0; sel = false;
    }
    void blockOp(int key) {  // Tab, Shift+Tab ou comentar em todas as linhas marcadas
        int y0, x0, y1, x1; bounds(y0, x0, y1, x1);
        if (x1 == 0 && y1 > y0) y1--;
        if (key == 17 && (!lang || lang->lineComment.empty())) { toggleComment(); return; }
        pushUndo(0);
        bool uncomment = key == 17;
        for (int y = y0; uncomment && y <= y1; y++) {
            size_t p = lines[y].find_first_not_of(" \t");
            if (p != string::npos && lines[y].compare(p, lang->lineComment.size(), lang->lineComment) != 0) uncomment = false;
        }
        for (int y = y0; y <= y1; y++) {
            string& l = lines[y];
            size_t p = l.find_first_not_of(" \t");
            if (key == K_STAB) {
                int n = 0;
                if (!l.empty() && l[0] == '\t') n = 1;
                else while (n < INDENT && n < (int)l.size() && l[n] == ' ') n++;
                l.erase(0, n);
            } else if (p == string::npos) continue;
            else if (key == K_TAB) l.insert(0, useTabs ? string("\t") : string(INDENT, ' '));
            else if (uncomment) {
                size_t len = lang->lineComment.size();
                if (p + len < l.size() && l[p + len] == ' ') len++;
                l.erase(p, len);
            } else l.insert(p, lang->lineComment + " ");
        }
        ay = y0; ax = 0; cy = y1; cx = (int)lines[y1].size();
    }

    void cutLine() {
        pushUndo(0);
        string removed = lines[cy] + "\n";
        if (cutChain) clip += removed; else clip = removed;
        cutChain = true; clipLines = true;
        if (lines.size() == 1) lines[0].clear();
        else {
            lines.erase(lines.begin() + cy);
            if (cy >= (int)lines.size()) cy = (int)lines.size() - 1;
        }
        cx = 0;
    }
    void pasteClip() {
        if (clip.empty()) { setMsg("Área de transferência vazia"); return; }
        pushUndo(0);
        if (!clipLines) {
            for (char c : clip) { if (c == '\n') splitLineRaw(); else insertText(string(1, c)); }
            return;
        }
        vector<string> ins;
        size_t start = 0;
        while (start < clip.size()) {
            size_t e = clip.find('\n', start);
            if (e == string::npos) { ins.push_back(clip.substr(start)); break; }
            ins.push_back(clip.substr(start, e - start));
            start = e + 1;
        }
        lines.insert(lines.begin() + cy, ins.begin(), ins.end());
        cy += (int)ins.size();
    }

    // ---- colar (bracketed paste): texto cru, sem fechamento automático ----
    void handlePaste(const Input& k) {
        if (k.key == K_PASTE_END) { inPaste = false; return; }
        if (k.key == K_CHAR) { insertText(k.text); pasteLastCR = false; }
        else if (k.key == K_ENTER) {
            if (k.text == "\n" && pasteLastCR) { pasteLastCR = false; return; }
            splitLineRaw();
            pasteLastCR = (k.text == "\r");
        } else if (k.key == K_TAB) { insertText("\t"); pasteLastCR = false; }
    }

    // ---- movimento ----
    void moveLeft() {
        if (cx > 0) cx = prevChar(lines[cy], cx);
        else if (cy > 0) { cy--; cx = (int)lines[cy].size(); }
    }
    void moveRight() {
        if (cx < (int)lines[cy].size()) cx = nextChar(lines[cy], cx);
        else if (cy + 1 < (int)lines.size()) { cy++; cx = 0; }
    }
    void moveV(int d) {
        int rx = cxToRx(lines[cy], cx);
        if (wantRx < 0) wantRx = rx;
        int ny = std::max(0, std::min((int)lines.size() - 1, cy + d));
        cy = ny;
        cx = rxToCx(lines[cy], wantRx);
    }
    void movePage(int dir) {
        int page = std::max(1, rows - 4);
        rowoff = std::max(0, std::min((int)lines.size() - 1, rowoff + dir * page));
        moveV(dir * page);
    }
    void moveHome() {
        size_t fn = lines[cy].find_first_not_of(" \t");
        int target = fn == string::npos ? 0 : (int)fn;
        cx = (cx == target) ? 0 : target;
    }
    void wordLeft() {
        while (true) {
            if (cx == 0) { if (cy > 0) { cy--; cx = (int)lines[cy].size(); } break; }
            if (!isWordByte(lines[cy][cx - 1])) cx = prevChar(lines[cy], cx); else break;
        }
        while (cx > 0 && isWordByte(lines[cy][cx - 1])) cx = prevChar(lines[cy], cx);
    }
    void wordRight() {
        string& ln = lines[cy];
        while (cx < (int)ln.size() && !isWordByte(ln[cx])) cx = nextChar(ln, cx);
        if (cx >= (int)ln.size() && cy + 1 < (int)lines.size()) { cy++; cx = 0; return; }
        while (cx < (int)ln.size() && isWordByte(ln[cx])) cx = nextChar(ln, cx);
    }

    void search() {
        auto q = prompt("Buscar" + (lastSearch.empty() ? string() : " [" + lastSearch + "]") + ": ");
        if (!q) { setMsg("Cancelado"); return; }
        if (q->empty()) { if (lastSearch.empty()) return; q = lastSearch; }
        lastSearch = *q;
        string needle = lowerAscii(*q);
        int n = (int)lines.size();
        for (int k = 0; k <= n; k++) {
            int y = (cy + k) % n;
            string hay = lowerAscii(lines[y]);
            size_t start = 0;
            if (k == 0) start = std::min((size_t)cx + 1, hay.size());
            size_t pos = hay.find(needle, start);
            if (pos != string::npos) {
                bool voltou = (k == n || y < cy);
                cy = y; cx = (int)pos;
                if (voltou) setMsg("Voltou ao início");
                return;
            }
        }
        setMsg("\"" + *q + "\" não encontrado");
    }

    void replace() {
        auto q = prompt("Substituir: ");
        if (!q || q->empty()) return;
        auto r = prompt("Por: ");
        if (!r) return;
        string needle = lowerAscii(*q);
        bool all = false, saved = false;
        int count = 0;
        for (int y = 0; y < (int)lines.size(); y++) {
            size_t pos = 0;
            while ((pos = lowerAscii(lines[y]).find(needle, pos)) != string::npos) {
                cy = y; cx = (int)pos;
                int a = all ? 1 : askYNC("Substituir esta? (S/N/T=todas, ESC=parar)", true);
                if (a == -1) { setMsg(std::to_string(count) + " substituição(ões)"); return; }
                if (a == 0) { pos += needle.size(); continue; }
                if (a == 2) all = true;
                if (!saved) { pushUndo(0); saved = true; }
                lines[y].replace(pos, needle.size(), *r);
                pos += r->size();
                count++;
            }
        }
        setMsg(std::to_string(count) + " substituição(ões)");
    }

    void toggleComment() {
        if (!lang || lang->lineComment.empty()) { setMsg("Sem comentário de linha para este tipo"); return; }
        const string& m = lang->lineComment;
        size_t p = lines[cy].find_first_not_of(" \t");
        if (p != string::npos) {
            pushUndo(0);
            if (lines[cy].compare(p, m.size(), m) == 0) {
                size_t len = m.size();
                if (p + len < lines[cy].size() && lines[cy][p + len] == ' ') len++;
                lines[cy].erase(p, len);
            } else lines[cy].insert(p, m + " ");
        }
        if (cy + 1 < (int)lines.size()) cy++;
        cx = std::min(cx, (int)lines[cy].size());
        cx = rxToCx(lines[cy], cxToRx(lines[cy], cx));
    }

    // par do parêntese sob o cursor (busca até 2000 linhas)
    bool findMatch(int& my, int& mx) const {
        if (cx >= (int)lines[cy].size()) return false;
        const string br = "([{)]}";
        size_t k = br.find(lines[cy][cx]);
        if (k == string::npos) return false;
        char self = br[k], other = br[(k + 3) % 6];
        int d = k < 3 ? 1 : -1, depth = 0, y = cy, x = cx;
        while (y >= 0 && y < (int)lines.size() && std::abs(y - cy) <= 2000) {
            for (; x >= 0 && x < (int)lines[y].size(); x += d) {
                if (lines[y][x] == self) depth++;
                else if (lines[y][x] == other && --depth == 0) { my = y; mx = x; return true; }
            }
            y += d;
            if (y >= 0 && y < (int)lines.size()) x = d > 0 ? 0 : (int)lines[y].size() - 1;
        }
        return false;
    }

    void gotoLine() {
        auto s = prompt("Ir para a linha: ");
        if (!s || s->empty()) return;
        int n = atoi(s->c_str());
        if (n < 1) n = 1;
        if (n > (int)lines.size()) n = (int)lines.size();
        cy = n - 1; cx = 0;
    }

    void showPos() {
        setMsg("linha " + std::to_string(cy + 1) + "/" + std::to_string(lines.size()) + ", coluna " +
               std::to_string(cxToRx(lines[cy], cx) + 1));
    }

    void quit() {
        if (dirty) {
            int a = askYNC("Salvar alterações? (S=sim, N=não, ESC=cancelar)");
            if (a == -1) { setMsg("Cancelado"); return; }
            if (a == 1 && !save(false)) return;
        }
        quitting = true;
    }

    // ---- ajuda ----
    void showHelp() {
        static const vector<string> H = {
            "NANICO " + string(VERSION) + " - atalhos",
            "",
            "ARQUIVO",
            " ^S  Salvar",
            " ^O  Salvar como...",
            " ^X  Sair",
            "",
            "EDICAO",
            " ^K  Cortar linha(s)",
            " ^U  Colar",
            " ^Z  Desfazer",
            " ^Y  Refazer",
            " Tab / Shift+Tab  indenta / desindenta",
            "",
            "NAVEGACAO",
            " ^W  Buscar (Enter repete)",
            " ^R  Substituir",
            " ^Q  Comentar/descomentar",
            " ^B  Marcar selecao (ESC cancela)",
            "     ^C copia, ^K corta, Tab indenta",
            " ^P  Abrir outro arquivo",
            " ^F  Proximo arquivo",
            " ^T  ou ^_  Ir para a linha",
            " ^A  Inicio da linha",
            " ^E  Fim da linha",
            " PgUp/PgDn ou ^V  Pagina",
            " Ctrl+setas  Palavra",
            " ^L  Numeros de linha liga/desliga",
            " ^C  Posicao do cursor",
            "",
            "FECHAMENTO AUTOMATICO",
            " ( [ { \" ' `  fecham sozinhos",
            " <div>  vira  <div></div>",
            "   (html, xml, jsx, vue, php)",
            " Backspace no meio do par",
            "   apaga os dois",
            " Enter entre { } ou entre",
            "   <tag></tag> abre bloco",
            " \"\"\" fecha em Python",
            " Colar texto nao dispara nada",
            "",
        };
        size_t pos = 0;
        while (true) {
            getSize(rows, cols);
            int per = std::max(1, rows - 1);
            string out = "\x1b[?25l\x1b[2J";
            for (int i = 0; i < per && pos + i < H.size(); i++)
                out += "\x1b[" + std::to_string(i + 1) + ";1H" + fitStr(H[pos + i], cols).substr(0, std::string::npos);
            bool more = pos + per < H.size();
            out += "\x1b[" + std::to_string(rows) + ";1H\x1b[7m" +
                   fitStr(more ? " Espaco: proxima pagina | outra tecla: voltar" : " Pressione uma tecla para voltar", cols) +
                   "\x1b[0m";
            writeAll(out);
            Input in;
            while (true) {
                in = readInput();
                if (in.key != K_NONE) break;
                if (pollResize()) break;
            }
            if (in.key == K_NONE) continue;  // redimensionou
            if (more && in.key == K_CHAR && in.text == " ") { pos += per; continue; }
            break;
        }
    }

    // ---- desenho ----
    int gutterWidth() const {
        if (!numbers) return 0;
        int w = digitsOf((int)lines.size()) + 1;
        return (cols - w < 20) ? 0 : w;
    }

    void scroll() {
        int textRows = std::max(1, rows - 3);
        if (cy < rowoff) rowoff = cy;
        if (cy >= rowoff + textRows) rowoff = cy - textRows + 1;
        int rx = cxToRx(lines[cy], cx);
        int width = std::max(1, cols - gutterWidth());
        if (rx < coloff) coloff = rx;
        if (rx >= coloff + width) coloff = rx - width + 1;
    }

    void drawRow(string& out, const string& line, int width, int mark, int s0, int s1, int& st) {
        string r = renderLine(line);
        auto h = highlightLine(r, lang, st);
        int col = 0;
        unsigned char cur = 0;
        for (size_t b = 0; b < r.size();) {
            size_t e = b + 1;
            while (e < r.size() && isCont(r[e])) e++;
            int w = charWidth(r, b);
            if (col >= coloff && col + w <= coloff + width) {
                if (h[b] != cur) {
                    out += h[b] ? "\x1b[" + std::to_string((int)h[b]) + "m" : string("\x1b[0m");
                    cur = h[b];
                }
                bool inv = col == mark || (col >= s0 && col < s1);
                if (inv) out += "\x1b[7m";
                out.append(r, b, e - b);
                if (inv) out += "\x1b[27m";
            } else if (col < coloff && col + w > coloff) out += ' ';
            col += w;
            b = e;
            if (col >= coloff + width) break;
        }
        if (cur) out += "\x1b[0m";
    }

    void refresh() {
        getSize(rows, cols);
        if (rows < 5) rows = 5;
        if (cols < 10) cols = 10;
        cy = std::max(0, std::min((int)lines.size() - 1, cy));
        cx = std::max(0, std::min((int)lines[cy].size(), cx));
        scroll();
        int textRows = rows - 3;
        int gw = gutterWidth();
        int width = cols - gw;
        string out = "\x1b[?25l\x1b[H";

        // título
        int rx = cxToRx(lines[cy], cx);
        string left = " Nanico " + tag + " " + (filename.empty() ? string("[Sem nome]") : filename) + (dirty ? " *" : "");
        string right = (lang && cols >= 45 ? lang->name + "  " : string()) + "L" + std::to_string(cy + 1) + "/" +
                       std::to_string(lines.size()) + " C" + std::to_string(rx + 1) + " ";
        int rw = dispWidth(right);
        string title = fitStr(left, std::max(0, cols - rw)) + right;
        out += "\x1b[7m" + fitStr(title, cols) + "\x1b[0m";

        // texto
        int my = -1, mx = 0;
        findMatch(my, mx);
        int st = 0;
        for (int y = 0; lang && y < rowoff; y++) highlightLine(lines[y], lang, st);
        int y0 = -1, x0 = 0, y1 = -1, x1 = 0;
        if (sel) bounds(y0, x0, y1, x1);
        for (int y = 0; y < textRows; y++) {
            out += "\x1b[" + std::to_string(y + 2) + ";1H";
            int fy = rowoff + y;
            if (fy < (int)lines.size()) {
                if (gw) {
                    string num = std::to_string(fy + 1);
                    out += (fy == cy ? "\x1b[93m" : "\x1b[90m") + string(gw - 1 - num.size(), ' ') + num + " \x1b[0m";
                }
                drawRow(out, lines[fy], width, fy == my ? cxToRx(lines[fy], mx) : -1,
                        sel && fy >= y0 && fy <= y1 ? (fy == y0 ? cxToRx(lines[fy], x0) : 0) : 0,
                        sel && fy >= y0 && fy <= y1 ? (fy == y1 ? cxToRx(lines[fy], x1) : 1 << 30) : 0, st);
            } else {
                out += "\x1b[90m~\x1b[0m";
            }
            out += "\x1b[K";
        }

        // mensagem / prompt
        out += "\x1b[" + std::to_string(rows - 1) + ";1H\x1b[K";
        int promptCol = 0;
        if (prompting) {
            string t = tailStr(promptLabel + promptInput, cols - 1);
            out += t;
            promptCol = dispWidth(t);
        } else if (msgShown && !msg.empty()) {
            out += "\x1b[1m" + fitStr("[ " + msg + " ]", std::min(cols, dispWidth(msg) + 4)) + "\x1b[0m";
        }

        // barra de atalhos
        out += "\x1b[" + std::to_string(rows) + ";1H\x1b[7m" +
               fitStr(" ^G Ajuda  ^O Salvar  ^X Sair  ^W Buscar  ^K Cortar  ^U Colar  ^Z Desfazer", cols) + "\x1b[0m";

        // cursor
        if (prompting) out += "\x1b[" + std::to_string(rows - 1) + ";" + std::to_string(promptCol + 1) + "H";
        else out += "\x1b[" + std::to_string(cy - rowoff + 2) + ";" + std::to_string(gw + rx - coloff + 1) + "H";
        out += "\x1b[?25h";
        writeAll(out);
    }

    // ---- laço principal ----
    void process(const Input& k) {
        if (inPaste) { handlePaste(k); return; }
        if (k.key == K_PASTE_BEGIN) { if (sel) deleteSel(); pushUndo(0); inPaste = true; pasteLastCR = false; wantRx = -1; return; }
        bool typing = (k.key == K_CHAR);
        bool deleting = (k.key == K_BACKSPACE || k.key == K_DEL || k.key == 4);
        if (!typing && !deleting) lastEdit = 0;
        bool vertical = (k.key == K_UP || k.key == K_DOWN || k.key == K_PGUP || k.key == K_PGDN || k.key == 16 ||
                         k.key == 14 || k.key == 22);
        if (!vertical) wantRx = -1;
        if (k.key != 11) cutChain = false;
        msgShown = false;
        if (k.key == 2) { sel = !sel; ax = cx; ay = cy; setMsg(sel ? "Marcando (ESC cancela)" : ""); return; }
        if (sel) {
            if (k.key == K_ESC) { sel = false; return; }
            if (k.key == 3) { copySel(); sel = false; setMsg("Copiado"); return; }
            if (k.key == 11) { copySel(); deleteSel(); return; }
            if (k.key == K_BACKSPACE || k.key == K_DEL || k.key == 4) { deleteSel(); return; }
            if (k.key == K_TAB || k.key == K_STAB || k.key == 17) { blockOp(k.key); return; }
            if (k.key == K_CHAR || k.key == K_ENTER || k.key == 21) deleteSel();
            if (k.key == 18 || k.key == 25 || k.key == 26) sel = false;
        }
        switch (k.key) {
            case 6: request = 1; break;             // ^F
            case 16: request = 2; break;            // ^P
            case K_CHAR: typeChar(k.text); break;
            case K_ENTER: typeEnter(); break;
            case K_TAB: tab(); break;
            case K_STAB: untab(); break;
            case K_BACKSPACE: backspace(); break;
            case K_DEL: case 4: del(); break;
            case K_LEFT: moveLeft(); break;
            case K_RIGHT: moveRight(); break;
            case K_UP: moveV(-1); break;
            case K_DOWN: case 14: moveV(1); break;
            case K_PGUP: movePage(-1); break;
            case K_PGDN: case 22: movePage(1); break;
            case K_HOME: case 1: moveHome(); break;
            case K_END: case 5: cx = (int)lines[cy].size(); break;
            case K_CLEFT: wordLeft(); break;
            case K_CRIGHT: wordRight(); break;
            case 24: quit(); break;                 // ^X
            case 15: save(true); break;             // ^O
            case 19: save(false); break;            // ^S
            case 23: search(); break;               // ^W
            case 11: cutLine(); break;              // ^K
            case 21: pasteClip(); break;            // ^U
            case 26: doUndo(); break;               // ^Z
            case 25: doRedo(); break;               // ^Y
            case 7: showHelp(); break;              // ^G
            case 12: numbers = !numbers; break;  // ^L
            case 3: showPos(); break;               // ^C
            case 20: case 31: gotoLine(); break;    // ^T ou ^_
            case 18: replace(); break;              // ^R
            case 17: toggleComment(); break;        // ^Q
            default: break;
        }
    }

    void run() {
        bool need = true;
        while (!quitting && !request) {
            if (pollResize()) need = true;
            if (need) { refresh(); need = false; }
            Input k = readInput();
            if (k.key == K_NONE) {
                if (msgShown && time(nullptr) - msgTime >= MSG_SECS) { msgShown = false; need = true; }
                continue;
            }
            process(k);
            need = true;
        }
    }
};

static vector<std::unique_ptr<Editor>> g_docs;
static void emergency() {
    int sig = g_kill;
    g_kill = 0;
    for (size_t i = 0; i < g_docs.size(); i++) {
        Editor& d = *g_docs[i];
        if (!d.dirty) continue;
        string base = d.filename.empty() ? string("nanico") : d.filename;
        d.writeFile(base + ".salvo-" + std::to_string(time(nullptr)) + "-" + std::to_string(i));
    }
    disableRaw();
    _exit(128 + sig);
}

static bool openDoc(const string& path, string& err) {
    auto d = std::make_unique<Editor>();
    if (!path.empty() && !d->load(path, err)) return false;
    g_docs.push_back(std::move(d));
    return true;
}

static void loadConfig() {  // ~/.nanicorc: tab=4, indent=4, numeros=1
    const char* home = getenv("HOME");
    if (!home) return;
    FILE* f = fopen((string(home) + "/.nanicorc").c_str(), "r");
    if (!f) return;
    char line[128];
    while (fgets(line, sizeof line, f)) {
        int v;
        if (sscanf(line, " tab = %d", &v) == 1) TAB_STOP = std::max(1, std::min(16, v));
        else if (sscanf(line, " indent = %d", &v) == 1) INDENT = std::max(1, std::min(16, v));
        else if (sscanf(line, " numeros = %d", &v) == 1) Editor::numbers = v != 0;
    }
    fclose(f);
}

int main(int argc, char** argv) {
    vector<string> paths;
    int startLine = 0;
    for (int i = 1; i < argc; i++) {
        string a = argv[i];
        if (a == "-v" || a == "--versao" || a == "--version") { printf("nanico %s\n", VERSION); return 0; }
        if (a == "-h" || a == "--ajuda" || a == "--help") {
            printf("Nanico %s - editor de texto estilo nano, com fechamento automatico.\n"
                   "Uso: nanico [+LINHA] [arquivo]\n"
                   "Dentro do editor, ^G mostra os atalhos.\n", VERSION);
            return 0;
        }
        if (a.size() > 1 && a[0] == '+' && isdigit((unsigned char)a[1])) startLine = atoi(a.c_str() + 1);
        else paths.push_back(a);
    }
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        fprintf(stderr, "nanico: precisa rodar em um terminal.\n");
        return 1;
    }
    loadConfig();
    if (paths.empty()) paths.push_back("");
    for (auto& p : paths) {
        string err;
        if (!openDoc(p, err)) { fprintf(stderr, "nanico: %s: %s\n", p.c_str(), err.c_str()); return 1; }
    }
    if (startLine > 0) g_docs[0]->cy = std::min(startLine, (int)g_docs[0]->lines.size()) - 1;
    atexit(disableRaw);
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sigemptyset(&sa.sa_mask);
    sa.sa_handler = onWinch;
    sigaction(SIGWINCH, &sa, nullptr);
    sa.sa_handler = onFatal;
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGHUP, &sa, nullptr);
    enableRaw();
    size_t at = 0;
    while (!g_docs.empty()) {
        Editor& E = *g_docs[at];
        Editor::tag = "[" + std::to_string(at + 1) + "/" + std::to_string(g_docs.size()) + "]";
        E.run();
        if (E.quitting) {
            g_docs.erase(g_docs.begin() + at);
            if (at >= g_docs.size()) at = 0;
            continue;
        }
        int req = E.request;
        E.request = 0;
        if (req == 1) at = (at + 1) % g_docs.size();
        else {
            auto p = E.prompt("Abrir: ");
            if (!p || p->empty()) continue;
            size_t i = 0;
            while (i < g_docs.size() && g_docs[i]->filename != *p) i++;
            string err;
            if (i < g_docs.size() || openDoc(*p, err)) at = i;
            else E.setMsg("Erro: " + err);
        }
    }
    disableRaw();
    return 0;
}
