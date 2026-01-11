#include "ProcessCreateNotifyDialog.h"
#include <QtWidgets/QVBoxLayout>
#include <QtWidgets/QHBoxLayout>
#include <QFont>
#include <QDebug>
#include <QLabel>

ProcessCreateNotifyDialog::ProcessCreateNotifyDialog(const PROCESS_CREATE_INFO& processInfo, const char* szSharedMemName, QWidget* parent)
    : QDialog(parent)
    , m_processCreateInfo(processInfo)
    , m_pLeftProcessWidget(nullptr)
    , m_pRightProcessWidget(nullptr)
{
    strcpy_s(m_szSharedMemName, MAX_PATH, szSharedMemName);
    this->setWindowTitle("Process Create Notification");
    this->setFixedSize(600, 400);  // 你原来的弹窗尺寸，不变
    this->setAttribute(Qt::WA_DeleteOnClose); // 你原来的内存释放策略，不变
    initUi();
}

// ========== 【唯一修改的函数】弹窗内部改为 上+左+右 三栏布局 ==========
void ProcessCreateNotifyDialog::initUi()
{
    // 1. 弹窗的主布局 - 垂直布局：上栏 → 左右栏 → 按钮栏
    QVBoxLayout* pMainLayout = new QVBoxLayout(this);
    pMainLayout->setContentsMargins(20, 20, 20, 20);
    pMainLayout->setSpacing(15);
    this->setLayout(pMainLayout);

    // ========== 上栏：顶部整行标题，宽度占满整个弹窗【你的要求】 ==========
    QLabel* pTitleLabel = new QLabel("<h3>Detected New Process Create Request</h3>", this);
    pMainLayout->addWidget(pTitleLabel);

    // ========== 下栏：水平布局包裹左右组件 【核心：左右宽度之和 = 上栏宽度】 ==========
    QWidget* pContentWidget = new QWidget(this);
    QHBoxLayout* pHorLayout = new QHBoxLayout(pContentWidget);
    pHorLayout->setContentsMargins(0, 0, 0, 0); // 关键：无外边距 → 左右总宽度严格等于上栏宽度
    pHorLayout->setSpacing(10); // 左右组件之间的间距，可微调

    // 创建左右两个复用的进程组件，零重复代码
    m_pLeftProcessWidget = new ProcessInfoWidget("Left Panel - Process Info", this);
    m_pRightProcessWidget = new ProcessInfoWidget("Right Panel - Process Info", this);
    // 给左右组件填充进程信息，内容一致（你要不同内容的话，这里传不同数据即可）
    m_pLeftProcessWidget->setProcessInfo(m_processCreateInfo, m_szSharedMemName);
    m_pRightProcessWidget->setProcessInfo(m_processCreateInfo, m_szSharedMemName);

    // 加入水平布局，自动平分宽度，总和等于上栏宽度
    pHorLayout->addWidget(m_pLeftProcessWidget);
    pHorLayout->addWidget(m_pRightProcessWidget);
    pMainLayout->addWidget(pContentWidget);

    // ========== 底部按钮栏：保留你原来的Allow/Deny，逻辑完全不变 ==========
    QPushButton* pAllowBtn = new QPushButton("Allow", this);
    QPushButton* pDenyBtn = new QPushButton("Deny", this);
    QHBoxLayout* pBtnLayout = new QHBoxLayout();
    pBtnLayout->addStretch();
    pBtnLayout->addWidget(pAllowBtn);
    pBtnLayout->addSpacing(20);
    pBtnLayout->addWidget(pDenyBtn);
    pBtnLayout->addStretch();
    pMainLayout->addLayout(pBtnLayout);

    // ========== 你原来的信号槽绑定，完全不变 ==========
    connect(pAllowBtn, &QPushButton::clicked, this, &ProcessCreateNotifyDialog::onAllowButtonClicked);
    connect(pDenyBtn, &QPushButton::clicked, this, &ProcessCreateNotifyDialog::onDenyButtonClicked);
}

// ========== 你原来的槽函数，完全不变 ==========
void ProcessCreateNotifyDialog::onAllowButtonClicked()
{
    qInfo() << "[Allow] Shared Mem:" << QString::fromLocal8Bit(m_szSharedMemName)
        << "Child Process:" << QString::fromLocal8Bit(m_processCreateInfo.szChildProcessPath);
    this->close();
}

void ProcessCreateNotifyDialog::onDenyButtonClicked()
{
    qInfo() << "[Deny] Shared Mem:" << QString::fromLocal8Bit(m_szSharedMemName)
        << "Child Process:" << QString::fromLocal8Bit(m_processCreateInfo.szChildProcessPath);
    this->close();
}