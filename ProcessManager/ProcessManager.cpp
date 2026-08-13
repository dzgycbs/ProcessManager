// 文件名: ProcessManager.cpp
// 编译环境: Visual Studio 2022, C++17
// 依赖: nlohmann/json (需配置包含目录)

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <fstream>
#include <memory>
#include <thread>
#include <chrono>
#include <sstream>
#include <iomanip>
#include <codecvt>
#include <locale>
#include <shlwapi.h>

// 链接必要的库
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")

// 包含nlohmann/json 
#include <nlohmann/json.hpp>
using json = nlohmann::json;

// 资源ID定义
#define ID_MAIN_WINDOW        1001
#define IDC_LISTVIEW          1002
#define IDC_BTN_START         1003
#define IDC_BTN_STOP          1004
#define IDC_BTN_REFRESH       1005
#define IDC_STATUS_BAR        1006

// 程序条目结构
struct ProgramItem {
    int id;
    std::wstring description;
    std::wstring executable;    // 实际要执行的exe
    std::wstring arguments;     // 命令行参数
    std::wstring startScript;   // 备用启动脚本
    std::wstring stopScript;
    std::wstring workingDir;
    std::wstring windowTitle;
};

// 全局数据
class AppData {
public:
    std::vector<ProgramItem> programs;
    HWND hListView = nullptr;
    HWND hStatusBar = nullptr;
    HINSTANCE hInst = nullptr;
    std::wstring configFile = L"programs.json";
    std::wstring currentDir;
    HFONT hListViewFont = nullptr;
};

AppData g_app;

// 前向声明
LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
bool LoadConfig(const std::wstring& filename, std::vector<ProgramItem>& outItems);
void RefreshListView(HWND hListView, const std::vector<ProgramItem>& items);
bool ExecuteScript(const std::wstring& scriptPath, const std::wstring& arguments,
    const std::wstring& workingDir, bool wait, bool showWindow,
    const std::wstring& windowTitle, std::wstring& errorMsg);
void StartProgram(int index);
void StopProgram(int index);
void UpdateStatusBar(const std::wstring& msg);
std::wstring UTF8ToWide(const std::string& utf8);
std::wstring GetExeDirectory();
std::wstring GetFileDirectory(const std::wstring& filePath);

// 获取可执行文件所在目录
std::wstring GetExeDirectory() {
    wchar_t buffer[MAX_PATH];
    GetModuleFileName(NULL, buffer, MAX_PATH);
    std::wstring path(buffer);
    size_t pos = path.find_last_of(L"\\/");
    if (pos != std::wstring::npos) {
        path = path.substr(0, pos);
    }
    return path;
}

// 获取文件所在目录
std::wstring GetFileDirectory(const std::wstring& filePath) {
    size_t pos = filePath.find_last_of(L"\\/");
    if (pos != std::wstring::npos) {
        return filePath.substr(0, pos);
    }
    return L".";
}

// 工具函数：UTF-8转宽字符
std::wstring UTF8ToWide(const std::string& utf8) {
    if (utf8.empty()) return L"";
    int wideSize = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    if (wideSize <= 0) return L"";
    std::wstring wide(wideSize, 0);
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, &wide[0], wideSize);
    wide.resize(wideSize - 1);
    return wide;
}

