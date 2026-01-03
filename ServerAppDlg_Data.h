#pragma once

// 数据处理模块（类内片段）
// 对应实现：ServerAppDlg_Data.cpp

void ProcessOneLine(ClientInfo* client, const std::string& line);
bool ParseDataLineCSV3(const std::string& line, double& out1, double& out2, double& out3);

// 报警（服务端写日志 + 通知客户端）
void HandleAlarm(ClientInfo* client, double top, double lum);
void SendUtf8Line(ClientInfo* client, const std::string& u8line);
