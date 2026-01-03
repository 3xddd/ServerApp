#include "pch.h"
#include "framework.h"
#include "ServerApp.h"
#include "ServerAppDlg.h"
#include <sstream>
#include <string>
#include <vector>
#include <windows.h>

#pragma warning(disable:4996)

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

// 判断一个字节序列是否为合法UTF8
// 原理 按UTF8编码规则检查每个多字节字符的续字节是否满足 10xxxxxx
static bool IsValidUtf8(const std::string& s)
{
    const unsigned char* p = (const unsigned char*)s.data();
    size_t n = s.size();
    size_t i = 0;

    while (i < n)
    {
        unsigned char c = p[i];

        // 0x00到0x7F 是单字节ASCII 直接跳过
        if (c <= 0x7F) { i++; continue; }

        // need 表示当前多字节字符还需要几个续字节
        size_t need = 0;

        // 110xxxxx 表示两字节字符 还需要1个续字节
        if ((c & 0xE0) == 0xC0) need = 1;
        // 1110xxxx 表示三字节字符 还需要2个续字节
        else if ((c & 0xF0) == 0xE0) need = 2;
        // 11110xxx 表示四字节字符 还需要3个续字节
        else if ((c & 0xF8) == 0xF0) need = 3;
        else
        {
            // 不是合法的UTF8起始字节
            return false;
        }

        // 剩余长度不够装下续字节 则非法
        if (i + need >= n) return false;

        // 检查每个续字节格式 必须满足 10xxxxxx
        for (size_t k = 1; k <= need; ++k)
        {
            if ((p[i + k] & 0xC0) != 0x80) return false;
        }

        // 跳过当前字符的全部字节
        i += need + 1;
    }

    return true;
}

// 多字节字符串转宽字符
// codePage 指定输入字符串编码 CP_UTF8表示UTF8 CP_ACP表示系统默认编码
// 返回值为宽字符字符串 便于 MFC CString 显示中文
static std::wstring MbToWide(UINT codePage, const std::string& s)
{
    // 空字符串直接返回空
    if (s.empty()) return L"";

    // 先计算需要多少宽字符空间
    int wlen = MultiByteToWideChar(codePage, 0, s.c_str(), -1, nullptr, 0);
    if (wlen <= 0) return L"";

    // 分配缓冲区 注意 wlen 包含结尾的0
    std::wstring w(wlen, L'\0');

    // 执行转换
    MultiByteToWideChar(codePage, 0, s.c_str(), -1, &w[0], wlen);

    // 去掉最后的结束符 让 w 成为正常字符串长度
    w.pop_back();
    return w;
}