// 入口点
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    INITCOMMONCONTROLSEX icex;
    icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
    icex.dwICC = ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icex);

    g_app.hInst = hInstance;
    g_app.currentDir = GetExeDirectory();

    // 加载配置
    if (!LoadConfig(g_app.configFile, g_app.programs)) {
        MessageBox(nullptr, L"无法加载 programs.json 配置文件", L"错误", MB_ICONERROR);
        ProgramItem demo1{ 1, L"示例服务A", L"demo.exe", L"", L"startA.bat", L"stopA.bat", L"C:\\", L"示例服务A" };
        ProgramItem demo2{ 2, L"示例服务B", L"demo.exe", L"", L"startB.bat", L"stopB.bat", L"D:\\", L"示例服务B" };
        g_app.programs.push_back(demo1);
        g_app.programs.push_back(demo2);
    }

    // 注册窗口类
    WNDCLASSEX wc = {};
    wc.cbSize = sizeof(WNDCLASSEX);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = L"ProcessManagerClass";
    if (!RegisterClassEx(&wc)) {
        MessageBox(nullptr, L"窗口类注册失败", L"错误", MB_ICONERROR);
        return 1;
    }

    HWND hWnd = CreateWindowEx(
        0,
        L"ProcessManagerClass",
        L"进程运维管理工具 v1.0",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 1050, 700,  // 加宽窗口
        nullptr, nullptr, hInstance, nullptr
    );

    if (!hWnd) {
        MessageBox(nullptr, L"窗口创建失败", L"错误", MB_ICONERROR);
        return 1;
    }

    ShowWindow(hWnd, nCmdShow);
    UpdateWindow(hWnd);

    MSG msg;
    while (GetMessage(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    if (g_app.hListViewFont) {
        DeleteObject(g_app.hListViewFont);
    }

    return (int)msg.wParam;
}

// 将窗口居中显示的函数实现
void CenterWindow(HWND hWnd) {
    RECT rc;
    GetWindowRect(hWnd, &rc); // 获取窗口的当前大小和位置
    int width = rc.right - rc.left; // 窗口宽度
    int height = rc.bottom - rc.top; // 窗口高度

    int screenWidth = GetSystemMetrics(SM_CXSCREEN); // 获取屏幕宽度
    int screenHeight = GetSystemMetrics(SM_CYSCREEN); // 获取屏幕高度

    int x = (screenWidth / 2) - (width / 2); // 计算窗口x坐标，使窗口居中于屏幕宽度方向
    int y = (screenHeight / 2) - (height / 2); // 计算窗口y坐标，使窗口居中于屏幕高度方向

    MoveWindow(hWnd, x, y, width, height, TRUE); // 将窗口移动到计算出的位置，并重绘窗口（TRUE表示重绘）
}

// 窗口过程
LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_CREATE: {
        // 创建字体
        g_app.hListViewFont = CreateFont(
            20, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
            L"Microsoft YaHei"
        );

        HWND hListView = CreateWindowW(
            WC_LISTVIEW, L"",
            WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
            10, 10, 1020, 460,  // 加宽
            hWnd, (HMENU)IDC_LISTVIEW, g_app.hInst, nullptr
        );
        g_app.hListView = hListView;

        if (g_app.hListViewFont) {
            SendMessage(hListView, WM_SETFONT, (WPARAM)g_app.hListViewFont, TRUE);
        }

        ListView_SetExtendedListViewStyle(hListView,
            LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_HEADERDRAGDROP);

        // 设置列 - 5列：序号、程序描述、启动脚本、启动参数、工作目录
        LVCOLUMN lvc = {};
        lvc.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
        lvc.cx = 50;
        lvc.pszText = L"序号";
        ListView_InsertColumn(hListView, 0, &lvc);
        lvc.cx = 180;
        lvc.pszText = L"程序描述";
        ListView_InsertColumn(hListView, 1, &lvc);
        lvc.cx = 150;
        lvc.pszText = L"启动程序";
        ListView_InsertColumn(hListView, 2, &lvc);
        lvc.cx = 150;
        lvc.pszText = L"启动参数";
        ListView_InsertColumn(hListView, 3, &lvc);
        lvc.cx = 180;
        lvc.pszText = L"工作目录";
        ListView_InsertColumn(hListView, 4, &lvc);

        // 增加行高
        HIMAGELIST himl = ImageList_Create(1, 30, ILC_COLOR, 0, 0);
        if (himl) {
            ListView_SetImageList(hListView, himl, LVSIL_SMALL);
        }
 
        // 按钮 - 初始位置，WM_SIZE中会动态调整
        CreateWindowW(L"BUTTON", L"启动选中", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            10, 480, 100, 35, hWnd, (HMENU)IDC_BTN_START, g_app.hInst, nullptr);
        CreateWindowW(L"BUTTON", L"停止选中", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            120, 480, 100, 35, hWnd, (HMENU)IDC_BTN_STOP, g_app.hInst, nullptr);
        CreateWindowW(L"BUTTON", L"刷新配置", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            230, 480, 100, 35, hWnd, (HMENU)IDC_BTN_REFRESH, g_app.hInst, nullptr);

        g_app.hStatusBar = CreateWindowW(STATUSCLASSNAME, L"就绪",
            WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
            0, 0, 0, 0, hWnd, (HMENU)IDC_STATUS_BAR, g_app.hInst, nullptr);

        RefreshListView(hListView, g_app.programs);
        UpdateStatusBar(L"加载完成");

        CenterWindow(hWnd);
        
        break;
    }

    case WM_SIZE: {
        RECT rcClient;
        GetClientRect(hWnd, &rcClient);
        int width = rcClient.right - rcClient.left;
        int height = rcClient.bottom - rcClient.top;

        // 调整 ListView 大小
        if (g_app.hListView) {
            SetWindowPos(g_app.hListView, nullptr, 10, 10, width - 20, height - 130, SWP_NOZORDER);
        }

        // 获取按钮句柄并调整位置
        HWND hBtnStart = GetDlgItem(hWnd, IDC_BTN_START);
        HWND hBtnStop = GetDlgItem(hWnd, IDC_BTN_STOP);
        HWND hBtnRefresh = GetDlgItem(hWnd, IDC_BTN_REFRESH);

        int btnY = height - 95;  // 按钮Y坐标，在底部留出状态栏空间
        int btnWidth = 100;
        int btnHeight = 35;
        int gap = 10;

        if (hBtnStart) {
            SetWindowPos(hBtnStart, nullptr, 10, btnY, btnWidth, btnHeight, SWP_NOZORDER);
        }
        if (hBtnStop) {
            SetWindowPos(hBtnStop, nullptr, 10 + btnWidth + gap, btnY, btnWidth, btnHeight, SWP_NOZORDER);
        }
        if (hBtnRefresh) {
            SetWindowPos(hBtnRefresh, nullptr, 10 + (btnWidth + gap) * 2, btnY, btnWidth, btnHeight, SWP_NOZORDER);
        }

        // 调整状态栏
        if (g_app.hStatusBar) {
            SendMessage(g_app.hStatusBar, WM_SIZE, 0, 0);
        }
        break;
    }

    case WM_COMMAND: {
        int wmId = LOWORD(wParam);
        int selIndex = ListView_GetNextItem(g_app.hListView, -1, LVNI_SELECTED);

        if (selIndex == -1 && (wmId == IDC_BTN_START || wmId == IDC_BTN_STOP)) {
            UpdateStatusBar(L"请先选中一个程序");
            break;
        }

        switch (wmId) {
        case IDC_BTN_START: {
            if (selIndex >= 0 && selIndex < (int)g_app.programs.size()) {
                StartProgram(selIndex);
            }
            break;
        }
        case IDC_BTN_STOP: {
            if (selIndex >= 0 && selIndex < (int)g_app.programs.size()) {
                StopProgram(selIndex);
            }
            break;
        }
        case IDC_BTN_REFRESH: {
            if (LoadConfig(g_app.configFile, g_app.programs)) {
                RefreshListView(g_app.hListView, g_app.programs);
                UpdateStatusBar(L"配置刷新成功");
            }
            else {
                UpdateStatusBar(L"配置刷新失败，请检查JSON格式");
            }
            break;
        }
        }
        break;
    }

    case WM_DESTROY:
        PostQuitMessage(0);
        break;

    default:
        return DefWindowProc(hWnd, message, wParam, lParam);
    }
    return 0;
}

