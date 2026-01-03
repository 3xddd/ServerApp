#pragma once

// TCP通信与日志模块（类内片段）
// 对应实现：ServerAppDlg_Tcp.cpp

// 服务器
CSocket m_serverSocket;
bool m_bServerRunning = false;

// 客户端列表
std::vector<ClientInfo*> m_clients;
CCriticalSection m_csClients;

// 日志缓存
CString m_logText;
int m_logMaxChars = 6000;

// 服务器控制
void StartServer();
void StopServer();
void UpdateServerStatus();

// Socket分发
LRESULT OnSocketEvent(WPARAM wParam, LPARAM lParam);
void OnAccept();
void OnReceive(SOCKET hSocket);
void OnClose(SOCKET hSocket);

// 客户端管理
void AddClient(CSocket* sock, const CString& ip, UINT port);
void RemoveClientBySocket(SOCKET hSocket);
ClientInfo* FindClientBySocket_NoLock(SOCKET hSocket);
void UpdateClientList();

// 清理
void Cleanup();

// 日志
void AppendLogToStatic(const CString& text);
