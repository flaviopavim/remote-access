// Ponte (acesso remoto): janela principal. O mesmo programa é controlado e controla.
#include "host.h"
#include "viewer.h"

#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' \
version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace {

enum { E_SERVER = 10, B_SAVE, B_COPY, B_NEWPASS, E_REMOTE, E_PASS, B_CONNECT, L_NEAR, B_SEARCH, B_SHORTCUT };
const UINT WM_HOST_STATUS = WM_APP + 10, WM_HOST_TAKEN = WM_APP + 11, WM_FOUND = WM_APP + 12;
// o instalador usa WM_QUIT_APP para fechar de verdade (WM_CLOSE só esconde)
const UINT WM_TRAY = WM_APP + 13, WM_QUIT_APP = WM_APP + 20, WM_SHOW_APP = WM_APP + 21;
const wchar_t* const RUN_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
enum { M_OPEN = 1, M_STARTUP, M_QUIT };
// Posições em pixels a 100%; S() ajusta à escala da tela.
const int WIDTH = 860, HEIGHT = 552;

Host host;
Settings settings;
std::wstring iniPath, hostStatus = L"Iniciando...";
HWND mainWindow;
std::vector<LanPeer> nearby;
bool searching = false;

std::wstring readIni(const wchar_t* key) {
    wchar_t buf[1024];
    GetPrivateProfileStringW(L"acesso", key, L"", buf, 1024, iniPath.c_str());
    return buf;
}
void writeIni(const wchar_t* key, const std::wstring& value) {
    WritePrivateProfileStringW(L"acesso", key, value.c_str(), iniPath.c_str());
}

std::string randomText(const char* alphabet, int n) {
    std::string s;
    size_t len = strlen(alphabet);
    while ((int)s.size() < n) {
        uint8_t b;
        randomBytes(&b, 1);
        if (b < 256 - 256 % len) s += alphabet[b % len];
    }
    return s;
}
std::string newId() { return randomText("123456789", 1) + randomText("0123456789", 8); }
std::string newPassword() { return randomText("abcdefghjkmnpqrstuvwxyz23456789", 6); }

void loadSettings() {
    settings.server = readIni(L"servidor");
    settings.id = narrow(readIni(L"id"));
    settings.token = narrow(readIni(L"token"));
    settings.password = narrow(readIni(L"senha"));
    settings.lanPassword = readIni(L"senha_na_rede") == L"1";
    if (settings.id.size() != 9) settings.id = newId();
    if (settings.token.size() != 64) settings.token = randomText("0123456789abcdef", 64);
    if (settings.password.empty()) settings.password = newPassword();
    writeIni(L"id", widen(settings.id));
    writeIni(L"token", widen(settings.token));
    writeIni(L"senha", widen(settings.password));
}

std::string formatId(const std::string& id) {
    return id.size() == 9 ? id.substr(0, 3) + " " + id.substr(3, 3) + " " + id.substr(6) : id;
}
std::wstring text(int id) {
    wchar_t buf[1024] = {};
    GetDlgItemTextW(mainWindow, id, buf, 1024);
    std::wstring s = buf;
    while (!s.empty() && s.back() == L' ') s.pop_back();
    while (!s.empty() && s.front() == L' ') s.erase(s.begin());
    return s;
}

int S(int v) { return ui::scale(mainWindow, v); }
RECT box(int x, int y, int w, int h) { return { S(x), S(y), S(x + w), S(y + h) }; }
void repaint() { InvalidateRect(mainWindow, nullptr, FALSE); }

void layout() {
    struct Place { int id, x, y, w, h, fontPx; };
    static const Place places[] = {
        { B_COPY, 36, 244, 120, 34, 15 },    { B_NEWPASS, 166, 244, 120, 34, 15 },
        { E_REMOTE, 48, 372, 346, 24, 18 },  { E_PASS, 48, 432, 346, 24, 18 },
        { B_CONNECT, 36, 478, 370, 40, 15 }, { L_NEAR, 458, 140, 366, 196, 15 },
        { B_SEARCH, 458, 344, 178, 34, 15 }, { B_SHORTCUT, 646, 344, 178, 34, 15 },
        { E_SERVER, 470, 476, 244, 22, 15 },
        { B_SAVE, 734, 470, 90, 34, 15 } };
    for (auto& p : places) {
        HWND c = GetDlgItem(mainWindow, p.id);
        SendMessageW(c, WM_SETFONT, (WPARAM)ui::font(S(p.fontPx)), TRUE);
        MoveWindow(c, S(p.x), S(p.y), S(p.w), S(p.h), TRUE);
    }
    SendDlgItemMessageW(mainWindow, L_NEAR, LB_SETITEMHEIGHT, 0, S(48));
}

void createControls(HWND w) {
    auto edit = [&](int id, const std::wstring& value, DWORD style) {
        CreateWindowExW(0, L"EDIT", value.c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | style, 0, 0, 10, 10,
                        w, (HMENU)(INT_PTR)id, nullptr, nullptr);
    };
    ui::makeButton(w, B_COPY, L"Copiar");
    ui::makeButton(w, B_NEWPASS, L"Nova senha");
    edit(E_REMOTE, readIni(L"ultimo"), 0);
    edit(E_PASS, L"", ES_PASSWORD);
    ui::makeButton(w, B_CONNECT, L"Conectar");
    CreateWindowExW(0, L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP | LBS_NOTIFY | LBS_OWNERDRAWFIXED |
                    LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT, 0, 0, 10, 10, w, (HMENU)L_NEAR, nullptr, nullptr);
    ui::makeButton(w, B_SEARCH, L"Procurar");
    ui::makeButton(w, B_SHORTCUT, L"Criar atalho");
    edit(E_SERVER, settings.server, 0);
    ui::makeButton(w, B_SAVE, L"Salvar");
    SendDlgItemMessageW(w, E_SERVER, EM_SETCUEBANNER, TRUE, (LPARAM)L"https://seusite.com/signal.php");
    SendDlgItemMessageW(w, E_REMOTE, EM_SETCUEBANNER, TRUE, (LPARAM)L"000 000 000");
}

void paintMain(HWND w) {
    ui::Paint p(w);
    HDC dc = p.dc;
    ui::fill(dc, p.rc, ui::BG);

    // cabeçalho
    ui::fill(dc, { 0, 0, p.rc.right, S(76) }, ui::INDIGO);
    HICON logo = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, S(46), S(46), LR_SHARED);
    DrawIconEx(dc, S(18), S(15), logo, S(46), S(46), 0, nullptr, DI_NORMAL);
    ui::text(dc, L"Ponte", box(74, 12, 300, 34), ui::font(S(24), FW_BOLD), ui::WHITE);
    ui::text(dc, L"Arraste arquivos para cá para enviar a quem está acessando", box(74, 44, 430, 20),
             ui::font(S(13)), ui::shade(ui::INDIGO, 72));
    bool connected = hostStatus.rfind(L"Conectado", 0) == 0;
    bool ready = hostStatus.rfind(L"Pronto", 0) == 0;
    ui::round(dc, box(520, 22, 320, 32), S(16), ui::shade(ui::INDIGO, -28));
    ui::round(dc, box(532, 33, 10, 10), S(5), connected ? ui::PINK : ready ? ui::GREEN : ui::AMBER);
    ui::text(dc, hostStatus, box(550, 22, 280, 32), ui::font(S(13), FW_SEMIBOLD), ui::WHITE,
             DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    auto card = [&](int x, int y, int cw, int ch, COLORREF accent, const wchar_t* title) {
        ui::round(dc, box(x, y, cw, ch), S(14), ui::CARD);
        ui::round(dc, box(x + 20, y + 18, 6, 18), S(3), accent);
        ui::text(dc, title, box(x + 36, y + 14, cw - 50, 26), ui::font(S(15), FW_BOLD), ui::INK);
    };
    card(16, 92, 410, 202, ui::TEAL, L"Este computador");
    ui::text(dc, L"SEU ID", box(36, 138, 60, 40), ui::font(S(12), FW_SEMIBOLD), ui::MUTED);
    ui::text(dc, widen(formatId(settings.id)), box(108, 138, 300, 40), ui::font(S(32), FW_BOLD, L"Consolas"), ui::TEAL);
    ui::text(dc, L"SENHA", box(36, 188, 60, 40), ui::font(S(12), FW_SEMIBOLD), ui::MUTED);
    ui::text(dc, widen(settings.password), box(108, 188, 300, 40), ui::font(S(26), FW_BOLD, L"Consolas"), ui::INK);

    card(16, 310, 410, 226, ui::ORANGE, L"Acessar outro computador");
    ui::text(dc, L"ID DO OUTRO COMPUTADOR", box(36, 350, 250, 16), ui::font(S(11), FW_SEMIBOLD), ui::MUTED);
    ui::round(dc, box(36, 366, 370, 36), S(8), ui::FIELD);
    ui::text(dc, L"SENHA (só pela internet)", box(36, 410, 250, 16), ui::font(S(11), FW_SEMIBOLD), ui::MUTED);
    ui::round(dc, box(36, 426, 370, 36), S(8), ui::FIELD);

    card(438, 92, 406, 302, ui::VIOLET, L"Na sua rede");
    ui::text(dc, L"duplo clique conecta, sem senha", box(580, 106, 244, 26), ui::font(S(12)), ui::MUTED,
             DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

    card(438, 410, 406, 126, ui::BLUE, L"Pela internet (opcional)");
    ui::text(dc, L"Endereço do signal.php", box(458, 450, 250, 16), ui::font(S(11), FW_SEMIBOLD), ui::MUTED);
    ui::round(dc, box(458, 469, 266, 36), S(8), ui::FIELD);
}

void drawPeer(const DRAWITEMSTRUCT& d) {
    RECT r = d.rcItem;
    ui::fill(d.hDC, r, ui::CARD);
    int i = (int)d.itemID;
    if (i < 0 || i >= (int)nearby.size()) return;
    RECT item = { r.left, r.top + S(2), r.right, r.bottom - S(2) };
    ui::round(d.hDC, item, S(8), (d.itemState & ODS_SELECTED) ? ui::shade(ui::VIOLET, 82) : ui::FIELD);
    static const COLORREF colors[] = { ui::VIOLET, ui::PINK, ui::BLUE, ui::TEAL, ui::ORANGE };
    RECT icon = { item.left + S(8), item.top + S(6), item.left + S(40), item.top + S(38) };
    ui::round(d.hDC, icon, S(16), colors[i % 5]);
    ui::text(d.hDC, nearby[i].name.substr(0, 1), icon, ui::font(S(15), FW_BOLD), ui::WHITE, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    ui::text(d.hDC, nearby[i].name, { item.left + S(52), item.top + S(3), item.right - S(8), item.top + S(24) },
             ui::font(S(14), FW_SEMIBOLD), ui::INK);
    ui::text(d.hDC, widen(formatId(nearby[i].id)), { item.left + S(52), item.top + S(23), item.right - S(8), item.bottom - S(2) },
             ui::font(S(13)), ui::MUTED);
}

// Busca em segundo plano para não travar a janela.
void searchNearby() {
    if (searching) return;
    searching = true;
    SetDlgItemTextW(mainWindow, B_SEARCH, L"Procurando...");
    std::thread([w = mainWindow, mine = settings.id] {
        auto* list = new std::vector<LanPeer>(lanSearch(900));
        list->erase(std::remove_if(list->begin(), list->end(), [&](const LanPeer& p) { return p.id == mine; }), list->end());
        if (!PostMessageW(w, WM_FOUND, 0, (LPARAM)list)) delete list;
    }).detach();
}

void copyAccess() {
    std::wstring s = L"ID: " + widen(formatId(settings.id)) + L"\r\nSenha: " + widen(settings.password);
    if (!OpenClipboard(mainWindow)) return;
    EmptyClipboard();
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (s.size() + 1) * 2);
    if (h) {
        memcpy(GlobalLock(h), s.c_str(), (s.size() + 1) * 2);
        GlobalUnlock(h);
        if (!SetClipboardData(CF_UNICODETEXT, h)) GlobalFree(h);
    }
    CloseClipboard();
}

void connectClicked() {
    Settings remote;
    remote.server = settings.server;
    for (wchar_t c : text(E_REMOTE))
        if (c >= L'0' && c <= L'9') remote.id += (char)c;
    remote.password = narrow(text(E_PASS));
    if (remote.id.size() != 9) {
        MessageBoxW(mainWindow, L"Preencha o ID (9 dígitos).", L"Ponte", MB_ICONINFORMATION);
        return;
    }
    if (remote.id == settings.id) {
        MessageBoxW(mainWindow, L"Esse é o ID deste computador.", L"Ponte", MB_ICONINFORMATION);
        return;
    }
    writeIni(L"ultimo", widen(formatId(remote.id)));
    new Viewer(remote);
}

// Atalho na área de trabalho que já abre conectando.
void createShortcut() {
    int i = (int)SendDlgItemMessageW(mainWindow, L_NEAR, LB_GETCURSEL, 0, 0);
    std::wstring id, name, password = text(E_PASS);
    if (i >= 0 && i < (int)nearby.size()) {
        id = widen(nearby[i].id);
        name = nearby[i].name;
    } else {
        for (wchar_t c : text(E_REMOTE))
            if (c >= L'0' && c <= L'9') id += c;
        name = id;
    }
    if (id.size() != 9) {
        MessageBoxW(mainWindow, L"Selecione um computador na lista (ou digite o ID).", L"Ponte", MB_ICONINFORMATION);
        return;
    }
    for (wchar_t& c : name)
        if (wcschr(L"\\/:*?\"<>|", c)) c = L'-';
    PWSTR desktop = nullptr;
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    bool ok = false;
    IShellLinkW* link = nullptr;
    IPersistFile* file = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &desktop)) &&
        SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link)))) {
        std::wstring args = L"--connect " + id;
        // a senha só vai junto se foi digitada (necessária apenas pela internet)
        if (!password.empty() && password.find_first_of(L" \"") == std::wstring::npos) args += L" " + password;
        link->SetPath(exe);
        link->SetArguments(args.c_str());
        link->SetWorkingDirectory(exeDir().c_str());
        if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file)))) {
            ok = SUCCEEDED(file->Save((std::wstring(desktop) + L"\\Ponte - " + name + L".lnk").c_str(), TRUE));
            file->Release();
        }
        link->Release();
    }
    CoTaskMemFree(desktop);
    MessageBoxW(mainWindow, ok ? (L"Atalho \"Ponte - " + name + L"\" criado na área de trabalho.").c_str()
                               : L"Não foi possível criar o atalho.", L"Ponte", MB_ICONINFORMATION);
}

