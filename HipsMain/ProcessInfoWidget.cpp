#include "ProcessInfoWidget.h"
#include <QFont>
#include <QString>

ProcessInfoWidget::ProcessInfoWidget(const QString& titleText, QWidget* parent)
    : QWidget(parent)
{
    initUi();
    // 设置组件标题
    QLabel* pTitleLabel = new QLabel(titleText, this);
    pTitleLabel->setStyleSheet("font-size:14px; font-weight:bold;");
    // 组件内部布局
    QVBoxLayout* pLayout = new QVBoxLayout(this);
    pLayout->addWidget(pTitleLabel);
    pLayout->addWidget(m_pInfoTextEdit);
    pLayout->setContentsMargins(10, 10, 10, 10);
    pLayout->setSpacing(8);
    this->setLayout(pLayout);
}

void ProcessInfoWidget::initUi()
{
    m_pInfoTextEdit = new QTextEdit(this);
    m_pInfoTextEdit->setReadOnly(true);  // 只读，禁止编辑
    m_pInfoTextEdit->setFont(QFont("Consolas", 9)); // 和你原有弹窗字体一致
    m_pInfoTextEdit->setStyleSheet("border:1px solid #cccccc; background-color:white;");
}

void ProcessInfoWidget::setProcessInfo(const PROCESS_CREATE_INFO& processInfo, const char* szSharedMemName)
{
    QString processInfoText;
    // 填充的内容格式和你原有弹窗完全一致，保证风格统一
    processInfoText += "Shared Memory Name: " + QString::fromLocal8Bit(szSharedMemName) + "\n\n";
    processInfoText += "Parent Process Path: " + QString::fromLocal8Bit(processInfo.szParentProcessPath) + "\n\n";
    processInfoText += "Child Process Path: " + QString::fromLocal8Bit(processInfo.szChildProcessPath) + "\n\n";
    processInfoText += "Creation Flags: 0x" + QString::number(processInfo.dwCreationFlags, 16) + "\n\n";
    processInfoText += "Command Line: " + (processInfo.lpCommandLine ? QString::fromLocal8Bit(processInfo.lpCommandLine) : "None") + "\n";
    m_pInfoTextEdit->setText(processInfoText);
}

void ProcessInfoWidget::clearProcessInfo()
{
    m_pInfoTextEdit->clear();
}