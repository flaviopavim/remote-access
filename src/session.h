#pragma once
// O que host e visualizador têm em comum: enlace cifrado, arquivos e área de transferência.
#include "net.h"

struct DirEntry { bool dir; uint64_t size; std::wstring name; };

struct Settings {
    std::wstring server;
    std::string id, token, password;
    bool lanPassword = false;  // exigir senha também na rede local
};

// Transferência de arquivos, igual nos dois sentidos.
class FileTransfer {
    Reliable& stream;
    std::mutex m;
    std::deque<std::pair<std::wstring, std::wstring>> queue;  // origem, pasta de destino
    FILE* in = nullptr;
    FILE* out = nullptr;
    uint64_t inTotal = 0, inDone = 0, outTotal = 0, outDone = 0;
    std::wstring inName, outPath, outName;
    std::vector<DirEntry> listing;
    double lastReport = 0;

    void report(const std::wstring& text, bool force = false) {
        if (!force && nowMs() - lastReport < 300) return;
        lastReport = nowMs();
        if (onStatus) onStatus(text);
    }
    void error(const std::wstring& text) {
        stream.push(Writer(F_ERROR).str(narrow(text)).b);
    }
    static std::wstring percent(uint64_t done, uint64_t total) {
        return std::to_wstring(total ? done * 100 / total : 100) + L"%";
    }

