#pragma once
// 画图模块（类内片段）
// 对应实现：ServerAppDlg_Chart.cpp

CChartCtrl m_chart;
CChartLineSerie* m_pLine = nullptr;

void InitChart();
void UpdateChart(ClientInfo* client);
void ClearChart();
