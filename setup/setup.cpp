// Instalador da Ponte. O mesmo executável, copiado como Desinstalar.exe, remove tudo.
// Instala só para o usuário atual (sem administrador); apenas a regra de firewall pede permissão.
//   PonteSetup.exe                      janela de instalação
//   PonteSetup.exe /S [/dir=pasta]      instala sem perguntar (sem mexer no firewall)
//   Desinstalar.exe /uninstall [/S]     remove
#include "../src/ui.h"

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' \
version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace {

const wchar_t* const UNINSTALL_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Ponte";
const wchar_t* const RUN_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
enum { B_INSTALL = 10, B_OPEN, C_DESKTOP, C_STARTUP, C_FIREWALL };

HWND window;
std::wstring installDir;
bool installed = false;

std::wstring known(const KNOWNFOLDERID& id) {
    PWSTR p = nullptr;
    std::wstring s;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) s = p;
    CoTaskMemFree(p);
    return s;
}
std::wstring selfPath() {
    wchar_t p[MAX_PATH];
    GetModuleFileNameW(nullptr, p, MAX_PATH);
    return p;
}

// Pede para o programa fechar e espera ele sair.
void closeRunning() {
    HWND w;
    for (int i = 0; i < 8 && ((w = FindWindowW(L"RaMain", nullptr)) || (w = FindWindowW(L"RaViewer", nullptr))); i++) {
        DWORD pid = 0;
        GetWindowThreadProcessId(w, &pid);
        HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, pid);
        PostMessageW(w, WM_APP + 20, 0, 0);  // encerra de fato (WM_CLOSE só esconde na bandeja)
        PostMessageW(w, WM_CLOSE, 0, 0);      // versões anteriores e janelas de acesso
        if (p) {
            WaitForSingleObject(p, 8000);
            CloseHandle(p);
        } else Sleep(1000);
    }
}

bool writePayload(const std::wstring& path) {
    HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(101), RT_RCDATA);
    HGLOBAL g = r ? LoadResource(nullptr, r) : nullptr;
    if (!g) return false;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD size = SizeofResource(nullptr, r), written = 0;
    bool ok = WriteFile(f, LockResource(g), size, &written, nullptr) && written == size;
    CloseHandle(f);
    return ok;
}

bool shortcut(const std::wstring& link, const std::wstring& target) {
    IShellLinkW* s = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&s)))) return false;
    s->SetPath(target.c_str());
    s->SetWorkingDirectory(installDir.c_str());
    s->SetDescription(L"Acesso remoto");
    IPersistFile* f = nullptr;
    bool ok = false;
    if (SUCCEEDED(s->QueryInterface(IID_PPV_ARGS(&f)))) {
        ok = SUCCEEDED(f->Save(link.c_str(), TRUE));
        f->Release();
    }
    s->Release();
    return ok;
}

void setString(const wchar_t* key, const wchar_t* name, const std::wstring& value) {
    RegSetKeyValueW(HKEY_CURRENT_USER, key, name, REG_SZ, value.c_str(), (DWORD)((value.size() + 1) * sizeof(wchar_t)));
}
void setNumber(const wchar_t* key, const wchar_t* name, DWORD value) {
    RegSetKeyValueW(HKEY_CURRENT_USER, key, name, REG_DWORD, &value, sizeof(value));
}

// Executa o netsh como administrador (o Windows pede confirmação).
bool netsh(const std::wstring& args) {
    SHELLEXECUTEINFOW e = { sizeof(e) };
    e.fMask = SEE_MASK_NOCLOSEPROCESS;
    e.lpVerb = L"runas";
    wchar_t system[MAX_PATH];
    GetSystemDirectoryW(system, MAX_PATH);
    std::wstring exe = std::wstring(system) + L"\\netsh.exe";
    e.lpFile = exe.c_str();
    e.lpParameters = args.c_str();
    e.nShow = SW_HIDE;
    if (!ShellExecuteExW(&e) || !e.hProcess) return false;
    WaitForSingleObject(e.hProcess, 20000);
    DWORD code = 1;
    GetExitCodeProcess(e.hProcess, &code);
    CloseHandle(e.hProcess);
    return code == 0;
}

