#pragma once

// 数据存储与读取分析模块（类内片段）
// 对应实现：ServerAppDlg_StorageAnalysis.cpp

// 保存开关与路径
bool m_bSaveData = false;
CString m_strDataPath;

// 保存
void ToggleDataSave();
void SaveClientLine(ClientInfo* client, double v1, double v2, double v3);
CString GetCurrentTime() const;
CString GetCurrentDate() const;
CString MakeClientFilePath(const ClientInfo* client) const;

// 评估结构体
struct EvalResult
{
    std::string nameUtf8;
    double wearSec = 0.0;

    double avgTop = 0.0, avgLum = 0.0;
    double maxTop = 0.0, maxLum = 0.0;

    double topRate = 0.0;
    double lumRate = 0.0;
    double bothRate = 0.0;
};

bool EvaluateCsvLastMinutes(const CString& path, int minutes, EvalResult& out);
CString FormatEvalResult(const EvalResult& r) const;