// 加载JSON配置
bool LoadConfig(const std::wstring& filename, std::vector<ProgramItem>& outItems) {
    std::wstring fullPath = g_app.currentDir + L"\\" + filename;
    std::ifstream file(fullPath);
    if (!file.is_open()) {
        std::ifstream fileLocal(filename);
        if (!fileLocal.is_open()) {
            return false;
        }
        fileLocal.close();
        std::ifstream fileLocal2(filename);
        if (!fileLocal2.is_open()) return false;

        try {
            json j;
            fileLocal2 >> j;
            outItems.clear();
            if (!j.is_array()) return false;

            int id = 1;
            for (const auto& item : j) {
                ProgramItem prog;
                prog.id = id++;
                std::string desc = item.value("description", "unknown");
                prog.description = UTF8ToWide(desc);

                std::string exe = item.value("executable", "");
                if (!exe.empty()) {
                    prog.executable = UTF8ToWide(exe);
                }
                else {
                    std::string start = item.value("start_script", "start.bat");
                    prog.executable = UTF8ToWide(start);
                }

                std::string args = item.value("arguments", "");
                prog.arguments = UTF8ToWide(args);

                std::string start = item.value("start_script", "start.bat");
                prog.startScript = UTF8ToWide(start);

                std::string stop = item.value("stop_script", "stop.bat");
                prog.stopScript = UTF8ToWide(stop);

                std::string workDir = item.value("working_dir", ".");
                prog.workingDir = UTF8ToWide(workDir);

                std::string title = item.value("window_title", desc);
                prog.windowTitle = UTF8ToWide(title);

                outItems.push_back(prog);
            }
            return true;
        }
        catch (...) {
            return false;
        }
    }

    try {
        json j;
        file >> j;
        outItems.clear();

        if (!j.is_array()) {
            return false;
        }

        int id = 1;
        for (const auto& item : j) {
            ProgramItem prog;
            prog.id = id++;

            std::string desc = item.value("description", "unknown");
            prog.description = UTF8ToWide(desc);

            std::string exe = item.value("executable", "");
            if (!exe.empty()) {
                prog.executable = UTF8ToWide(exe);
            }
            else {
                std::string start = item.value("start_script", "start.bat");
                prog.executable = UTF8ToWide(start);
            }

            std::string args = item.value("arguments", "");
            prog.arguments = UTF8ToWide(args);

            std::string start = item.value("executable", "start.bat");
            prog.startScript = UTF8ToWide(start);

            std::string stop = item.value("stop_script", "stop.bat");
            prog.stopScript = UTF8ToWide(stop);

            std::string workDir = item.value("working_dir", ".");
            prog.workingDir = UTF8ToWide(workDir);

            std::string title = item.value("window_title", desc);
            prog.windowTitle = UTF8ToWide(title);

            outItems.push_back(prog);
        }
        return true;
    }
    catch (...) {
        return false;
    }
}

