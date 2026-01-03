#include "pch.h"
#include "framework.h"
#include "ServerApp.h"
#include "ServerAppDlg.h"

#include <sstream>
#include <string>
#include <vector>
#include <fstream>
#include <algorithm>
#include <windows.h>
#include <io.h>
#include <direct.h>
#include "AiEval.h"
#pragma warning(disable:4996)

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

// 这里为了不改动接口，复制一份转码工具（仅供保存和评估使用）
static bool IsValidUtf8_SA(const std::string& s)
{
    const unsigned char* p = (const unsigned char*)s.data();
    size_t n = s.size();
    size_t i = 0;
    while (i < n)
    {
        unsigned char c = p[i];
        if (c <= 0x7F) { i++; continue; }

        size_t need = 0;
        if ((c & 0xE0) == 0xC0) need = 1;
        else if ((c & 0xF0) == 0xE0) need = 2;
        else if ((c & 0xF8) == 0xF0) need = 3;
        else return false;

        if (i + need >= n) return false;
        for (size_t k = 1; k <= need; ++k)
            if ((p[i + k] & 0xC0) != 0x80) return false;

        i += need + 1;
    }
    return true;
}

static std::wstring MbToWide_SA(UINT codePage, const std::string& s)
{
    if (s.empty()) return L"";
    int wlen = MultiByteToWideChar(codePage, 0, s.c_str(), -1, nullptr, 0);
    if (wlen <= 0) return L"";
    std::wstring w(wlen, L'\0');
    MultiByteToWideChar(codePage, 0, s.c_str(), -1, &w[0], wlen);
    w.pop_back();
    return w;
}

