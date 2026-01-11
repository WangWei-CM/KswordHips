#pragma once
#include <QtWidgets/QMainWindow>
#include <QtWidgets/QWidget>
#include <QtWidgets/QDialog>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QVBoxLayout>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QTextEdit>
#include <QString>
#include <Windows.h>
#include <cstring>
#include <cstdint>
#include "ui_HipsMain.h"

#pragma pack(push, 8)
typedef struct _PROCESS_CREATE_INFO {
    DWORD dwVersion;
    DWORD dwSharedMemId;
    char szParentProcessPath[MAX_PATH];
    char szChildProcessPath[MAX_PATH];
    LPSTARTUPINFOA lpStartupInfo;
    LPPROCESS_INFORMATION lpProcessInformation;
    DWORD dwCreationFlags;
    LPSTR lpCommandLine;
} PROCESS_CREATE_INFO, * LPPROCESS_CREATE_INFO;
#pragma pack(pop)

class HipsMain : public QMainWindow
{
    Q_OBJECT

public:
    HipsMain(QWidget* parent = nullptr);
    ~HipsMain();

private:
    Ui::HipsMainClass ui;
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;
    bool readProcessCreateInfoFromSharedMem(const char* szSharedMemName, PROCESS_CREATE_INFO& processCreateInfo);
};

void EnableLowIntegrityCopyData(HWND hwnd);