    static std::wstring downloads() {
        PWSTR p = nullptr;
        std::wstring s = exeDir();
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &p))) s = std::wstring(p) + L"\\";
        CoTaskMemFree(p);
        return s;
    }

    void sendListing(const std::wstring& path) {
        if (path.empty()) {
            DWORD mask = GetLogicalDrives();
            for (int i = 0; i < 26; i++)
                if (mask >> i & 1) {
                    std::string d = { char('A' + i), ':', '\\' };
                    stream.push(Writer(F_ENTRY).u8(1).u64(0).str(d).b);
                }
        } else {
            WIN32_FIND_DATAW f;
            HANDLE h = FindFirstFileW((path + L"*").c_str(), &f);
            int count = 0;
            if (h != INVALID_HANDLE_VALUE) {
                do {
                    if (!wcscmp(f.cFileName, L".") || !wcscmp(f.cFileName, L"..")) continue;
                    if (f.dwFileAttributes & FILE_ATTRIBUTE_SYSTEM) continue;
                    uint64_t size = (uint64_t)f.nFileSizeHigh << 32 | f.nFileSizeLow;
                    std::string name = narrow(f.cFileName);
                    stream.push(Writer(F_ENTRY).u8((f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? 1 : 0).u64(size).str(name).b);
                } while (++count < 5000 && FindNextFileW(h, &f));
                FindClose(h);
            }
        }
        stream.push(Writer(F_LISTEND).str(narrow(path)).b);
    }

    void beginReceive(uint64_t size, const std::wstring& dir, std::wstring name) {
        abortReceive();
        // o nome vem do outro lado: nunca pode conter caminho
        size_t cut = name.find_last_of(L"\\/:");
        if (cut != std::wstring::npos) name = name.substr(cut + 1);
        if (name.empty() || name == L"." || name == L"..") name = L"arquivo";
        std::wstring base = dir.empty() ? downloads() : dir;
        if (base.back() != L'\\') base += L'\\';
        size_t dot = name.find_last_of(L'.');
        std::wstring stem = name.substr(0, dot), ext = dot == std::wstring::npos ? L"" : name.substr(dot);
        outPath = base + name;
        for (int i = 1; GetFileAttributesW(outPath.c_str()) != INVALID_FILE_ATTRIBUTES && i < 1000; i++)
            outPath = base + stem + L" (" + std::to_wstring(i) + L")" + ext;
        outName = name;
        outTotal = size;
        outDone = 0;
        if (_wfopen_s(&out, (outPath + L".part").c_str(), L"wb")) {
            out = nullptr;
            error(L"não foi possível gravar " + name);
        }
    }
    void abortReceive() {
        if (!out) return;
        fclose(out);
        out = nullptr;
        DeleteFileW((outPath + L".part").c_str());
    }

public:
    std::function<void(const std::wstring&)> onStatus;
    std::function<void(const std::wstring&, const std::vector<DirEntry>&)> onListing;

    explicit FileTransfer(Reliable& r) : stream(r) {}
    ~FileTransfer() {
        if (in) fclose(in);
        abortReceive();
    }

    void send(const std::wstring& path, const std::wstring& destDir) {
        std::lock_guard<std::mutex> lock(m);
        queue.push_back({ path, destDir });
    }
    void requestList(const std::wstring& path) { stream.push(Writer(F_LIST).str(narrow(path)).b); }
    void requestFile(const std::wstring& path) { stream.push(Writer(F_GET).str(narrow(path)).b); }

    // Alimenta o fluxo conforme ele esvazia.
    void tick() {
        std::lock_guard<std::mutex> lock(m);
        while (stream.queued() < 1024) {
            if (!in) {
                if (queue.empty()) return;
                auto job = queue.front();
                queue.pop_front();
                inName = job.first.substr(job.first.find_last_of(L'\\') + 1);
                if (_wfopen_s(&in, job.first.c_str(), L"rb")) {
                    in = nullptr;
                    report(L"Não foi possível abrir " + inName, true);
                    error(L"não foi possível abrir " + inName);
                    continue;
                }
                _fseeki64(in, 0, SEEK_END);
                inTotal = _ftelli64(in);
                _fseeki64(in, 0, SEEK_SET);
                inDone = 0;
                std::string dir = narrow(job.second);
                stream.push(Writer(F_BEGIN).u64(inTotal).u16((uint16_t)dir.size()).str(dir).str(narrow(inName)).b);
            }
            uint8_t buf[CHUNK];
            size_t n = fread(buf, 1, sizeof(buf), in);
            if (n) {
                stream.push(Writer(F_DATA).raw(buf, n).b);
                inDone += n;
                report(L"Enviando " + inName + L" " + percent(inDone, inTotal));
            }
            if (n < sizeof(buf)) {
                fclose(in);
                in = nullptr;
                stream.push(Writer(F_END).b);
            }
        }
    }

    void onMessage(const Bytes& msg) {
        Reader r(msg.data(), msg.size());
        uint8_t type = r.u8();
        std::lock_guard<std::mutex> lock(m);
        if (type == F_LIST) sendListing(widen(r.rest()));
        else if (type == F_ENTRY) {
            DirEntry e;
            e.dir = r.u8() != 0;
            e.size = r.u64();
            e.name = widen(r.rest());
            if (listing.size() < 6000) listing.push_back(e);
        } else if (type == F_LISTEND) {
            if (onListing) onListing(widen(r.rest()), listing);
            listing.clear();
        } else if (type == F_GET) queue.push_back({ widen(r.rest()), L"" });
        else if (type == F_BEGIN) {
            uint64_t size = r.u64();
            uint16_t len = r.u16();
            std::string rest = r.rest();
            if (len <= rest.size()) beginReceive(size, widen(rest.substr(0, len)), widen(rest.substr(len)));
        } else if (type == F_DATA && out) {
            if (fwrite(r.p, 1, r.n, out) != r.n) {
                abortReceive();
                error(L"disco cheio ao gravar " + outName);
                return;
            }
            outDone += r.n;
            report(L"Recebendo " + outName + L" " + percent(outDone, outTotal));
        } else if (type == F_END && out) {
            bool ok = fclose(out) == 0 && outDone == outTotal;
            out = nullptr;
            if (ok && MoveFileW((outPath + L".part").c_str(), outPath.c_str())) {
                report(L"Recebido: " + outPath, true);
                logLine("arquivo recebido: %s (%llu bytes)", narrow(outPath).c_str(), outDone);
                stream.push(Writer(F_DONE).str(narrow(outName)).b);
            } else {
                DeleteFileW((outPath + L".part").c_str());
                error(L"arquivo incompleto: " + outName);
            }
        } else if (type == F_DONE) report(L"Enviado: " + widen(r.rest()), true);
        else if (type == F_ERROR) report(L"Erro no outro lado: " + widen(r.rest()), true);
    }
};

// Texto copiado em um lado aparece no outro.
struct ClipboardSync {
    std::mutex m;
    std::wstring current;
    std::string incoming;
    HWND owner = nullptr;  // janela dona da área de transferência

