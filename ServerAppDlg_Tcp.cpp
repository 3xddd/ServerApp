#include "pch.h"
#include "framework.h"
#include "ServerApp.h"
#include "ServerAppDlg.h"
#include "afxdialogex.h"

#pragma warning(disable:4996)

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

// 服务器启动
void CServerAppDlg::StartServer()
{
    if (m_bServerRunning) return;

    if (!m_serverSocket.Create(9000))
    {
        AppendLogToStatic(_T("创建Socket失败(端口被占用?)"));
        return;
    }

    if (!m_serverSocket.Listen())
    {
        m_serverSocket.Close();
        AppendLogToStatic(_T("监听失败"));
        return;
    }

    // 只监听 accept 和 close
    if (::WSAAsyncSelect(m_serverSocket.m_hSocket, m_hWnd, WM_SOCKET_NOTIFY, FD_ACCEPT | FD_CLOSE) != 0)
    {
        AppendLogToStatic(_T("WSAAsyncSelect 失败"));
        m_serverSocket.Close();
        return;
    }

    m_bServerRunning = true;
    AppendLogToStatic(_T("服务器启动，监听端口 9000"));
    UpdateServerStatus();
}

// 服务器停止
void CServerAppDlg::StopServer()
{
    if (!m_bServerRunning) return;

    if (m_nUpdateTimer)
    {
        KillTimer(m_nUpdateTimer);
        m_nUpdateTimer = 0;
    }

    // 关闭所有客户端
    {
        CSingleLock lock(&m_csClients, TRUE);
        for (auto c : m_clients)
        {
            if (c->socket)
            {
                c->socket->Close();
                delete c->socket;
                c->socket = nullptr;
            }
            delete c;
        }
        m_clients.clear();
    }

    m_serverSocket.Close();
    m_bServerRunning = false;

    m_selectedSock = INVALID_SOCKET;
    AppendLogToStatic(_T("服务器停止"));
    ClearChart();
    UpdateClientList();
    UpdateServerStatus();
}

// 状态刷新：用日志行显示状态
void CServerAppDlg::UpdateServerStatus()
{
    int nClients = 0;
    {
        CSingleLock lock(&m_csClients, TRUE);
        nClients = (int)m_clients.size();
    }

    if (m_pBtnStart) m_pBtnStart->EnableWindow(!m_bServerRunning);
    if (m_pBtnStop)  m_pBtnStop->EnableWindow(m_bServerRunning);

    CString s;
    s.Format(_T("状态：%s  客户端：%d  保存：%s"),
        m_bServerRunning ? _T("运行中") : _T("已停止"),
        nClients,
        m_bSaveData ? _T("ON") : _T("OFF"));

    AppendLogToStatic(s);
}

// Socket事件入口
LRESULT CServerAppDlg::OnSocketEvent(WPARAM wParam, LPARAM lParam)
{
    SOCKET hSocket = (SOCKET)wParam;
    int nEvent = WSAGETSELECTEVENT(lParam);
    int nError = WSAGETSELECTERROR(lParam);

    if (nError != 0)
    {
        if (nEvent == FD_CLOSE)
            OnClose(hSocket);
        return 0;
    }

    switch (nEvent)
    {
    case FD_ACCEPT: OnAccept(); break;
    case FD_READ:   OnReceive(hSocket); break;
    case FD_CLOSE:  OnClose(hSocket); break;
    default: break;
    }

    return 0;
}

// 接受新连接
void CServerAppDlg::OnAccept()
{
    CSocket* pClient = new CSocket;

    if (!m_serverSocket.Accept(*pClient))
    {
        delete pClient;
        return;
    }

    CString ip;
    UINT port = 0;
    pClient->GetPeerName(ip, port);

    // 监听 read 和 close
    if (::WSAAsyncSelect(pClient->m_hSocket, m_hWnd, WM_SOCKET_NOTIFY, FD_READ | FD_CLOSE) != 0)
    {
        pClient->Close();
        delete pClient;
        AppendLogToStatic(_T("客户端WSAAsyncSelect失败"));
        return;
    }

    AddClient(pClient, ip, port);

    CString s;
    s.Format(_T("客户端连接：%s:%u"), ip.GetString(), port);
    AppendLogToStatic(s);

    UpdateServerStatus();
}

