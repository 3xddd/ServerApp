// ServerApp.cpp: 定义应用程序的类行为
//

#include "pch.h"
#include "framework.h"
#include "ServerApp.h"
#include "ServerAppDlg.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#endif


// CServerAppApp

BEGIN_MESSAGE_MAP(CServerAppApp, CWinApp)
	ON_COMMAND(ID_HELP, &CWinApp::OnHelp)
END_MESSAGE_MAP()


// CServerAppApp 构造函数
CServerAppApp::CServerAppApp()
{
	// 支持重新启动管理器
	m_dwRestartManagerSupportFlags = AFX_RESTART_MANAGER_SUPPORT_RESTART;
}


// 唯一的应用程序对象
CServerAppApp theApp;


// CServerAppApp 初始化
BOOL CServerAppApp::InitInstance()
{
	// 初始化公共控件
	INITCOMMONCONTROLSEX InitCtrls;
	InitCtrls.dwSize = sizeof(InitCtrls);
	InitCtrls.dwICC = ICC_WIN95_CLASSES;
	InitCommonControlsEx(&InitCtrls);

	CWinApp::InitInstance();

	if (!AfxSocketInit())
	{
		AfxMessageBox(_T("Socket 初始化失败"));
		return FALSE;
	}

	AfxEnableControlContainer();

	// Shell 管理器
	CShellManager* pShellManager = new CShellManager;

	// 使用 Windows 原生视觉管理器
	CMFCVisualManager::SetDefaultManager(
		RUNTIME_CLASS(CMFCVisualManagerWindows)
	);

	// 注册表键
	SetRegistryKey(_T("ServerApp"));

	// 创建并显示对话框
	CServerAppDlg dlg;
	m_pMainWnd = &dlg;
	dlg.DoModal();

	// 清理 shell 管理器
	if (pShellManager != nullptr)
	{
		delete pShellManager;
	}

#if !defined(_AFXDLL) && !defined(_AFX_NO_MFC_CONTROLS_IN_DIALOGS)
	ControlBarCleanUp();
#endif

	// 对话框关闭后退出程序
	return FALSE;
}
