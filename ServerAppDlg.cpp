#include "pch.h"
#include "framework.h"
#include "ServerApp.h"
#include "ServerAppDlg.h"
#include "afxdialogex.h"

#include "ChartCtrl_source/ChartLineSerie.h"
#include "ChartCtrl_source/ChartStandardAxis.h"

// 关闭不安全函数警告 例如 sprintf 等
#pragma warning(disable:4996)

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

BEGIN_MESSAGE_MAP(CServerAppDlg, CDialogEx)
    // 窗口销毁消息
    ON_WM_DESTROY()

    // 定时器消息
    ON_WM_TIMER()

    // 启动服务器按钮点击事件
    ON_BN_CLICKED(IDC_BUTTON_START_SERVER, &CServerAppDlg::OnBnClickedButtonStartServer)

    // 停止服务器按钮点击事件
    ON_BN_CLICKED(IDC_BUTTON_STOP_SERVER, &CServerAppDlg::OnBnClickedButtonStopServer)

    // 保存控制按钮点击事件
    ON_BN_CLICKED(IDC_BUTTON_SAVE_CONTROL, &CServerAppDlg::OnBnClickedButtonSaveControl)

    // 客户端列表选择变化事件
    ON_LBN_SELCHANGE(IDC_LIST_CLIENTS, &CServerAppDlg::OnLbnSelchangeListClients)

    // 数据流下拉框选择变化事件
    ON_CBN_SELCHANGE(IDC_COMBO_STREAM, &CServerAppDlg::OnCbnSelchangeComboStream)

#ifdef IDC_BUTTON_LOAD_CSV_EVAL
    // 如果界面上有该按钮 则绑定加载CSV评估按钮事件
    ON_BN_CLICKED(IDC_BUTTON_LOAD_CSV_EVAL, &CServerAppDlg::OnBnClickedButtonLoadCsvEval)
#endif

    // 自定义数据就绪消息 用于收到并解析完数据后刷新界面和图表
    ON_MESSAGE(WM_DATA_READY, &CServerAppDlg::OnDataReady)
END_MESSAGE_MAP()

CServerAppDlg::CServerAppDlg(CWnd* pParent)
    : CDialogEx(IDD_SERVERAPP_DIALOG, pParent)
{
    // 构造函数 只调用基类构造
}

CServerAppDlg::~CServerAppDlg()
{
    // 析构时清理资源 关闭服务器与所有客户端连接
    Cleanup();
}

BOOL CServerAppDlg::OnInitDialog()
{
    // 对话框初始化
    CDialogEx::OnInitDialog();

    // 获取控件指针 便于后续操作控件
    m_pClientList = (CListBox*)GetDlgItem(IDC_LIST_CLIENTS);
    m_pStaticInfo = (CStatic*)GetDlgItem(IDC_STATIC_INFO);
    m_pStaticEval = (CStatic*)GetDlgItem(IDC_STATIC_EVAL);
    m_pBtnStart = (CButton*)GetDlgItem(IDC_BUTTON_START_SERVER);
    m_pBtnStop = (CButton*)GetDlgItem(IDC_BUTTON_STOP_SERVER);
    m_pBtnSave = (CButton*)GetDlgItem(IDC_BUTTON_SAVE_CONTROL);

    // 初始化下拉框 选择显示哪一路数据
    m_pStreamCombo = (CComboBox*)GetDlgItem(IDC_COMBO_STREAM);
    if (m_pStreamCombo)
    {
        // 清空并重新添加选项
        m_pStreamCombo->ResetContent();
        m_pStreamCombo->AddString(_T("顶椎压力"));
        m_pStreamCombo->AddString(_T("弯曲角度"));
        m_pStreamCombo->AddString(_T("腰椎压力"));

        // 默认选中第一项
        m_pStreamCombo->SetCurSel(0);
        m_currentStream = 0;
    }

    // 设置数据保存目录为 当前目录下的 Data 文件夹
    m_strDataPath = _T(".\\Data\\");
    if (_waccess(m_strDataPath, 0) == -1)
        _wmkdir(m_strDataPath);

    // 初始化图表控件
    InitChart();

    // 更新服务器状态到界面
    UpdateServerStatus();
    return TRUE;
}