static std::string WideToMb_SA(UINT codePage, const std::wstring& w)
{
    if (w.empty()) return "";
    int len = WideCharToMultiByte(codePage, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (len <= 0) return "";
    std::string out(len, '\0');
    WideCharToMultiByte(codePage, 0, w.c_str(), -1, &out[0], len, nullptr, nullptr);
    out.pop_back();
    return out;
}

static std::wstring Utf8ToWide_SA(const std::string& u8) { return MbToWide_SA(CP_UTF8, u8); }
static std::string  WideToUtf8_SA(const std::wstring& w) { return WideToMb_SA(CP_UTF8, w); }

static std::string NormalizeToUtf8_SA(const std::string& bytes)
{
    if (bytes.empty()) return {};
    if (IsValidUtf8_SA(bytes)) return bytes;
    return WideToUtf8_SA(MbToWide_SA(CP_ACP, bytes));
}

// 写入UTF-8字符串到CFile
static void WriteUtf8(CFile& f, const std::string& u8)
{
    if (!u8.empty())
        f.Write(u8.data(), (UINT)u8.size());
}

// CSV字段转义：防止姓名含逗号或引号破坏CSV结构
static std::string CsvEscapeUtf8(const std::string& s)
{
    bool needQuote = false;
    for (char ch : s)
    {
        if (ch == ',' || ch == '"' || ch == '\r' || ch == '\n')
        {
            needQuote = true;
            break;
        }
    }
    if (!needQuote) return s;

    std::string out = "\"";
    for (char ch : s)
    {
        if (ch == '"') out += "\"\"";
        else out += ch;
    }
    out += "\"";
    return out;
}

// 拆分CSV行（支持引号）
static std::vector<std::string> SplitCsvLine(const std::string& line)
{
    std::vector<std::string> out;
    std::string cur;
    bool inQuote = false;

    for (size_t i = 0; i < line.size(); ++i)
    {
        char ch = line[i];
        if (inQuote)
        {
            if (ch == '"')
            {
                if (i + 1 < line.size() && line[i + 1] == '"')
                {
                    cur.push_back('"');
                    ++i;
                }
                else inQuote = false;
            }
            else cur.push_back(ch);
        }
        else
        {
            if (ch == '"') inQuote = true;
            else if (ch == ',')
            {
                out.push_back(cur);
                cur.clear();
            }
            else cur.push_back(ch);
        }
    }
    out.push_back(cur);
    return out;
}

// HH:MM:SS 转秒
static bool ParseHmsToSec(const std::string& hms, int& secOut)
{
    int h = 0, m = 0, s = 0;
    if (sscanf_s(hms.c_str(), "%d:%d:%d", &h, &m, &s) != 3) return false;
    if (h < 0 || h > 23 || m < 0 || m > 59 || s < 0 || s > 59) return false;
    secOut = h * 3600 + m * 60 + s;
    return true;
}

static bool InRange(double v, double lo, double hi) { return v >= lo && v <= hi; }

// 保存开关
void CServerAppDlg::ToggleDataSave()
{
    m_bSaveData = !m_bSaveData;
    if (m_pBtnSave) m_pBtnSave->SetWindowText(m_bSaveData ? _T("停止保存") : _T("开始保存"));
    AppendLogToStatic(m_bSaveData ? _T("保存数据：ON") : _T("保存数据：OFF"));

    UpdateServerStatus();
}

CString CServerAppDlg::GetCurrentTime() const
{
    return CTime::GetCurrentTime().Format(_T("%H:%M:%S"));
}

CString CServerAppDlg::GetCurrentDate() const
{
    return CTime::GetCurrentTime().Format(_T("%Y%m%d"));
}

CString CServerAppDlg::MakeClientFilePath(const ClientInfo* client) const
{
    CString dayFolder = m_strDataPath + GetCurrentDate() + _T("\\");
    if (_waccess(dayFolder, 0) == -1) _wmkdir(dayFolder);

    CString file;
    file.Format(_T("%s%s_%u.csv"), dayFolder.GetString(), client->ip.GetString(), client->port);
    return file;
}

// 保存一行CSV
void CServerAppDlg::SaveClientLine(ClientInfo* client, double v1, double v2, double v3)
{
    CString path = MakeClientFilePath(client);

    CFile f;
    if (!f.Open(path, CFile::modeWrite | CFile::modeCreate | CFile::modeNoTruncate))
        return;

    f.SeekToEnd();

    // 新文件写BOM和表头（表头中文或英文都可以，这里保留中文表头）
    if (f.GetLength() == 0)
    {
        const unsigned char bom[3] = { 0xEF, 0xBB, 0xBF };
        f.Write(bom, 3);
        WriteUtf8(f, WideToUtf8_SA(L"时间,姓名,顶椎压力,弯曲角度,腰椎压力\r\n"));
    }

    CString t = GetCurrentTime();
    std::string timeUtf8 = WideToUtf8_SA(std::wstring((LPCWSTR)CStringW(t)));

    std::string nameUtf8 = CsvEscapeUtf8(client->patientName);

    char line[1024];
    sprintf_s(line, "%s,%s,%.6g,%.6g,%.6g\r\n",
        timeUtf8.c_str(),
        nameUtf8.c_str(),
        v1, v2, v3);

    WriteUtf8(f, line);
    f.Close();
}

// 最近N分钟疗效评估
bool CServerAppDlg::EvaluateCsvLastMinutes(const CString& path, int minutes, EvalResult& out)
{
    out = EvalResult{};

    std::ifstream fin(path, std::ios::binary);
    if (!fin.is_open()) return false;

    std::string content((std::istreambuf_iterator<char>(fin)), std::istreambuf_iterator<char>());
    fin.close();
    if (content.empty()) return false;

    // 去UTF-8 BOM
    if (content.size() >= 3 &&
        (unsigned char)content[0] == 0xEF &&
        (unsigned char)content[1] == 0xBB &&
        (unsigned char)content[2] == 0xBF)
    {
        content.erase(0, 3);
    }

    struct Rec { int sec = 0; std::string nameUtf8; double top = 0, lum = 0; };
    std::vector<Rec> recs;
    recs.reserve(4096);

    size_t start = 0;
    while (start < content.size())
    {
        size_t end = content.find('\n', start);
        if (end == std::string::npos) end = content.size();
        std::string line = content.substr(start, end - start);
        start = end + 1;

        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;

        // 跳过表头
        if (line.find("时间") != std::string::npos && line.find("姓名") != std::string::npos)
            continue;

        auto cols = SplitCsvLine(line);
        if (cols.size() < 5) continue;

        int sec = 0;
        if (!ParseHmsToSec(cols[0], sec)) continue;

        std::string name = NormalizeToUtf8_SA(cols[1]);

        double top = 0, lum = 0;
        try {
            top = std::stod(cols[2]);
            lum = std::stod(cols[4]);
        }
        catch (...) { continue; }

        recs.push_back(Rec{ sec, name, top, lum });
    }

    if (recs.empty()) return false;

    // 只有一条数据也输出结果
    if (recs.size() == 1)
    {
        out.nameUtf8 = recs[0].nameUtf8.empty() ? std::string("未知") : recs[0].nameUtf8;
        out.wearSec = 0.0;
        out.avgTop = recs[0].top;
        out.avgLum = recs[0].lum;
        out.maxTop = recs[0].top;
        out.maxLum = recs[0].lum;
        out.topRate = out.lumRate = out.bothRate = 0.0;
        return true;
    }

    int lastSec = recs.back().sec;
    int winStart = lastSec - minutes * 60;
    if (winStart < 0) winStart = 0;

    size_t beginIdx = 0;
    while (beginIdx + 1 < recs.size() && recs[beginIdx].sec < winStart) ++beginIdx;

    double wearSec = 0.0;
    double topSum = 0.0, lumSum = 0.0;
    double topIn = 0.0, lumIn = 0.0, bothIn = 0.0;
    double maxTop = 0.0, maxLum = 0.0;

    std::string lastName;
    for (size_t i = beginIdx; i + 1 < recs.size(); ++i)
    {
        const auto& a = recs[i];
        const auto& b = recs[i + 1];

        int dt = b.sec - a.sec;
        if (dt <= 0) continue;

        if (!a.nameUtf8.empty()) lastName = a.nameUtf8;

        bool wearing = !(a.top == 0.0 && a.lum == 0.0);
        if (!wearing) continue;

        wearSec += (double)dt;
        topSum += a.top * (double)dt;
        lumSum += a.lum * (double)dt;

        if (a.top > maxTop) maxTop = a.top;
        if (a.lum > maxLum) maxLum = a.lum;

        bool topOk = InRange(a.top, 30.0, 50.0);
        bool lumOk = InRange(a.lum, 20.0, 40.0);

        if (topOk) topIn += (double)dt;
        if (lumOk) lumIn += (double)dt;
        if (topOk && lumOk) bothIn += (double)dt;
    }

    out.nameUtf8 = lastName.empty() ? std::string("未知") : lastName;
    out.wearSec = wearSec;
    out.maxTop = maxTop;
    out.maxLum = maxLum;

    if (wearSec > 0.0)
    {
        out.avgTop = topSum / wearSec;
        out.avgLum = lumSum / wearSec;

        out.topRate = (topIn / wearSec) * 100.0;
        out.lumRate = (lumIn / wearSec) * 100.0;
        out.bothRate = (bothIn / wearSec) * 100.0;
    }
    return true;
}

// 评估结果格式化
CString CServerAppDlg::FormatEvalResult(const EvalResult& r) const
{
    int sec = (int)(r.wearSec + 0.5);
    int mm = sec / 60;
    int ss = sec % 60;

    CString wname(Utf8ToWide_SA(r.nameUtf8).c_str());

    CString s;
    s.Format(_T("【最近5分钟疗效评估】\r\n")
        _T("姓名：%s\r\n")
        _T("佩戴时长：%d分%02d秒（剔除压力为0时段）\r\n")
        _T("平均顶椎：%.2fN   最大顶椎：%.2fN\r\n")
        _T("平均腰椎：%.2fN   最大腰椎：%.2fN\r\n")
        _T("顶椎有效率(30-50N)：%.1f%%\r\n")
        _T("腰椎有效率(20-40N)：%.1f%%\r\n")
        _T("同时有效率：%.1f%%\r\n"),
        wname, mm, ss,
        r.avgTop, r.maxTop,
        r.avgLum, r.maxLum,
        r.topRate, r.lumRate, r.bothRate);
    return s;
}

// 选择CSV并评估
void CServerAppDlg::OnBnClickedButtonLoadCsvEval()
{
    CFileDialog dlg(TRUE, _T("csv"), nullptr,
        OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST,
        _T("CSV Files (*.csv)|*.csv||"),
        this);

    if (dlg.DoModal() != IDOK) return;

    CString path = dlg.GetPathName();

    EvalResult r;
    if (!EvaluateCsvLastMinutes(path, 5, r))
    {
        if (m_pStaticEval) m_pStaticEval->SetWindowText(_T("读取/计算失败：请确认CSV含：时间,姓名,顶椎压力,弯曲角度,腰椎压力"));
        return;
    }

    CString msg = FormatEvalResult(r);

    CString aiText, errText;

    // 先给一个提示，避免觉得没反应（同步请求可能会等1-2秒）
    AppendLogToStatic(_T("开始调用AI评估..."));

    if (AiEval::Run(msg, aiText, errText))
    {
        AppendLogToStatic(_T("AI评估成功"));

        // AI 成功：显示在评估区
        CString all = msg + _T("\r\nAI总结：\r\n") + aiText;
        if (m_pStaticEval) m_pStaticEval->SetWindowText(all);
    }
    else
    {
        // AI 失败：失败原因写到 STATIC_INFO（日志区）
        AppendLogToStatic(_T("AI评估失败："));
        AppendLogToStatic(errText);

        // 评估区仍然保留原来的本地评估结果，避免空白
        if (m_pStaticEval) m_pStaticEval->SetWindowText(msg);
    }

}
