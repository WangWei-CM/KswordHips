#include "HipsMain.h"
#include <QDebug>
#include <QString>
#include <windows.h>
#include <algorithm>
#include "ProcessCreateNotifyDialog.h"

void EnableLowIntegrityCopyData(HWND hwnd)
{
    typedef BOOL(WINAPI* PFN_CHANGEWINDOWMESSAGEFILTEREX)(
        HWND hWnd, UINT message, DWORD action, void* pChangeFilterStruct);

    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (!hUser32) return;

    auto pfn = (PFN_CHANGEWINDOWMESSAGEFILTEREX)GetProcAddress(hUser32, "ChangeWindowMessageFilterEx");
    if (pfn)
    {
        pfn(hwnd, WM_COPYDATA, MSGFLT_ALLOW, nullptr);
    }
    else
    {
        typedef BOOL(WINAPI* PFN_CHANGEWINDOWMESSAGEFILTER)(UINT, DWORD);
        auto pfnOld = (PFN_CHANGEWINDOWMESSAGEFILTER)GetProcAddress(hUser32, "ChangeWindowMessageFilter");
        if (pfnOld)
        {
            pfnOld(WM_COPYDATA, MSGFLT_ADD);
        }
    }
}

HipsMain::HipsMain(QWidget* parent)
    : QMainWindow(parent)
{
    ui.setupUi(this);
    this->hide(); // 主窗口依旧隐藏，后台运行，无任何UI
    this->setWindowTitle("HIPS_Background_Window");
    HWND hwnd = (HWND)this->winId();
    EnableLowIntegrityCopyData(hwnd);
}

HipsMain::~HipsMain()
{
}

bool HipsMain::readProcessCreateInfoFromSharedMem(const char* szSharedMemName, PROCESS_CREATE_INFO& processCreateInfo)
{
    HANDLE hFileMap = CreateFileMappingA(
        INVALID_HANDLE_VALUE,
        nullptr,
        PAGE_READONLY,
        0,
        sizeof(PROCESS_CREATE_INFO),
        szSharedMemName
    );

    if (hFileMap == nullptr) {
        DWORD dwErrCode = GetLastError();
        char szErrMsg[512] = { 0 };
        sprintf_s(szErrMsg, "【打开共享内存失败】\n共享内存名称: %s\n错误代码: %lu\n错误原因: 共享内存不存在/权限不足/已被释放", szSharedMemName, dwErrCode);
        MessageBoxA(NULL, szErrMsg, "HIPS 共享内存错误", MB_OK | MB_ICONERROR | MB_TOPMOST);
        qWarning() << "Open shared mem failed, Error:" << dwErrCode << "SharedMemName:" << szSharedMemName;
        return false;
    }

    LPVOID lpMapView = MapViewOfFile(
        hFileMap,
        FILE_MAP_READ,
        0,
        0,
        sizeof(PROCESS_CREATE_INFO)
    );

    if (lpMapView == nullptr) {
        DWORD dwErrCode = GetLastError();
        char szErrMsg[512] = { 0 };
        sprintf_s(szErrMsg, "【映射共享内存失败】\n共享内存名称: %s\n错误代码: %lu\n错误原因: 内存映射地址失败/内存区域损坏", szSharedMemName, dwErrCode);
        MessageBoxA(NULL, szErrMsg, "HIPS 共享内存错误", MB_OK | MB_ICONERROR | MB_TOPMOST);
        qWarning() << "Map shared mem failed, Error:" << dwErrCode << "SharedMemName:" << szSharedMemName;
        CloseHandle(hFileMap);
        return false;
    }

    memcpy(&processCreateInfo, lpMapView, sizeof(PROCESS_CREATE_INFO));
    UnmapViewOfFile(lpMapView);
    CloseHandle(hFileMap);

    return true;
}

bool HipsMain::nativeEvent(const QByteArray& eventType, void* message, qintptr* result)
{
    Q_UNUSED(eventType);
    MSG* pMsg = reinterpret_cast<MSG*>(message);
    if (pMsg == nullptr) {
        return QMainWindow::nativeEvent(eventType, message, result);
    }

    if (pMsg->message == WM_COPYDATA) {

        COPYDATASTRUCT* pCds = reinterpret_cast<COPYDATASTRUCT*>(pMsg->lParam);
        if (pCds == nullptr || pCds->cbData <= 0 || pCds->lpData == nullptr) {
            MessageBoxA(NULL, "【数据接收异常】\nWM_COPYDATA传递的共享内存名称为空/数据长度非法！", "HIPS 数据接收错误", MB_OK | MB_ICONWARNING | MB_TOPMOST);
            qWarning() << "WM_COPYDATA param invalid, cbData:" << pCds->cbData;
            *result = 0;
            return true;
        }

        char szSharedMemName[MAX_PATH] = { 0 };
        memcpy(szSharedMemName, pCds->lpData, min(pCds->cbData, (SIZE_T)MAX_PATH - 1));

        PROCESS_CREATE_INFO processCreateInfo = { 0 };
        bool bReadSuccess = readProcessCreateInfoFromSharedMem(szSharedMemName, processCreateInfo);
        if (!bReadSuccess) {
            *result = 0;
            return true;
        }

        // 只创建弹窗，弹窗内部自己带三栏布局，主窗口无任何UI
        ProcessCreateNotifyDialog* pNotifyDialog = new ProcessCreateNotifyDialog(processCreateInfo, szSharedMemName, this);
        pNotifyDialog->show();

        *result = 0;
        return true;
    }

    return QMainWindow::nativeEvent(eventType, message, result);
}