#include "pch.h"
#include "AiEval.h"

#include <cpr/cpr.h>
#include <nlohmann/json.hpp>
#include <windows.h>

#include <string>

using nlohmann::json;

static const char* kDeepSeekApiKey = "sk-d5d2a144f7d244c88f2f329d0ba0c0a6";
static const char* kDeepSeekModel = "deepseek-chat";

// 只限制总字数到 100
static const int kMaxTotalChars = 100;

static std::string NormalizeNewlineWin(const std::string& in)
{
    std::string out;
    out.reserve(in.size() + 16);

    for (size_t i = 0; i < in.size(); ++i)
    {
        char ch = in[i];
        if (ch == '\r')
        {
            if (i + 1 < in.size() && in[i + 1] == '\n') ++i;
            out += "\r\n";
        }
        else if (ch == '\n')
        {
            out += "\r\n";
        }
        else
        {
            out.push_back(ch);
        }
    }
    return out;
}

// 只去掉首尾空白，不动中间换行
static void TrimAsciiWhitespace(std::string& s)
{
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t'))
        s.pop_back();

    size_t st = 0;
    while (st < s.size() && (s[st] == ' ' || s[st] == '\t' || s[st] == '\r' || s[st] == '\n'))
        ++st;

    if (st > 0) s.erase(0, st);
}