bool install(bool desktop, bool startup) {
    closeRunning();
    SHCreateDirectoryExW(nullptr, installDir.c_str(), nullptr);
    std::wstring app = installDir + L"\\Ponte.exe", remover = installDir + L"\\Desinstalar.exe";
    // o config.ini (ID e senha) de uma instalação anterior é preservado
    if (!writePayload(app)) return false;
    CopyFileW(selfPath().c_str(), remover.c_str(), FALSE);
    shortcut(known(FOLDERID_Programs) + L"\\Ponte.lnk", app);
    if (desktop) shortcut(known(FOLDERID_Desktop) + L"\\Ponte.lnk", app);
    if (startup) setString(RUN_KEY, L"Ponte", L"\"" + app + L"\" --minimized");
    else RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"Ponte");
    setString(UNINSTALL_KEY, L"DisplayName", L"Ponte");
    setString(UNINSTALL_KEY, L"DisplayVersion", L"1.0.0");
    setString(UNINSTALL_KEY, L"DisplayIcon", app);
    setString(UNINSTALL_KEY, L"InstallLocation", installDir);
    setString(UNINSTALL_KEY, L"UninstallString", L"\"" + remover + L"\" /uninstall");
    setNumber(UNINSTALL_KEY, L"EstimatedSize", 1200);
    setNumber(UNINSTALL_KEY, L"NoModify", 1);
    setNumber(UNINSTALL_KEY, L"NoRepair", 1);
    return true;
}

int uninstall(bool silent) {
    if (!silent && MessageBoxW(nullptr, L"Remover a Ponte deste computador?\nO ID e a senha serão apagados.", L"Ponte",
                               MB_YESNO | MB_ICONQUESTION) != IDYES) return 1;
    std::wstring self = selfPath();
    installDir = self.substr(0, self.find_last_of(L'\\'));
    closeRunning();
    DeleteFileW((known(FOLDERID_Programs) + L"\\Ponte.lnk").c_str());
    DeleteFileW((known(FOLDERID_Desktop) + L"\\Ponte.lnk").c_str());
    // atalhos de conexão criados pelo programa
    std::wstring desk = known(FOLDERID_Desktop) + L"\\";
    WIN32_FIND_DATAW found;
    HANDLE search = FindFirstFileW((desk + L"Ponte - *.lnk").c_str(), &found);
    if (search != INVALID_HANDLE_VALUE) {
        do DeleteFileW((desk + found.cFileName).c_str());
        while (FindNextFileW(search, &found));
        FindClose(search);
    }
    RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"Ponte");
    DWORD firewall = 0, size = sizeof(firewall);
    RegGetValueW(HKEY_CURRENT_USER, UNINSTALL_KEY, L"Firewall", RRF_RT_REG_DWORD, nullptr, &firewall, &size);
    if (firewall && !silent) netsh(L"advfirewall firewall delete rule name=\"Ponte\"");
    RegDeleteKeyW(HKEY_CURRENT_USER, UNINSTALL_KEY);
    for (const wchar_t* f : { L"\\Ponte.exe", L"\\config.ini", L"\\ponte.log" }) DeleteFileW((installDir + f).c_str());

    // um programa não apaga a si mesmo: o cmd faz isso depois que ele sair
    std::wstring cmd = L"cmd.exe /d /c ping -n 3 127.0.0.1 >nul & del /q \"" + self + L"\" & rmdir \"" + installDir + L"\"";
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi = {};
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, temp, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    if (!silent) MessageBoxW(nullptr, L"Ponte removida.", L"Ponte", MB_ICONINFORMATION);
    return 0;
}

// ---- janela ----
int S(int v) { return ui::scale(window, v); }
RECT box(int x, int y, int w, int h) { return { S(x), S(y), S(x + w), S(y + h) }; }
bool checked(int id) { return SendDlgItemMessageW(window, id, BM_GETCHECK, 0, 0) == BST_CHECKED; }

