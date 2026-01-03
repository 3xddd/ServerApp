#include "pch.h"
#include "framework.h"
#include "ServerApp.h"
#include "ServerAppDlg.h"
#include "ServerAppDlg_Chart.h"
#include "ChartCtrl_source/ChartLineSerie.h"
#include "ChartCtrl_source/ChartStandardAxis.h"

#pragma warning(disable:4996)

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

// 初始化图表
void CServerAppDlg::InitChart()
{
    // 创建标准坐标轴
    // BottomAxis 作为横轴 通常显示时间或采样点序号
    // LeftAxis 作为纵轴 通常显示传感器数值
    m_chart.CreateStandardAxis(CChartCtrl::BottomAxis);
    m_chart.CreateStandardAxis(CChartCtrl::LeftAxis);

    // 创建一条折线序列用于绘图
    // 参数含义由图表库决定 一般用于控制是否显示点标记 是否使用点连接等
    m_pLine = m_chart.CreateLineSerie(false, false);

    // 刷新图表控件 让创建结果显示出来
    m_chart.RefreshCtrl();
}

// 更新图表
// 功能 根据当前下拉框选择 只显示某一路数据
// client 为当前选中的客户端数据来源
void CServerAppDlg::UpdateChart(ClientInfo* client)
{
    // client 为空或折线对象未创建时不处理
    if (!client || !m_pLine) return;

    // 从下拉框读取当前选择的数据流
    // 0 表示顶椎压力
    // 1 表示弯曲角度
    // 2 表示腰椎压力
    if (m_pStreamCombo)
        m_currentStream = m_pStreamCombo->GetCurSel();

    // 根据选择决定使用哪一个数据数组作为绘图数据源
    // 默认选择 data1
    const std::vector<double>* src = &client->data1;
    if (m_currentStream == 1) src = &client->data2;
    else if (m_currentStream == 2) src = &client->data3;

    // 如果当前数据源为空
    // 为了避免图表控件某些情况下不显示或崩溃
    // 这里给一个只有一个点的占位数据
    if (src->empty())
    {
        double x = 0, y = 0;
        m_pLine->SetPoints(&x, &y, 1);
        m_chart.RefreshCtrl();
        return;
    }

    // 准备绘图用的横坐标和纵坐标数组
    // xs 放采样点序号
    // ys 放对应的数值
    std::vector<double> xs, ys;
    xs.reserve(src->size());
    ys.reserve(src->size());

    // 将数据源转换为图表需要的点数组格式
    // 横坐标用 i 表示第几个点
    // 纵坐标用 src[i] 表示该点数值
    for (size_t i = 0; i < src->size(); ++i)
    {
        xs.push_back((double)i);
        ys.push_back((*src)[i]);
    }

    // 关闭自动刷新
    // 这样可以避免 SetPoints 过程频繁重绘导致卡顿
    m_chart.EnableRefresh(false);

    // 一次性设置整条折线的所有点
    // SetPoints 需要传入 x数组指针 y数组指针 点数
    m_pLine->SetPoints(xs.data(), ys.data(), (unsigned)xs.size());

    // 恢复自动刷新
    m_chart.EnableRefresh(true);

    // 设置坐标轴为自动缩放
    // 让图表根据当前数据自动调整显示范围
    if (m_chart.GetBottomAxis()) m_chart.GetBottomAxis()->SetAutomatic(true);
    if (m_chart.GetLeftAxis())   m_chart.GetLeftAxis()->SetAutomatic(true);

    // 刷新图表控件 让新数据显示出来
    m_chart.RefreshCtrl();
}

// 清空图表
// 将曲线置为一个占位点 相当于清屏
void CServerAppDlg::ClearChart()
{
    // 折线对象不存在则不处理
    if (!m_pLine) return;

    // 放一个点作为占位 让图表显示为空
    double x = 0, y = 0;
    m_pLine->SetPoints(&x, &y, 1);

    // 刷新图表
    m_chart.RefreshCtrl();
}
