#pragma once

#include <QtWidgets/QWidget>
#include <QtWidgets/QTextEdit>
#include <QtWidgets/QVBoxLayout>
#include <QtWidgets/QLabel>
#include "HipsMain.h" // 引入进程信息结构体

// 可复用的进程信息展示组件【核心】
// 继承QWidget，可嵌入任意布局，左右两栏共用该组件，无限复用
class ProcessInfoWidget : public QWidget
{
    Q_OBJECT
public:
    explicit ProcessInfoWidget(const QString& titleText, QWidget* parent = nullptr);
    ~ProcessInfoWidget() = default;

    // 对外提供的核心接口：设置要展示的进程信息
    // 外部只需调用该接口，组件自动刷新展示内容，完全解耦
    void setProcessInfo(const PROCESS_CREATE_INFO& processInfo, const char* szSharedMemName);

    // 清空当前组件的进程信息
    void clearProcessInfo();

private:
    QTextEdit* m_pInfoTextEdit; // 进程信息展示框
    void initUi(); // 初始化组件UI，内部完成，外部无需关心
};