void saveServer() {
    settings.server = text(E_SERVER);
    writeIni(L"servidor", settings.server);
    host.startHost(settings);
}

// ---- bandeja (ícone ao lado do relógio) ----
void trayIcon(DWORD action, const std::wstring& balloon = L"") {
    NOTIFYICONDATAW n = { sizeof(n) };
    n.hWnd = mainWindow;
    n.uID = 1;
    n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    n.uCallbackMessage = WM_TRAY;
    n.hIcon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON,
                                GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
    wcsncpy_s(n.szTip, (L"Ponte - " + hostStatus).c_str(), _TRUNCATE);
    if (!balloon.empty()) {
        n.uFlags |= NIF_INFO;
        wcscpy_s(n.szInfoTitle, L"Ponte");
        wcsncpy_s(n.szInfo, balloon.c_str(), _TRUNCATE);
    }
    Shell_NotifyIconW(action, &n);
}

void showMain() {
    ShowWindow(mainWindow, IsIconic(mainWindow) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(mainWindow);
    searchNearby();
}

bool startsWithWindows() {
    return RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, L"Ponte", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}
void toggleStartup() {
    if (startsWithWindows()) {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"Ponte");
        return;
    }
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --minimized";
    RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"Ponte", REG_SZ, cmd.c_str(), (DWORD)((cmd.size() + 1) * sizeof(wchar_t)));
}