void RefreshListView(HWND hListView, const std::vector<ProgramItem>& items) {
    ListView_DeleteAllItems(hListView);

    for (size_t i = 0; i < items.size(); ++i) {
        const auto& prog = items[i];
        LVITEM lvi = {};
        lvi.mask = LVIF_TEXT;
        lvi.iItem = (int)i;
        lvi.iSubItem = 0;

        std::wstring idStr = std::to_wstring(prog.id);
        lvi.pszText = (LPWSTR)idStr.c_str();
        ListView_InsertItem(hListView, &lvi);

        ListView_SetItemText(hListView, (int)i, 1, (LPWSTR)prog.description.c_str());
        ListView_SetItemText(hListView, (int)i, 2, (LPWSTR)prog.startScript.c_str());
        ListView_SetItemText(hListView, (int)i, 3, (LPWSTR)prog.arguments.c_str());  // 新增：显示启动参数
        ListView_SetItemText(hListView, (int)i, 4, (LPWSTR)prog.workingDir.c_str());
    }

    for (int col = 0; col < 5; col++) {
        ListView_SetColumnWidth(hListView, col, LVSCW_AUTOSIZE);
    }
}

// 执行脚本
bool ExecuteScript(const std::wstring& scriptPath, const std::wstring& arguments,
    const std::wstring& workingDir, bool wait, bool showWindow,
    const std::wstring& windowTitle, std::wstring& errorMsg) {

    std::wstring fullPath = scriptPath;

    if (PathIsRelative(fullPath.c_str())) {
        fullPath = workingDir + L"\\" + scriptPath;
        if (PathFileExists(fullPath.c_str()) == FALSE) {
            fullPath = g_app.currentDir + L"\\" + scriptPath;
            if (PathFileExists(fullPath.c_str()) == FALSE) {
                errorMsg = L"文件不存在: " + scriptPath;
                return false;
            }
        }
    }
    else {
        if (PathFileExists(fullPath.c_str()) == FALSE) {
            errorMsg = L"文件不存在: " + scriptPath;
            return false;
        }
    }

    std::wstring workDir = workingDir;
    if (workDir.empty() || workDir == L".") {
        workDir = GetFileDirectory(fullPath);
    }

    if (PathFileExists(workDir.c_str()) == FALSE) {
        errorMsg = L"工作目录不存在: " + workDir;
        return false;
    }

    std::wstring ext = PathFindExtension(fullPath.c_str());
    std::wstring commandLine;

    if (_wcsicmp(ext.c_str(), L".exe") == 0) {
        if (!windowTitle.empty()) {
            if (!arguments.empty()) {
                commandLine = L"cmd.exe /c start \"" + windowTitle + L"\" \"" + fullPath + L"\" " + arguments;
            }
            else {
                commandLine = L"cmd.exe /c start \"" + windowTitle + L"\" \"" + fullPath + L"\"";
            }
        }
        else {
            if (!arguments.empty()) {
                commandLine = L"\"" + fullPath + L"\" " + arguments;
            }
            else {
                commandLine = L"\"" + fullPath + L"\"";
            }
        }
    }
    else if (_wcsicmp(ext.c_str(), L".bat") == 0 || _wcsicmp(ext.c_str(), L".cmd") == 0) {
        if (!windowTitle.empty() && showWindow) {
            commandLine = L"cmd.exe /c start \"" + windowTitle + L"\" \"" + fullPath + L"\"";
        }
        else {
            commandLine = L"cmd.exe /c \"" + fullPath + L"\"";
        }
    }
    else {
        commandLine = L"\"" + fullPath + L"\"";
    }

    STARTUPINFO si = {};
    si.cb = sizeof(STARTUPINFO);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = showWindow ? SW_SHOW : SW_HIDE;

    PROCESS_INFORMATION pi = {};

    DWORD creationFlags = showWindow ? NORMAL_PRIORITY_CLASS : CREATE_NO_WINDOW;
    BOOL result = CreateProcess(
        NULL,
        (LPWSTR)commandLine.c_str(),
        NULL,
        NULL,
        FALSE,
        creationFlags,
        NULL,
        workDir.c_str(),
        &si,
        &pi
    );

    if (!result) {
        DWORD error = GetLastError();
        wchar_t errorMsgBuf[256];
        FormatMessage(FORMAT_MESSAGE_FROM_SYSTEM, NULL, error, 0, errorMsgBuf, 256, NULL);
        errorMsg = L"创建进程失败: " + std::wstring(errorMsgBuf);
        return false;
    }

    CloseHandle(pi.hThread);

    if (wait) {
        WaitForSingleObject(pi.hProcess, INFINITE);
        DWORD exitCode;
        GetExitCodeProcess(pi.hProcess, &exitCode);
        if (exitCode != 0) {
            errorMsg = L"执行失败，退出码: " + std::to_wstring(exitCode);
            CloseHandle(pi.hProcess);
            return false;
        }
        errorMsg = L"执行成功";
    }
    else {
        errorMsg = L"进程已启动 (PID: " + std::to_wstring(pi.dwProcessId) + L")";
    }

    CloseHandle(pi.hProcess);
    return true;
}