    void localChanged(HWND hwnd, Reliable& ctrl) {
        if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(hwnd)) return;
        std::wstring text;
        HANDLE h = GetClipboardData(CF_UNICODETEXT);
        if (h) {
            const wchar_t* p = (const wchar_t*)GlobalLock(h);
            if (p) text.assign(p, wcsnlen(p, GlobalSize(h) / 2));
            GlobalUnlock(h);
        }
        CloseClipboard();
        std::lock_guard<std::mutex> lock(m);
        if (text.empty() || text == current || text.size() > 200000) return;
        current = text;
        std::string s = narrow(text);
        for (size_t i = 0; i < s.size(); i += CHUNK) {
            std::string part = s.substr(i, CHUNK);
            ctrl.push(Writer(C_CLIP).u8(i + part.size() >= s.size()).str(part).b);
        }
    }
    void remote(Reader& r) {
        bool last = r.u8() != 0;
        std::wstring text;
        {
            // a trava não pode estar presa ao abrir a área de transferência
            std::lock_guard<std::mutex> lock(m);
            if (incoming.size() < 1000000) incoming += r.rest();
            if (!last) return;
            text = widen(incoming);
            incoming.clear();
            if (text == current) return;
            current = text;
        }
        if (!OpenClipboard(owner)) return;
        EmptyClipboard();
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * 2);
        if (h) {
            memcpy(GlobalLock(h), text.c_str(), (text.size() + 1) * 2);
            GlobalUnlock(h);
            if (!SetClipboardData(CF_UNICODETEXT, h)) GlobalFree(h);
        }
        CloseClipboard();
    }
};

struct Link {
    Channel ch;
    Reliable ctrl{ 0 }, file{ 1 };
    FileTransfer files{ file };
    std::atomic<double> rtt{ 60 };
    double lastPing = 0;
    std::function<void(const Bytes&)> onCtrl;

    Link(UdpSocket* s, const Bytes& txKey, const Bytes& rxKey) : ch(s, txKey, rxKey) {}

    // Trata ping e fluxos confiáveis. Retorna false se o tipo é de outra camada.
    bool common(uint8_t type, Reader r, const sockaddr_in6& from) {
        if (type == P_PING) {
            uint64_t t = r.u64();
            ch.sendTo(Writer(P_PONG).u64(t).b, from);
        } else if (type == P_PONG) {
            double sample = nowMs() - r.u64() / 1000.0;
            if (sample >= 0 && sample < 5000) rtt = rtt * 0.8 + sample * 0.2;
        } else if (type == P_REL) {
            uint8_t id = r.u8();
            uint32_t seq = r.u32();
            if (!r.ok) return true;
            if (id == 0) ctrl.onData(seq, r.rest(), [this](const Bytes& b) { if (onCtrl && !b.empty()) onCtrl(b); });
            else file.onData(seq, r.rest(), [this](const Bytes& b) { files.onMessage(b); });
        } else if (type == P_ACK) {
            uint8_t id = r.u8();
            uint32_t upTo = r.u32();
            uint64_t bits = r.u64();
            if (r.ok) (id == 0 ? ctrl : file).onAck(upTo, bits);
        } else return false;
        return true;
    }
    static Bytes ping() { return Writer(P_PING).u64((uint64_t)(nowMs() * 1000)).b; }

    void tick() {
        if (nowMs() - lastPing > 500) {
            lastPing = nowMs();
            ch.send(ping());
        }
        files.tick();
        ctrl.tick(ch, rtt);
        file.tick(ch, rtt);
    }
};

// Chaves das duas direções e a chave derivada da senha, a partir do segredo ECDH.
struct SessionKeys {
    Bytes c2h, h2c, pass;
    SessionKeys(const Bytes& secret, const std::string& id, const std::string& sid,
                const std::string& viewerPub, const std::string& hostPub, const std::string& password) {
        Bytes t = sha256("ra1|" + id + "|" + sid + "|" + viewerPub + "|" + hostPub);
        std::string ts((char*)t.data(), t.size());
        c2h = hmac256(secret, "c2h" + ts);
        h2c = hmac256(secret, "h2c" + ts);
        pass = passwordKey(password, t);
    }
};