bool AiEval::Run(const CString& evalText, CString& outAiText, CString& outErr)
{
    try
    {
        outAiText.Empty();
        outErr.Empty();

        if (!kDeepSeekApiKey || kDeepSeekApiKey[0] == '\0' ||
            std::string(kDeepSeekApiKey).find("xxxx") != std::string::npos)
        {
            outErr = _T("AiEval.cpp 里没有填写 DeepSeek API Key");
            return false;
        }

        // 评估文本：UTF-16 -> UTF-8
        std::string evalUtf8 = WideToUtf8(std::wstring((LPCWSTR)evalText));

        // ★关键：prompt 用宽字符写中文，再转 UTF-8，避免源码编码导致“服务端乱码”
        static const wchar_t* kSystemPromptW =
            LR"(你是康复建议助手。
请基于用户提供的佩戴/评估摘要，给出康复建议，表达自然一点即可。基于正常范围，如果有不正常现象请指出并建议改进措施。

硬性要求：
1) 总字数不超过100字（含标点）。
2) 必须分行输出：2~4行，每行一句/一小段；行之间用换行分隔，不要空行。
3) 不要Markdown，不要代码块，不要JSON，不要英文。
4)能够进行疗效评估。每周压力有效率=（压力在目标区间时长/总佩戴时长）×100%其中合理目标区间为：顶椎30-50N，腰椎20-40N。
5)正常顶锥压力：30-60N；动态波动±5N
6)正常腰椎压力范围：20-45N
7)正常弯曲角度：0-30°)";

        std::string systemPromptUtf8 = WideToUtf8(std::wstring(kSystemPromptW));

        json req;
        req["model"] = kDeepSeekModel;
        req["stream"] = false;
        req["temperature"] = 0.8; // 更自由一点（原来 0.2 太“刻板”）

        req["messages"] = json::array({
            { {"role","system"}, {"content", systemPromptUtf8} },
            { {"role","user"},
              {"content", std::string("佩戴/评估摘要：\n") + evalUtf8 + "\n请按要求输出建议。"} }
            });

        std::string body = req.dump(-1, ' ', false, json::error_handler_t::replace);

        cpr::Response r = cpr::Post(
            cpr::Url{ "https://api.deepseek.com/chat/completions" },
            cpr::Header{
                {"Content-Type","application/json; charset=utf-8"},
                {"Authorization", std::string("Bearer ") + kDeepSeekApiKey},
                {"Accept-Encoding","identity"}
            },
            cpr::Body{ body },
            cpr::ConnectTimeout{ 10000 },
            cpr::Timeout{ 60000 }
        );

        if (r.error.code != cpr::ErrorCode::OK)
        {
            CString e;
            e.Format(_T("HTTP 请求失败：网络错误\r\ncpr错误码：%d\r\n错误信息：%S"),
                (int)r.error.code,
                r.error.message.c_str());
            outErr = e;
            return false;
        }

        if (r.status_code < 200 || r.status_code >= 300)
        {
            CString e;
            e.Format(_T("HTTP 状态码异常：%d"), (int)r.status_code);
            outErr = e;

            std::string snippet = r.text;
            if (snippet.size() > 800) snippet = snippet.substr(0, 800);
            snippet = NormalizeNewlineWin(snippet);

            std::wstring snW = Utf8ToWide(snippet);
            outErr += _T("\r\n返回体(前800字节)：\r\n");
            outErr += CString(snW.c_str());
            return false;
        }

        json resp = json::parse(r.text, nullptr, false);
        if (resp.is_discarded() || !resp.is_object())
        {
            outErr = _T("返回不是合法JSON");
            return false;
        }

        auto itE = resp.find("error");
        if (itE != resp.end())
        {
            std::string s = itE->dump(-1, ' ', false, json::error_handler_t::replace);
            std::wstring w = Utf8ToWide(NormalizeNewlineWin(s));
            outErr = _T("接口返回 error：\r\n");
            outErr += CString(w.c_str());
            return false;
        }

        auto itChoices = resp.find("choices");
        if (itChoices == resp.end() || !itChoices->is_array() || itChoices->empty())
        {
            outErr = _T("返回缺少 choices 数组");
            return false;
        }

        const json& c0 = (*itChoices)[0];
        auto itMsg = c0.find("message");
        if (itMsg == c0.end() || !itMsg->is_object())
        {
            outErr = _T("返回缺少 message 对象");
            return false;
        }

        auto itContent = itMsg->find("content");
        if (itContent == itMsg->end())
        {
            outErr = _T("返回缺少 content");
            return false;
        }

        const std::string* pContent = itContent->get_ptr<const std::string*>();
        if (!pContent || pContent->empty())
        {
            outErr = _T("AI 返回内容为空或类型不正确");
            return false;
        }

        // content 是 UTF-8（含中文），并保证换行是 \r\n
        std::string content = NormalizeNewlineWin(*pContent);
        TrimAsciiWhitespace(content);

        // UTF-8 -> UTF-16，避免中文乱码
        std::wstring w = Utf8ToWide(content);
        CString out(w.c_str());

        // ★只做总字数限制：<=100（按宽字符计）
        if (out.GetLength() > kMaxTotalChars)
        {
            out = out.Left(kMaxTotalChars);
            // 截断后补一个换行，避免 UI 挤成一行
            if (out.GetLength() >= 2)
            {
                int n = out.GetLength();
                if (!(out.GetAt(n - 2) == '\r' && out.GetAt(n - 1) == '\n'))
                    out += _T("\r\n");
            }
            else
            {
                out += _T("\r\n");
            }
        }

        outAiText = out;
        return true;
    }
    catch (const std::exception& e)
    {
        CString t;
        t.Format(_T("AiEval::Run 捕获异常：%S"), e.what());
        outErr = t;
        return false;
    }
    catch (...)
    {
        outErr = _T("AiEval::Run 捕获未知异常");
        return false;
    }
}

std::string AiEval::WideToUtf8(const std::wstring& w)
{
    if (w.empty()) return "";
    int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (len <= 0) return "";
    std::string out(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, &out[0], len, nullptr, nullptr);
    out.pop_back();
    return out;
}

std::wstring AiEval::Utf8ToWide(const std::string& u8)
{
    if (u8.empty()) return L"";
    int wlen = MultiByteToWideChar(CP_UTF8, 0, u8.data(), (int)u8.size(), nullptr, 0);
    if (wlen <= 0) return L"";
    std::wstring w(wlen, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, u8.data(), (int)u8.size(), &w[0], wlen);
    return w;
}
