#pragma once
#include <afxstr.h>
#include <string>

// AI 评估模块：输入你已有的 FormatEvalResult 文本，返回 AI 总结
class AiEval
{
public:
    // evalText 为你 FormatEvalResult 的结果
    // outAiText 返回 AI 总结
    // outErr 返回失败原因
    static bool Run(const CString& evalText, CString& outAiText, CString& outErr);

private:
    static std::string WideToUtf8(const std::wstring& w);
    static std::wstring Utf8ToWide(const std::string& u8);
};