// 接收数据：处理粘包，按 '\n' 拆行
void CServerAppDlg::OnReceive(SOCKET hSocket)
{
    ClientInfo* client = nullptr;
    {
        CSingleLock lock(&m_csClients, TRUE);
        client = FindClientBySocket_NoLock(hSocket);
    }
    if (!client || !client->socket) return;

    char buf[2048];
    int n = client->socket->Receive(buf, sizeof(buf));
    if (n <= 0) return;

    client->rxCache.append(buf, buf + n);

    while (true)
    {
        size_t pos = client->rxCache.find('\n');
        if (pos == std::string::npos) break;

        std::string line = client->rxCache.substr(0, pos);
        client->rxCache.erase(0, pos + 1);

        if (!line.empty() && line.back() == '\r') line.pop_back();
        ProcessOneLine(client, line);
    }

    // 传 socket，避免传指针导致断线后悬挂
    PostMessage(WM_DATA_READY, (WPARAM)hSocket, 0);
}

// 客户端断开
void CServerAppDlg::OnClose(SOCKET hSocket)
{
    CString ip;
    UINT port = 0;
    {
        CSingleLock lock(&m_csClients, TRUE);
        ClientInfo* c = FindClientBySocket_NoLock(hSocket);
        if (c) { ip = c->ip; port = c->port; }
    }

    RemoveClientBySocket(hSocket);
    UpdateClientList();
    UpdateServerStatus();

    if (!ip.IsEmpty())
    {
        CString s;
        s.Format(_T("客户端断开：%s:%u"), ip.GetString(), port);
        AppendLogToStatic(s);
    }
    else
    {
        AppendLogToStatic(_T("客户端断开"));
    }
}

// 添加客户端到列表
void CServerAppDlg::AddClient(CSocket* sock, const CString& ip, UINT port)
{
    ClientInfo* c = new ClientInfo;
    c->socket = sock;
    c->ip = ip;
    c->port = port;

    {
        CSingleLock lock(&m_csClients, TRUE);
        m_clients.push_back(c);
    }

    if (m_selectedSock == INVALID_SOCKET && sock)
        m_selectedSock = sock->m_hSocket;

    UpdateClientList();
}

// 查找客户端（调用前必须已锁 m_csClients）
ClientInfo* CServerAppDlg::FindClientBySocket_NoLock(SOCKET hSocket)
{
    for (auto c : m_clients)
    {
        if (c && c->socket && c->socket->m_hSocket == hSocket)
            return c;
    }
    return nullptr;
}

// 移除客户端
void CServerAppDlg::RemoveClientBySocket(SOCKET hSocket)
{
    CSingleLock lock(&m_csClients, TRUE);
    for (auto it = m_clients.begin(); it != m_clients.end(); ++it)
    {
        ClientInfo* c = *it;
        if (c && c->socket && c->socket->m_hSocket == hSocket)
        {
            c->socket->Close();
            delete c->socket;
            c->socket = nullptr;

            delete c;
            m_clients.erase(it);
            break;
        }
    }

    if (m_selectedSock == hSocket)
        m_selectedSock = INVALID_SOCKET;
}

// 刷新客户端列表框
void CServerAppDlg::UpdateClientList()
{
    if (!m_pClientList) return;

    SOCKET keepSock = m_selectedSock;

    m_pClientList->SetRedraw(FALSE);
    m_pClientList->ResetContent();

    int selIndexToRestore = -1;

    CSingleLock lock(&m_csClients, TRUE);
    for (auto c : m_clients)
    {
        CString item;
        item.Format(_T("%s:%u"), c->ip.GetString(), c->port);
        int idx = m_pClientList->AddString(item);

        m_pClientList->SetItemData(idx, (DWORD_PTR)c->socket->m_hSocket);

        if (keepSock != INVALID_SOCKET && c->socket->m_hSocket == keepSock)
            selIndexToRestore = idx;
    }

    if (selIndexToRestore >= 0)
    {
        m_pClientList->SetCurSel(selIndexToRestore);
        m_selectedSock = keepSock;
    }
    else
    {
        if (m_pClientList->GetCount() > 0)
        {
            m_pClientList->SetCurSel(0);
            m_selectedSock = (SOCKET)m_pClientList->GetItemData(0);
        }
    }

    m_pClientList->SetRedraw(TRUE);
    m_pClientList->Invalidate();
}

// 清理资源
void CServerAppDlg::Cleanup()
{
    StopServer();
}

// 追加日志到 Static 控件
void CServerAppDlg::AppendLogToStatic(const CString& text)
{
    if (!m_pStaticInfo) return;

    CString line;
    line.Format(_T("[%s] %s\r\n"), GetCurrentTime().GetString(), text.GetString());

    m_logText += line;

    // 防止日志越积越大导致卡顿，只保留最后 m_logMaxChars 字符
    if (m_logText.GetLength() > m_logMaxChars)
        m_logText = m_logText.Right(m_logMaxChars);

    m_pStaticInfo->SetWindowText(m_logText);
}