void CServerAppDlg::DoDataExchange(CDataExchange* pDX)
{
    // 控件和成员变量的数据交换
    CDialogEx::DoDataExchange(pDX);

    // 将对话框上的图表控件与成员变量 m_chart 绑定
    DDX_Control(pDX, IDC_STATIC_CHART, m_chart);
}

LRESULT CServerAppDlg::WindowProc(UINT message, WPARAM wParam, LPARAM lParam)
{
    // 如果收到套接字异步通知消息 则转交给套接字事件处理函数
    if (message == WM_SOCKET_NOTIFY)
        return OnSocketEvent(wParam, lParam);

    // 其他消息交给基类默认处理
    return CDialogEx::WindowProc(message, wParam, lParam);
}

void CServerAppDlg::OnDestroy()
{
    // 窗口销毁前清理资源
    Cleanup();

    // 调用基类处理
    CDialogEx::OnDestroy();
}

void CServerAppDlg::OnTimer(UINT_PTR nIDEvent)
{
    if (nIDEvent == 1)
    {
        // 可选 定时刷新当前选中的客户端数据到图表
        ClientInfo* c = nullptr;
        SOCKET s = m_selectedSock;

        // 只有选中了某个客户端才刷新
        if (s != INVALID_SOCKET)
        {
            // 加锁保护客户端列表 避免多线程或异步访问冲突
            CSingleLock lock(&m_csClients, TRUE);

            // 根据 socket 查找对应的客户端信息
            c = FindClientBySocket_NoLock(s);
        }

        // 找到客户端则刷新图表
        if (c) UpdateChart(c);
    }

    // 调用基类处理
    CDialogEx::OnTimer(nIDEvent);
}

// 按钮事件 这里只做分发 具体逻辑在其他函数中实现
void CServerAppDlg::OnBnClickedButtonStartServer() { StartServer(); }
void CServerAppDlg::OnBnClickedButtonStopServer() { StopServer(); }
void CServerAppDlg::OnBnClickedButtonSaveControl() { ToggleDataSave(); }

// 选择不同客户端后 更新当前选中 socket 并刷新图表
void CServerAppDlg::OnLbnSelchangeListClients()
{
    if (!m_pClientList) return;

    // 获取当前选中的条目索引
    int sel = m_pClientList->GetCurSel();
    if (sel == LB_ERR) return;

    // 从列表项数据中取出 socket 句柄
    m_selectedSock = (SOCKET)m_pClientList->GetItemData(sel);

    // 查找对应客户端并刷新图表
    ClientInfo* c = nullptr;
    {
        CSingleLock lock(&m_csClients, TRUE);
        c = FindClientBySocket_NoLock(m_selectedSock);
    }
    if (c) UpdateChart(c);
}

// 下拉框切换显示的数据流后 刷新图表
void CServerAppDlg::OnCbnSelchangeComboStream()
{
    if (!m_pStreamCombo) return;

    // 当前选择的显示通道 0顶椎 1角度 2腰椎
    m_currentStream = m_pStreamCombo->GetCurSel();

    // 取当前选中的客户端 刷新图表
    ClientInfo* c = nullptr;
    {
        CSingleLock lock(&m_csClients, TRUE);
        c = FindClientBySocket_NoLock(m_selectedSock);
    }
    if (c) UpdateChart(c);
}

// 收到数据后刷新UI 只刷新当前选中客户端对应的图表
LRESULT CServerAppDlg::OnDataReady(WPARAM wParam, LPARAM)
{
    // wParam 携带产生数据的客户端 socket
    SOCKET s = (SOCKET)wParam;

    // 找到该 socket 对应的客户端信息
    ClientInfo* incoming = nullptr;
    {
        CSingleLock lock(&m_csClients, TRUE);
        incoming = FindClientBySocket_NoLock(s);
    }

    // 找不到或 socket 无效则不处理
    if (!incoming || !incoming->socket) return 0;

    // 如果还没选择过客户端 则默认选中第一个收到数据的客户端
    if (m_selectedSock == INVALID_SOCKET)
        m_selectedSock = s;

    // 只有当前选中的客户端才刷新图表
    if (s == m_selectedSock)
        UpdateChart(incoming);

    return 0;
}
