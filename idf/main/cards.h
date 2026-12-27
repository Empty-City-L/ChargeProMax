// cards.h — V81：两张卡片面板各选一种内容，样式沿用原来那两张卡片
//
// 每张面板都只能选这三类之一（第 1 卡片和留言面板完全对等）：
//   0 天数卡片 · 纪念日    → 和原来第 1 张一模一样："在一起 / N / 天 / 距100天还有M天"
//   1 天数卡片 · 自定义日期 → 同一套版式，只是日期换成用户填的那天
//   2 留言卡片             → 和原来第 2 张一模一样：标题"留言" + 正文 + 右下角来源
// 没有副标题、没有文案字段。选 2 时还可以让面板在"留言 ↔ 纪念日天数"之间按间隔轮换。
//
// 天数一律按北京时间（UTC+8）的本地日算，和屏幕时钟同源：
//   日期已过/当天 → 从那天起第 N 天（起始日算第 1 天）
//   日期未到     → 距那天还有 N 天
// 时间没校准、或自定义日期为空 → 自动回退，不显示离谱数字。
#pragma once

#include <stdint.h>

namespace cards {

enum Type : uint8_t { kDaysAnn = 0, kDaysCustom = 1, kMessage = 2 };

constexpr int kTitleLen = 32;  // 顶部标题字节数（UTF-8，约 10 个汉字；26px 字库是全量 GB2312）

struct Panel {
  uint8_t type;      // 上面三选一
  int32_t date_days; // type=kDaysCustom 时的目标日（北京日序号）；<=0 = 没填
  char title[kTitleLen];  // 卡片顶部标题；空 = 按类型自动（天数→"在一起"，留言→"留言"）
};

struct Cfg {
  Panel c1;
  Panel mg;
  bool rotating;     // 该面板选"留言"时：留言 ↔ 纪念日天数 轮换
  uint16_t interval_s;
};

void begin();
uint32_t version();
Cfg cfg();
bool set_cfg(const Cfg& c);   // 校验 + 落 NVS + 更新运行态

// 天数版式的渲染内容：数字 + 副文案（进度条由界面按数字自己算）。
// 返回 false = 算不出来（时间未校准 / 日期为空），调用方回退。
bool days_text(const Panel& p, int64_t now_epoch_s, int32_t ann_date_days, char* num, size_t num_n,
               char* note, size_t note_n);
// 卡片顶部标题：用户填了就用用户的（两种版式都能填）。
// 留空时按类型自动：纪念日→「在一起」；自定义日期→按方向给「倒计时/正计时」；
// 留言→「留言」。**不拿日期当标题**（用户明确不要）。
void panel_title(const Panel& p, int64_t now_epoch_s, char* out, size_t n);
// 这一拍该显示留言还是天数（轮换时按间隔翻转）
bool want_message(const Panel& p, int64_t now_epoch_s);

// 默认"在一起多少天"（屏幕和网页预览共用，保证所见即所得）
bool format_days_from(int32_t target_date_days, int64_t now_epoch_s, char* num, size_t num_n,
                      char* note, size_t note_n);
const char* title_for(uint8_t type);

}  // namespace cards