void trayMenu() {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, M_OPEN, L"Abrir a Ponte");
    AppendMenuW(menu, MF_STRING | (startsWithWindows() ? MF_CHECKED : 0), M_STARTUP, L"Iniciar com o Windows");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, M_QUIT, L"Sair (encerra o acesso)");
    SetMenuDefaultItem(menu, M_OPEN, FALSE);
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(mainWindow);  // sem isto o menu não fecha ao clicar fora
    int choice = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, mainWindow, nullptr);
    DestroyMenu(menu);
    if (choice == M_OPEN) showMain();
    else if (choice == M_STARTUP) toggleStartup();
    else if (choice == M_QUIT) DestroyWindow(mainWindow);
}

// Identifica esta cópia do programa, para não abrir duas da mesma pasta.
HANDLE copyMark() { return (HANDLE)(std::hash<std::wstring>()(exeDir()) | 1); }

LRESULT CALLBACK mainProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    static const UINT taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    static bool toldTray = false;
    if (msg == taskbarCreated) {  // o Explorer reiniciou (ou ainda não estava pronto)
        trayIcon(NIM_ADD);
        return 0;
    }
    switch (msg) {
    case WM_TRAY:
        if (lp == WM_LBUTTONUP) showMain();
        else if (lp == WM_RBUTTONUP) trayMenu();
        return 0;
    case WM_SHOW_APP:
        showMain();
        return 0;
    case WM_QUIT_APP:
        DestroyWindow(w);
        return 0;
    case WM_CLOSE:  // fechar ou minimizar esconde na bandeja
        ShowWindow(w, SW_HIDE);
        if (!toldTray) {
            toldTray = true;
            trayIcon(NIM_MODIFY, L"Continuo aqui, perto do relógio. Para encerrar, clique com o botão direito e escolha Sair.");
        }
        return 0;
    case WM_SYSCOMMAND:
        if ((wp & 0xFFF0) == SC_MINIMIZE) {
            ShowWindow(w, SW_HIDE);
            return 0;
        }
        break;
    case WM_CREATE:
        mainWindow = w;
        createControls(w);
        layout();
        DragAcceptFiles(w, TRUE);
        AddClipboardFormatListener(w);
        searchNearby();
        return 0;
    case WM_PAINT:
        paintMain(w);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_DPICHANGED: {
        RECT* r = (RECT*)lp;
        SetWindowPos(w, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        layout();
        repaint();
        return 0;
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX: {
        COLORREF bg = msg == WM_CTLCOLOREDIT ? ui::FIELD : ui::CARD;
        SetBkColor((HDC)wp, bg);
        SetTextColor((HDC)wp, ui::INK);
        SetDCBrushColor((HDC)wp, bg);
        return (LRESULT)GetStockObject(DC_BRUSH);
    }
    case WM_DRAWITEM: {
        const DRAWITEMSTRUCT& d = *(DRAWITEMSTRUCT*)lp;
        if (d.CtlID == L_NEAR) drawPeer(d);
        else {
            COLORREF bg = d.CtlID == B_CONNECT ? ui::ORANGE : d.CtlID == B_COPY ? ui::TEAL
                        : d.CtlID == B_SAVE ? ui::BLUE : d.CtlID == B_SHORTCUT ? ui::PINK : d.CtlID == B_SEARCH ? ui::VIOLET : ui::MUTED;
            ui::drawButton(d, bg, ui::WHITE, ui::CARD);
        }
        return TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == B_SAVE) saveServer();
        else if (LOWORD(wp) == IDOK) {  // Enter
            if (GetFocus() == GetDlgItem(w, E_SERVER)) saveServer();
            else connectClicked();
        } else if (LOWORD(wp) == B_COPY) copyAccess();
        else if (LOWORD(wp) == B_NEWPASS) {
            settings.password = newPassword();
            writeIni(L"senha", widen(settings.password));
            host.startHost(settings);
            repaint();
        } else if (LOWORD(wp) == B_CONNECT) connectClicked();
        else if (LOWORD(wp) == B_SEARCH) searchNearby();
        else if (LOWORD(wp) == B_SHORTCUT) createShortcut();
        else if (LOWORD(wp) == L_NEAR && HIWORD(wp) == LBN_DBLCLK) {
            int i = (int)SendDlgItemMessageW(w, L_NEAR, LB_GETCURSEL, 0, 0);
            if (i >= 0 && i < (int)nearby.size()) {
                SetDlgItemTextW(w, E_REMOTE, widen(formatId(nearby[i].id)).c_str());
                connectClicked();
            }
        }
        return 0;
    case WM_HOST_STATUS: {
        std::unique_ptr<std::wstring> s((std::wstring*)lp);
        // com a janela escondida, avisa quando alguém entra
        bool entered = s->rfind(L"Conectado", 0) == 0 && hostStatus.rfind(L"Conectado", 0) != 0;
        hostStatus = *s;
        repaint();
        trayIcon(NIM_MODIFY, entered && !IsWindowVisible(w) ? hostStatus : L"");
        return 0;
    }
    case WM_FOUND: {
        std::unique_ptr<std::vector<LanPeer>> list((std::vector<LanPeer>*)lp);
        nearby = *list;
        searching = false;
        SendDlgItemMessageW(w, L_NEAR, LB_RESETCONTENT, 0, 0);
        for (auto& p : nearby) SendDlgItemMessageW(w, L_NEAR, LB_ADDSTRING, 0, (LPARAM)p.name.c_str());
        SetDlgItemTextW(w, B_SEARCH, nearby.empty() ? L"Ninguém. Repetir" : L"Procurar");
        return 0;
    }
    case WM_HOST_TAKEN:
        settings.id = newId();
        writeIni(L"id", widen(settings.id));
        host.startHost(settings);
        repaint();
        return 0;
    case WM_CLIPBOARDUPDATE:
        if (auto l = host.link()) host.clipboard.localChanged(w, l->ctrl);
        return 0;
    case WM_DROPFILES: {
        HDROP drop = (HDROP)wp;
        auto l = host.link();
        UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; l && i < n; i++) {
            wchar_t path[MAX_PATH];
            if (DragQueryFileW(drop, i, path, MAX_PATH) && !(GetFileAttributesW(path) & FILE_ATTRIBUTE_DIRECTORY))
                l->files.send(path, L"");
        }
        DragFinish(drop);
        if (!l) {
            hostStatus = L"Ninguém conectado para receber o arquivo";
            repaint();
        }
        return 0;
    }
    case WM_DESTROY:
        trayIcon(NIM_DELETE);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

// Fecha as janelas de acesso antes de sair, para avisar o outro lado.
void closeViewers() {
    std::vector<HWND> list;
    EnumWindows([](HWND h, LPARAM lp) -> BOOL {
        DWORD pid = 0;
        wchar_t cls[32] = {};
        GetWindowThreadProcessId(h, &pid);
        if (pid == GetCurrentProcessId() && GetClassNameW(h, cls, 32) && !wcscmp(cls, L"RaViewer"))
            ((std::vector<HWND>*)lp)->push_back(h);
        return TRUE;
    }, (LPARAM)&list);
    for (HWND h : list) DestroyWindow(h);
}

// Ponte.exe --test <id> <senha> <segundos> [--send arquivo] [--get caminho] [--shot imagem.bmp] [--monitor2] [--show] [--input]
// Conecta sem mostrar janela nem enviar entrada; registra números no ponte.log.
int runTest(int argc, wchar_t** argv) {
    Settings s;
    s.server = readIni(L"servidor");
    s.id = narrow(argv[2]);
    s.password = narrow(argv[3]);
    int seconds = _wtoi(argv[4]);
    std::wstring sendPath, getPath, shotPath;
    bool nextMonitor = false, visible = false, input = false;
    for (int i = 5; i < argc; i++) {
        visible |= !wcscmp(argv[i], L"--show");
        input |= !wcscmp(argv[i], L"--input");
        nextMonitor |= !wcscmp(argv[i], L"--monitor2");
        if (i + 1 >= argc) break;
        if (!wcscmp(argv[i], L"--send")) sendPath = argv[i + 1];
        if (!wcscmp(argv[i], L"--get")) getPath = argv[i + 1];
        if (!wcscmp(argv[i], L"--shot")) shotPath = argv[i + 1];
    }
    Viewer* v = new Viewer(s, true, visible);
    v->shotPath = shotPath;
    bool sent = false;
    v->onConnected = [&](Link& l) {
        if (sent) return;
        sent = true;
        if (!sendPath.empty()) l.files.send(sendPath, L"");
        if (!getPath.empty()) l.files.requestFile(getPath);
        if (nextMonitor) l.ctrl.push(Bytes{ C_MONITOR });
        if (input) {  // ponteiro a 1/4 da tela e F24 pressionada (o host deve soltar ao desconectar)
            l.ch.send(Writer(P_MOUSEMOVE).u32(1).u16(16384).u16(16384).b);
            l.ctrl.push(Writer(C_KEY).u8(1).u8(0).u16(0x76).u16(VK_F24).b);
        }
    };
    UINT_PTR timer = SetTimer(nullptr, 0, seconds * 1000, nullptr);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_TIMER && !msg.hwnd && msg.wParam == timer) break;
        DispatchMessageW(&msg);
    }
    UINT decoded = v->decodedTotal;
    DestroyWindow(v->window());
    logLine("teste encerrado, %u quadros decodificados", decoded);
    return decoded ? 0 : 1;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    MFStartup(MF_VERSION);
    timeBeginPeriod(1);
    // pede ao Windows para respeitar o temporizador mesmo com a janela encoberta
    PROCESS_POWER_THROTTLING_STATE power = { PROCESS_POWER_THROTTLING_CURRENT_VERSION,
                                             PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION, 0 };
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &power, sizeof(power));
    ui::startup();
    Viewer::registerClasses();

    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    iniPath = exeDir() + L"config.ini";
    if (argc >= 5 && !wcscmp(argv[1], L"--test")) return runTest(argc, argv);
    // atalho: abre só a janela de acesso
    if (argc >= 3 && !wcscmp(argv[1], L"--connect")) {
        Settings remote;
        remote.server = readIni(L"servidor");
        remote.id = narrow(argv[2]);
        if (argc >= 4) remote.password = narrow(argv[3]);
        if (argv[2] == readIni(L"id")) {  // acessar a si mesmo repetiria o teclado sem parar
            MessageBoxW(nullptr, L"Esse atalho aponta para este próprio computador.", L"Ponte", MB_ICONINFORMATION);
            return 0;
        }
        Viewer::quitWhenClosed = true;
        new Viewer(remote);
        MSG m;
        while (GetMessageW(&m, nullptr, 0, 0)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        return 0;
    }
    // já aberta (talvez só na bandeja): mostra a que existe
    for (HWND other = nullptr; (other = FindWindowExW(nullptr, other, L"RaMain", nullptr)) != nullptr;)
        if (GetPropW(other, L"PonteCopia") == copyMark()) {
            DWORD pid = 0;
            GetWindowThreadProcessId(other, &pid);
            AllowSetForegroundWindow(pid);
            PostMessageW(other, WM_SHOW_APP, 0, 0);
            return 0;
        }
    loadSettings();

    WNDCLASSW c = {};
    c.hInstance = instance;
    c.lpfnWndProc = mainProc;
    c.lpszClassName = L"RaMain";
    c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    c.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    RegisterClassW(&c);
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    HWND w = CreateWindowExW(0, L"RaMain", L"Ponte", style, CW_USEDEFAULT, CW_USEDEFAULT,
                             CW_USEDEFAULT, CW_USEDEFAULT, nullptr, nullptr, instance, nullptr);
    ui::sizeClient(w, WIDTH, HEIGHT);
    host.onStatus = [w](const std::wstring& s) {
        auto* copy = new std::wstring(s);
        if (!PostMessageW(w, WM_HOST_STATUS, 0, (LPARAM)copy)) delete copy;
    };
    host.clipboard.owner = w;
    host.onIdTaken = [w] { PostMessageW(w, WM_HOST_TAKEN, 0, 0); };
    SetPropW(w, L"PonteCopia", copyMark());
    trayIcon(NIM_ADD);
    // aberto junto com o Windows: fica só na bandeja
    if (argc >= 2 && !wcscmp(argv[1], L"--minimized")) show = SW_HIDE;
    ShowWindow(w, show);
    host.startHost(settings);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (IsDialogMessageW(mainWindow, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    closeViewers();
    host.stop();
    timeEndPeriod(1);
    return 0;
}