// 启动程序
void StartProgram(int index) {
    if (index < 0 || index >= (int)g_app.programs.size()) return;
    const auto& prog = g_app.programs[index];

    std::wstring msg = L"正在启动: " + prog.description;
    UpdateStatusBar(msg.c_str());

    std::wstring errorMsg;

    // 直接启动 executable
    bool startResult = ExecuteScript(
        prog.executable,
        prog.arguments,
        prog.workingDir,
        false,
        true,
        prog.windowTitle,
        errorMsg
    );

    if (startResult) {
        msg = L"启动成功: " + prog.description + L" - " + errorMsg;
    }
    else {
        msg = L"启动失败: " + prog.description + L" - " + errorMsg;
        // 备用方案：尝试使用 start.bat
        UpdateStatusBar(L"直接启动失败，尝试使用 start.bat...");
        bool fallbackResult = ExecuteScript(
            prog.startScript,
            L"",
            prog.workingDir,
            false,
            true,
            prog.windowTitle,
            errorMsg
        );
        if (fallbackResult) {
            msg = L"通过 start.bat 启动成功: " + prog.description;
        }
        else {
            msg = L"启动完全失败: " + prog.description + L" - " + errorMsg;
        }
    }
    UpdateStatusBar(msg.c_str());
}

// 停止程序
void StopProgram(int index) {
    if (index < 0 || index >= (int)g_app.programs.size()) return;
    const auto& prog = g_app.programs[index];

    std::wstring msg = L"正在停止: " + prog.description;
    UpdateStatusBar(msg.c_str());

    std::wstring errorMsg;

    bool result = ExecuteScript(
        prog.stopScript,
        L"",
        prog.workingDir,
        true,
        false,
        L"",
        errorMsg
    );

    if (result) {
        msg = L"停止成功: " + prog.description;
    }
    else {
        msg = L"停止失败: " + prog.description + L" - " + errorMsg;
    }
    UpdateStatusBar(msg.c_str());
}

// 更新状态栏
void UpdateStatusBar(const std::wstring& msg) {
    if (g_app.hStatusBar) {
        SendMessage(g_app.hStatusBar, SB_SETTEXT, 0, (LPARAM)msg.c_str());
    }
}