// 宽字符转多字节字符串
// codePage 指定输出编码 CP_UTF8或CP_ACP
// 返回值为多字节字符串 用于网络传输或文件保存
static std::string WideToMb(UINT codePage, const std::wstring& w)
{
    if (w.empty()) return "";

    // 计算转换后字节数 len 包含结尾0
    int len = WideCharToMultiByte(codePage, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (len <= 0) return "";

    // 分配缓冲区
    std::string out(len, '\0');

    // 执行转换
    WideCharToMultiByte(codePage, 0, w.c_str(), -1, &out[0], len, nullptr, nullptr);

    // 去掉最后的结束符
    out.pop_back();
    return out;
}

// UTF8 转宽字符
static std::wstring Utf8ToWide(const std::string& u8)
{
    return MbToWide(CP_UTF8, u8);
}

// 宽字符转 UTF8
static std::string WideToUtf8(const std::wstring& w)
{
    return WideToMb(CP_UTF8, w);
}

// 名字规范化函数
// 目的 统一让服务器内部保存的 patientName 都是UTF8
// 逻辑 如果 nameBytes 本身是UTF8 直接返回
// 否则认为它是系统默认编码 常见是GBK 使用CP_ACP转换成UTF8
static std::string NormalizeToUtf8(const std::string& nameBytes)
{
    if (nameBytes.empty()) return {};

    // 如果能通过UTF8合法性检查 直接当作UTF8使用
    if (IsValidUtf8(nameBytes)) return nameBytes;

    // 否则按系统默认编码转成宽字符 再转成UTF8
    return WideToUtf8(MbToWide(CP_ACP, nameBytes));
}

// 给客户端发送一行UTF8文本
// 说明 客户端按行读取 依赖换行符作为一条消息的结束
// 所以这里保证消息结尾带 '\n'
void CServerAppDlg::SendUtf8Line(ClientInfo* client, const std::string& u8line)
{
    // 防御性判断 避免空指针
    if (!client || !client->socket) return;

    // 复制一份准备发送的内容
    std::string msg = u8line;

    // 如果末尾没有换行符 则补一个
    if (msg.empty() || msg.back() != '\n')
        msg.push_back('\n');

    // 发送到客户端
    // msg.data 返回底层字节指针 msg.size 是字节长度
    client->socket->Send(msg.data(), (int)msg.size());
}

// 报警处理函数
// 业务规则 顶椎压力大于70 或 腰椎压力小于15 就报警
// 服务器端做两件事
// 第一 在服务器界面日志中显示报警信息
// 第二 给客户端发送一条 ALARM 消息 让客户端弹窗提示
void CServerAppDlg::HandleAlarm(ClientInfo* client, double top, double lum)
{
    if (!client) return;

    // 佩戴判定
    // 两个压力都为0认为没有佩戴 这样不会把lum=0误判成低压报警
    const bool wearing = !(top == 0.0 && lum == 0.0);

    // 顶椎压力超过阈值
    const bool trigTop = (top > 70.0);

    // 腰椎压力低于阈值 并且佩戴中 才触发
    const bool trigLum = (lum < 15.0 && wearing);

    // 两个条件都不满足则不报警
    if (!trigTop && !trigLum) return;

    // 报警节流 3秒内最多一次
    // 目的是避免连续多帧异常时不断刷屏或频繁弹窗
    const ULONGLONG GAP_MS = 3000;
    ULONGLONG now = GetTickCount64();
    if (client->lastAlarmTick != 0 && now - client->lastAlarmTick < GAP_MS)
        return;
    client->lastAlarmTick = now;

    // 将 UTF8 姓名转为宽字符 方便 CString 显示中文
    CString wname(Utf8ToWide(client->patientName).c_str());

    // 生成一条服务器端日志信息
    // 包含姓名 数值 以及触发原因
    CString brief;
    brief.Format(_T("报警：%s  顶椎=%.2fN  腰椎=%.2fN  原因:%s%s"),
        wname, top, lum,
        trigTop ? _T("顶椎>70 ") : _T(""),
        trigLum ? _T("腰椎<15") : _T(""));

    // 写到界面的日志区域
    AppendLogToStatic(brief);

    // 发送给客户端的报警格式
    // ALARM,姓名,顶椎压力,腰椎压力,顶椎报警标志,腰椎报警标志
    // 标志用 1 或 0 表示是否触发
    char line[512];
    sprintf_s(line, "ALARM,%s,%.2f,%.2f,%d,%d",
        client->patientName.c_str(), top, lum,
        trigTop ? 1 : 0,
        trigLum ? 1 : 0);

    // 发送报警给客户端 客户端收到后会弹窗提示
    SendUtf8Line(client, line);
}

// 解析三路数据 v1,v2,v3
// line 形如 12.3,4.5,6.7
// out1 out2 out3 输出三个 double
// 返回值 true 表示解析成功 false 表示格式不对或转换失败
bool CServerAppDlg::ParseDataLineCSV3(const std::string& line, double& out1, double& out2, double& out3)
{
    std::stringstream ss(line);
    std::string token;

    try
    {
        // 读取第一列 并转换为 double
        if (!std::getline(ss, token, ',')) return false;
        out1 = std::stod(token);

        // 读取第二列 并转换为 double
        if (!std::getline(ss, token, ',')) return false;
        out2 = std::stod(token);

        // 读取第三列 并转换为 double
        if (!std::getline(ss, token, ',')) return false;
        out3 = std::stod(token);

        return true;
    }
    catch (...)
    {
        // stod 转换失败会抛异常 这里统一返回 false
        return false;
    }
}

// 处理客户端发来的一行数据
// 支持两种格式
// 新格式 name,v1,v2,v3 例如 张三,45.2,12.1,30.0
// 旧格式 v1,v2,v3 例如 45.2,12.1,30.0
void CServerAppDlg::ProcessOneLine(ClientInfo* client, const std::string& line)
{
    // 防御性判断 避免空指针
    if (!client) return;

    double v1 = 0, v2 = 0, v3 = 0;

    // 用 stringstream 先试图按四段读取
    std::stringstream ss(line);
    std::string a, b, c, d;

    // 能读到四段 认为是新格式
    if (std::getline(ss, a, ',') &&
        std::getline(ss, b, ',') &&
        std::getline(ss, c, ',') &&
        std::getline(ss, d, ','))
    {
        // a 是姓名 统一转成UTF8保存
        client->patientName = NormalizeToUtf8(a);

        // b c d 拼成三路数据 再解析成 double
        const std::string csv3 = b + "," + c + "," + d;
        if (!ParseDataLineCSV3(csv3, v1, v2, v3))
            return;
    }
    else
    {
        // 否则按旧格式解析
        if (!ParseDataLineCSV3(line, v1, v2, v3))
            return;
    }

    // 将解析出的数据压入三个通道缓存
    // data1 data2 data3 用于后续绘图或分析
    client->data1.push_back(v1);
    client->data2.push_back(v2);
    client->data3.push_back(v3);

    // 限制缓存长度 防止长期运行占用内存越来越大
    // 只保留最近 LIMIT 条数据
    const size_t LIMIT = 300;
    if (client->data1.size() > LIMIT)
    {
        // 计算需要删除的旧数据条数
        const size_t cut = client->data1.size() - LIMIT;

        // 三个数组必须同步删除 否则会错位
        client->data1.erase(client->data1.begin(), client->data1.begin() + cut);
        client->data2.erase(client->data2.begin(), client->data2.begin() + cut);
        client->data3.erase(client->data3.begin(), client->data3.begin() + cut);
    }

    // 报警判断 顶椎压力用 v1 腰椎压力用 v3
    HandleAlarm(client, v1, v3);

    // 如果开启保存功能 就把这一行写入文件
    if (m_bSaveData)
        SaveClientLine(client, v1, v2, v3);
}