void createControls() {
    struct Check { int id; const wchar_t* label; bool on; int y; };
    static const Check checks[] = {
        { C_DESKTOP, L"Criar atalho na área de trabalho", true, 108 },
        { C_FIREWALL, L"Liberar no firewall para redes privadas (pede permissão)", true, 140 },
        { C_STARTUP, L"Iniciar com o Windows (fica na bandeja)", true, 172 } };
    for (auto& c : checks) {
        HWND h = CreateWindowExW(0, L"BUTTON", c.label, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                 S(36), S(c.y), S(410), S(26), window, (HMENU)(INT_PTR)c.id, nullptr, nullptr);
        SendMessageW(h, WM_SETFONT, (WPARAM)ui::font(S(14)), TRUE);
        SendMessageW(h, BM_SETCHECK, c.on ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    MoveWindow(ui::makeButton(window, B_INSTALL, L"Instalar"), S(36), S(238), S(408), S(44), FALSE);
}

void paint() {
    ui::Paint p(window);
    ui::fill(p.dc, p.rc, ui::BG);
    ui::fill(p.dc, { 0, 0, p.rc.right, S(76) }, ui::INDIGO);
    HICON icon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, S(46), S(46), LR_SHARED);
    DrawIconEx(p.dc, S(20), S(15), icon, S(46), S(46), 0, nullptr, DI_NORMAL);
    ui::text(p.dc, L"Ponte", box(80, 12, 300, 34), ui::font(S(24), FW_BOLD), ui::WHITE);
    ui::text(p.dc, L"Acesso remoto - instalação", box(80, 44, 380, 20), ui::font(S(13)), ui::shade(ui::INDIGO, 72));
    ui::round(p.dc, box(16, 92, 448, 208), S(14), ui::CARD);
    if (installed) {
        ui::round(p.dc, box(216, 108, 48, 48), S(24), ui::GREEN);
        ui::text(p.dc, L"\x2713", box(216, 108, 48, 48), ui::font(S(28), FW_BOLD), ui::WHITE, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        ui::text(p.dc, L"Ponte instalada", box(36, 166, 408, 28), ui::font(S(18), FW_BOLD), ui::INK,
                 DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        ui::text(p.dc, L"O atalho está no menu Iniciar.", box(36, 196, 408, 22), ui::font(S(13)), ui::MUTED,
                 DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
}

void doInstall() {
    bool desktop = checked(C_DESKTOP), startup = checked(C_STARTUP), firewall = checked(C_FIREWALL);
    if (!install(desktop, startup)) {
        MessageBoxW(window, L"Não foi possível gravar os arquivos. Feche a Ponte e tente de novo.", L"Ponte", MB_ICONERROR);
        return;
    }
    if (firewall) {
        std::wstring app = installDir + L"\\Ponte.exe";
        netsh(L"advfirewall firewall delete rule name=\"Ponte\"");
        if (netsh(L"advfirewall firewall add rule name=\"Ponte\" dir=in action=allow enable=yes profile=private,domain program=\"" + app + L"\""))
            setNumber(UNINSTALL_KEY, L"Firewall", 1);
        else
            MessageBoxW(window, L"A regra de firewall não foi criada. Se o Windows perguntar ao abrir a Ponte, permita em redes privadas.",
                        L"Ponte", MB_ICONINFORMATION);
    }
    installed = true;
    for (int id : { B_INSTALL, C_DESKTOP, C_STARTUP, C_FIREWALL }) DestroyWindow(GetDlgItem(window, id));
    MoveWindow(ui::makeButton(window, B_OPEN, L"Abrir a Ponte"), S(36), S(238), S(408), S(44), TRUE);
    InvalidateRect(window, nullptr, FALSE);
}

LRESULT CALLBACK proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        window = w;
        createControls();
        return 0;
    case WM_PAINT:
        paint();
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        SetBkColor((HDC)wp, ui::CARD);
        SetTextColor((HDC)wp, ui::INK);
        SetDCBrushColor((HDC)wp, ui::CARD);
        return (LRESULT)GetStockObject(DC_BRUSH);
    case WM_DRAWITEM:
        ui::drawButton(*(DRAWITEMSTRUCT*)lp, ((DRAWITEMSTRUCT*)lp)->CtlID == B_OPEN ? ui::TEAL : ui::ORANGE, ui::WHITE, ui::CARD);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == B_INSTALL || (LOWORD(wp) == IDOK && !installed)) doInstall();
        else if (LOWORD(wp) == B_OPEN || LOWORD(wp) == IDOK) {
            ShellExecuteW(w, L"open", (installDir + L"\\Ponte.exe").c_str(), nullptr, installDir.c_str(), SW_SHOWNORMAL);
            DestroyWindow(w);
        }
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool silent = false, remove = false;
    installDir = known(FOLDERID_LocalAppData) + L"\\Programs\\Ponte";
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i < argc; i++) {
        if (!_wcsicmp(argv[i], L"/S")) silent = true;
        else if (!_wcsicmp(argv[i], L"/uninstall")) remove = true;
        else if (!_wcsnicmp(argv[i], L"/dir=", 5)) installDir = argv[i] + 5;
    }
    if (remove) return uninstall(silent);
    if (silent) return install(true, true) ? 0 : 1;

    ui::startup();
    WNDCLASSW c = {};
    c.hInstance = instance;
    c.lpfnWndProc = proc;
    c.lpszClassName = L"PonteSetup";
    c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    c.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    RegisterClassW(&c);
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    HWND w = CreateWindowExW(0, L"PonteSetup", L"Instalar a Ponte", style, CW_USEDEFAULT, CW_USEDEFAULT,
                             CW_USEDEFAULT, CW_USEDEFAULT, nullptr, nullptr, instance, nullptr);
    ui::sizeClient(w, 480, 316);
    ShowWindow(w, show);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (IsDialogMessageW(w, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
