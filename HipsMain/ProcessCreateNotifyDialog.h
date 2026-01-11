#pragma once
#include <QtWidgets/QDialog>
#include <Windows.h>
#include <cstring>
#include "ProcessInfoWidget.h" // 引入复用组件

class ProcessCreateNotifyDialog : public QDialog
{
    //Q_OBJECT

public:
    explicit ProcessCreateNotifyDialog(const PROCESS_CREATE_INFO& processInfo, const char* szSharedMemName, QWidget* parent = nullptr);
    ~ProcessCreateNotifyDialog() = default;

private slots:
    void onAllowButtonClicked();
    void onDenyButtonClicked();

private:
    PROCESS_CREATE_INFO m_processCreateInfo;
    char m_szSharedMemName[MAX_PATH];
    ProcessInfoWidget* m_pLeftProcessWidget;  // 新增：左栏进程组件
    ProcessInfoWidget* m_pRightProcessWidget; // 新增：右栏进程组件
    void initUi(); // 只改这个函数的实现，声明不变
};