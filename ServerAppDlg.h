#pragma once
#include <afxsock.h>
#include <string>
#include <vector>
#include <io.h>
#include <direct.h>
#include <windows.h>
#include "ChartCtrl_source/ChartCtrl.h"

// 自定义套接字通知消息编号
// 用于接收 WSAAsyncSelect 投递的网络事件消息
#ifndef WM_SOCKET_NOTIFY
#define WM_SOCKET_NOTIFY (WM_USER + 100)
#endif

// 自定义数据就绪消息编号
// 用于在收到并解析完一帧数据后 通知界面刷新或绘图
#ifndef WM_DATA_READY
#define WM_DATA_READY (WM_USER + 101)
#endif

// 图表折线对象前置声明
class CChartLineSerie;

// 保存单个客户端连接的相关信息
struct ClientInfo
{
    // 客户端套接字指针 用于收发数据和断开连接
    CSocket* socket = nullptr;

    // 客户端 IP 地址
    CString ip;

    // 客户端端口
    UINT port = 0;

    // 病人姓名 使用 UTF8 存储 便于网络传输
    std::string patientName;

    // 三路数据缓存 用于画图或分析
    std::vector<double> data1;
    std::vector<double> data2;
    std::vector<double> data3;

    // 接收缓存 用于处理分包粘包 按行拼接后再解析
    std::string rxCache;

    // 上一次报警的时间戳 用于限频或防止频繁弹窗
    ULONGLONG lastAlarmTick = 0;
};

// 服务器端主对话框类
class CServerAppDlg : public CDialogEx
{
public:
    // 构造函数
    CServerAppDlg(CWnd* pParent = nullptr);

    // 析构函数 用于释放服务器资源和客户端连接
    virtual ~CServerAppDlg();

#ifdef AFX_DESIGN_TIME
    // 设计阶段对话框资源 ID
    enum { IDD = IDD_SERVERAPP_DIALOG };
#endif

protected:
    // 对话框初始化 在这里初始化控件 启动定时器 初始化网络等
    virtual BOOL OnInitDialog();

    // 控件与成员变量的数据交换函数
    virtual void DoDataExchange(CDataExchange* pDX);

    // 窗口消息处理函数
    // 这里通常处理自定义消息 例如 WM_SOCKET_NOTIFY 和 WM_DATA_READY
    virtual LRESULT WindowProc(UINT message, WPARAM wParam, LPARAM lParam);

    // 窗口销毁回调 用于停止服务器 关闭连接 释放资源
    afx_msg void OnDestroy();

    // 定时器回调 用于周期刷新界面 处理超时等逻辑
    afx_msg void OnTimer(UINT_PTR nIDEvent);

    // 客户端列表选择变化事件
    afx_msg void OnLbnSelchangeListClients();

    // 数据流选择变化事件 例如选择显示哪一路数据
    afx_msg void OnCbnSelchangeComboStream();

    // 启动服务器按钮点击事件
    afx_msg void OnBnClickedButtonStartServer();

    // 停止服务器按钮点击事件
    afx_msg void OnBnClickedButtonStopServer();

    // 保存控制数据按钮点击事件 例如保存为 CSV 或保存分析结果
    afx_msg void OnBnClickedButtonSaveControl();

    // 加载 CSV 并评估按钮点击事件
    afx_msg void OnBnClickedButtonLoadCsvEval();

    // 数据就绪消息处理函数
    // wParam lParam 可携带客户端标识或数据索引
    afx_msg LRESULT OnDataReady(WPARAM wParam, LPARAM lParam);

    // MFC 消息映射声明
    DECLARE_MESSAGE_MAP()

private:
    // 界面控件指针 用于操作 UI
    CListBox* m_pClientList = nullptr;   // 客户端列表框
    CStatic* m_pStaticInfo = nullptr;    // 信息显示区域
    CStatic* m_pStaticEval = nullptr;    // 评估结果显示区域
    CButton* m_pBtnStart = nullptr;      // 启动按钮
    CButton* m_pBtnStop = nullptr;       // 停止按钮
    CButton* m_pBtnSave = nullptr;       // 保存按钮
    CComboBox* m_pStreamCombo = nullptr; // 数据流选择下拉框

    // 当前显示的数据流编号
    int m_currentStream = 0;

    // 当前选中的客户端 socket 句柄
    // 用于确定图表显示和信息显示的对象
    SOCKET m_selectedSock = INVALID_SOCKET;

    // 定时器句柄 用于定时刷新界面或图表
    UINT_PTR m_nUpdateTimer = 0;

private:
    // 将服务器功能拆分到多个头文件中 便于管理
    // Tcp 相关 收发连接处理
#include "ServerAppDlg_Tcp.h"

    // 数据解析 业务处理 报警逻辑
#include "ServerAppDlg_Data.h"

    // 存储与分析 例如保存CSV 读取CSV 评估计算
#include "ServerAppDlg_StorageAnalysis.h"

    // 图表绘制相关 例如折线初始化 刷新显示 切换曲线
#include "ServerAppDlg_Chart.h"
};
