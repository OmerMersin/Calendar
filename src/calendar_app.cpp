#include "calendar_app.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "date_time.h"

#include <imgui.h>

namespace {

constexpr float kHeaderHeight = 28.0f;
constexpr float kAllDayHeight = 24.0f;
constexpr float kHourHeight = 52.0f;
constexpr float kTimeColWidth = 52.0f;
constexpr int kSnapMinutes = 15;

const char* kWeekdayNames[] = {"Sun", "Mon", "Tue", "Wed",
                               "Thu", "Fri", "Sat"};
const char* kMonthNames[] = {"January",   "February", "March",
                             "April",     "May",      "June",
                             "July",      "August",   "September",
                             "October",   "November", "December"};

struct Rect {
  ImVec2 min;
  ImVec2 max;
};

bool rect_contains(const Rect& rect, const ImVec2& point) {
  return point.x >= rect.min.x && point.x <= rect.max.x &&
         point.y >= rect.min.y && point.y <= rect.max.y;
}

int snap_minutes(int minutes) {
  if (minutes < 0) {
    minutes = 0;
  }
  if (minutes > kMinutesPerDay) {
    minutes = kMinutesPerDay;
  }
  return (minutes / kSnapMinutes) * kSnapMinutes;
}

bool any_weekday(const std::array<bool, 7>& days) {
  for (bool value : days) {
    if (value) {
      return true;
    }
  }
  return false;
}

struct Occurrence {
  const Event* event = nullptr;
  int day = 0;
  int start_minute = 0;
  int end_minute = 0;
  bool all_day = false;
};

int event_duration_minutes(const Event& event) {
  if (event.all_day) {
    int days = std::max(1, event.end_day - event.start_day + 1);
    return days * kMinutesPerDay;
  }
  int duration = (event.end_day - event.start_day) * kMinutesPerDay +
                 (event.end_minute - event.start_minute);
  if (duration <= 0) {
    duration = 60;
  }
  return duration;
}

void add_occurrence_segments(const Event& event, int start_day,
                             int start_minute, int duration_minutes,
                             int range_start, int range_end,
                             std::vector<Occurrence>& out) {
  int remaining = duration_minutes;
  int day = start_day;
  int minute = start_minute;
  while (remaining > 0) {
    int slice = std::min(kMinutesPerDay - minute, remaining);
    if (day >= range_start && day <= range_end) {
      Occurrence occ;
      occ.event = &event;
      occ.day = day;
      occ.start_minute = minute;
      occ.end_minute = minute + slice;
      occ.all_day = event.all_day;
      out.push_back(occ);
    }
    remaining -= slice;
    day += 1;
    minute = 0;
  }
}

void collect_occurrences(const Event& event, int range_start, int range_end,
                         std::vector<Occurrence>& out) {
  int duration = event_duration_minutes(event);

  auto add_start = [&](int start_day) {
    int end_day = start_day +
                  (event.start_minute + duration - 1) / kMinutesPerDay;
    if (end_day < range_start || start_day > range_end) {
      return;
    }
    add_occurrence_segments(event, start_day,
                            event.all_day ? 0 : event.start_minute,
                            duration, range_start, range_end, out);
  };

  const Recurrence& rec = event.recurrence;
  if (rec.freq == RecurrenceFreq::None) {
    add_start(event.start_day);
    return;
  }

  int produced = 0;
  if (rec.freq == RecurrenceFreq::Daily) {
    for (int day = event.start_day; day <= range_end; day += rec.interval) {
      if (rec.until_day > 0 && day > rec.until_day) {
        break;
      }
      if (rec.count > 0 && produced >= rec.count) {
        break;
      }
      add_start(day);
      produced++;
    }
    return;
  }

  if (rec.freq == RecurrenceFreq::Weekly) {
    std::array<bool, 7> weekdays = rec.by_weekday;
    if (!any_weekday(weekdays)) {
      weekdays[day_of_week(event.start_day)] = true;
    }
    int start_dow = day_of_week(event.start_day);
    int week_start = event.start_day - start_dow;
    for (int week = 0;; ++week) {
      int base = week_start + week * rec.interval * 7;
      if (base > range_end && (rec.until_day == 0 || base > rec.until_day)) {
        break;
      }
      for (int dow = 0; dow < 7; ++dow) {
        if (!weekdays[dow]) {
          continue;
        }
        int day = base + dow;
        if (day < event.start_day) {
          continue;
        }
        if (rec.until_day > 0 && day > rec.until_day) {
          return;
        }
        if (rec.count > 0 && produced >= rec.count) {
          return;
        }
        add_start(day);
        produced++;
      }
    }
    return;
  }

  if (rec.freq == RecurrenceFreq::Monthly) {
    Date start = civil_from_days(event.start_day);
    int produced_local = 0;
    for (int offset = 0;; ++offset) {
      int month_index = (start.month - 1) + offset * rec.interval;
      int year = start.year + month_index / 12;
      int month = (month_index % 12) + 1;
      if (start.day > days_in_month(year, month)) {
        continue;
      }
      int day = days_from_civil(year, month, start.day);
      if (day > range_end && (rec.until_day == 0 || day > rec.until_day)) {
        break;
      }
      if (day < event.start_day) {
        continue;
      }
      if (rec.until_day > 0 && day > rec.until_day) {
        break;
      }
      if (rec.count > 0 && produced_local >= rec.count) {
        break;
      }
      add_start(day);
      produced_local++;
    }
    return;
  }

  if (rec.freq == RecurrenceFreq::Yearly) {
    Date start = civil_from_days(event.start_day);
    int produced_local = 0;
    for (int offset = 0;; ++offset) {
      int year = start.year + offset * rec.interval;
      if (start.day > days_in_month(year, start.month)) {
        continue;
      }
      int day = days_from_civil(year, start.month, start.day);
      if (day > range_end && (rec.until_day == 0 || day > rec.until_day)) {
        break;
      }
      if (day < event.start_day) {
        continue;
      }
      if (rec.until_day > 0 && day > rec.until_day) {
        break;
      }
      if (rec.count > 0 && produced_local >= rec.count) {
        break;
      }
      add_start(day);
      produced_local++;
    }
  }
}

ImU32 event_color(int id) {
  static const ImU32 palette[] = {
      IM_COL32(70, 120, 220, 180), IM_COL32(220, 120, 70, 180),
      IM_COL32(120, 190, 90, 180), IM_COL32(170, 90, 200, 180),
      IM_COL32(200, 170, 80, 180)};
  return palette[id % (sizeof(palette) / sizeof(palette[0]))];
}

}  // namespace

CalendarApp::CalendarApp(Storage& storage) : storage_(storage) {
  current_day_ = today_local_days();
  reload_events();
}

void CalendarApp::reload_events() {
  events_ = storage_.load_events();
}

Event* CalendarApp::find_event(int id) {
  for (auto& event : events_) {
    if (event.id == id) {
      return &event;
    }
  }
  return nullptr;
}

void CalendarApp::open_editor(const Event& event, bool is_new) {
  editor_.draft = event;
  editor_.open = true;
  editor_.just_opened = true;
  editor_.delete_requested = false;

  std::snprintf(editor_.title.data(), editor_.title.size(), "%s",
                event.title.c_str());
  std::snprintf(editor_.location.data(), editor_.location.size(), "%s",
                event.location.c_str());
  std::snprintf(editor_.notes.data(), editor_.notes.size(), "%s",
                event.notes.c_str());
  std::string start_date = format_date(event.start_day);
  std::string end_date = format_date(event.end_day);
  std::string start_time = format_time(event.start_minute);
  std::string end_time = format_time(event.end_minute);
  std::snprintf(editor_.start_date.data(), editor_.start_date.size(), "%s",
                start_date.c_str());
  std::snprintf(editor_.end_date.data(), editor_.end_date.size(), "%s",
                end_date.c_str());
  std::snprintf(editor_.start_time.data(), editor_.start_time.size(), "%s",
                start_time.c_str());
  std::snprintf(editor_.end_time.data(), editor_.end_time.size(), "%s",
                end_time.c_str());
  std::string until_date = event.recurrence.until_day > 0
                               ? format_date(event.recurrence.until_day)
                               : "";
  std::snprintf(editor_.until_date.data(), editor_.until_date.size(), "%s",
                until_date.c_str());
  editor_.use_until = event.recurrence.until_day > 0;
  editor_.use_count = event.recurrence.count > 0;
  editor_.count = event.recurrence.count;
  editor_.reminder_input = 10;

  if (is_new) {
    editor_.draft.title = "New Event";
    std::snprintf(editor_.title.data(), editor_.title.size(), "%s",
                  editor_.draft.title.c_str());
  }
}

void CalendarApp::open_new_event(int start_day, int start_minute, int end_day,
                                 int end_minute, bool all_day) {
  Event event;
  event.id = 0;
  event.title = "New Event";
  event.start_day = start_day;
  event.end_day = end_day;
  event.start_minute = start_minute;
  event.end_minute = end_minute;
  event.all_day = all_day;
  open_editor(event, true);
}

void CalendarApp::draw_ui() {
  draw_top_bar();
  ImGui::Separator();
  if (view_mode_ == ViewMode::Month) {
    draw_month_view();
  } else {
    draw_day_week_view();
  }
  draw_event_editor();
}

void CalendarApp::draw_top_bar() {
  Date date = civil_from_days(current_day_);
  ImGui::Text("%s %d", kMonthNames[date.month - 1], date.year);
  ImGui::SameLine();
  if (ImGui::SmallButton("<")) {
    if (view_mode_ == ViewMode::Month) {
      int prev_month = date.month - 1;
      int year = date.year;
      if (prev_month < 1) {
        prev_month = 12;
        year -= 1;
      }
      current_day_ = days_from_civil(year, prev_month, 1);
    } else if (view_mode_ == ViewMode::Week) {
      current_day_ -= 7;
    } else {
      current_day_ -= 1;
    }
  }
  ImGui::SameLine();
  if (ImGui::SmallButton("Today")) {
    current_day_ = today_local_days();
  }
  ImGui::SameLine();
  if (ImGui::SmallButton(">")) {
    if (view_mode_ == ViewMode::Month) {
      int next_month = date.month + 1;
      int year = date.year;
      if (next_month > 12) {
        next_month = 1;
        year += 1;
      }
      current_day_ = days_from_civil(year, next_month, 1);
    } else if (view_mode_ == ViewMode::Week) {
      current_day_ += 7;
    } else {
      current_day_ += 1;
    }
  }
  ImGui::SameLine();
  if (ImGui::Button("Day")) {
    view_mode_ = ViewMode::Day;
  }
  ImGui::SameLine();
  if (ImGui::Button("Week")) {
    view_mode_ = ViewMode::Week;
  }
  ImGui::SameLine();
  if (ImGui::Button("Month")) {
    view_mode_ = ViewMode::Month;
  }
  ImGui::SameLine();
  if (ImGui::Button("New Event")) {
    int day = current_day_;
    open_new_event(day, 9 * 60, day, 10 * 60, false);
  }
}

void CalendarApp::draw_day_week_view() {
  bool is_week = view_mode_ == ViewMode::Week;
  int range_start = current_day_;
  int range_days = is_week ? 7 : 1;
  if (is_week) {
    range_start -= day_of_week(current_day_);
  }
  int range_end = range_start + range_days - 1;

  std::vector<Occurrence> occurrences;
  occurrences.reserve(events_.size() * 2);
  for (const auto& event : events_) {
    collect_occurrences(event, range_start, range_end, occurrences);
  }

  if (is_week) {
    std::vector<Occurrence> all_day_occurrences;
    std::vector<Occurrence> timed_occurrences;
    for (const auto& occ : occurrences) {
      if (occ.all_day) {
        all_day_occurrences.push_back(occ);
      } else {
        timed_occurrences.push_back(occ);
      }
    }

    ImVec2 avail = ImGui::GetContentRegionAvail();
    float total_width = avail.x;
    float day_width = (total_width - kTimeColWidth) / range_days;

    float header_height = kHeaderHeight + kAllDayHeight;
    ImGui::BeginChild("WeekHeader", ImVec2(0, header_height), false,
                      ImGuiWindowFlags_NoScrollbar);
    ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("WeekHeaderCanvas",
                           ImVec2(total_width, header_height));
    ImDrawList* draw_list = ImGui::GetWindowDrawList();

    ImU32 grid_color = IM_COL32(80, 80, 80, 80);
    ImU32 header_bg = IM_COL32(30, 30, 35, 220);
    ImU32 all_day_bg = IM_COL32(28, 28, 32, 220);

    draw_list->AddRectFilled(origin,
                             ImVec2(origin.x + total_width,
                                    origin.y + kHeaderHeight),
                             header_bg);
    draw_list->AddRectFilled(
        ImVec2(origin.x, origin.y + kHeaderHeight),
        ImVec2(origin.x + total_width, origin.y + header_height), all_day_bg);

    for (int i = 0; i <= range_days; ++i) {
      float x = origin.x + kTimeColWidth + day_width * i;
      draw_list->AddLine(ImVec2(x, origin.y),
                         ImVec2(x, origin.y + header_height), grid_color);
    }
    draw_list->AddLine(ImVec2(origin.x, origin.y + kHeaderHeight),
                       ImVec2(origin.x + total_width,
                              origin.y + kHeaderHeight),
                       grid_color);

    for (int day = 0; day < range_days; ++day) {
      int day_index = range_start + day;
      Date date = civil_from_days(day_index);
      float x = origin.x + kTimeColWidth + day * day_width;
      draw_list->AddText(ImVec2(x + 6, origin.y + 4),
                         IM_COL32(220, 220, 220, 220),
                         kWeekdayNames[day_of_week(day_index)]);
      char day_label[16];
      std::snprintf(day_label, sizeof(day_label), "%d/%d", date.month,
                    date.day);
      draw_list->AddText(ImVec2(x + 6, origin.y + 16),
                         IM_COL32(170, 170, 170, 200), day_label);
    }

    struct HeaderEventRect {
      int event_id = 0;
      Rect rect;
    };
    std::vector<HeaderEventRect> event_rects;
    std::array<int, 7> all_day_slots{};
    int max_slots = 2;

    for (const auto& occ : all_day_occurrences) {
      int day_col = occ.day - range_start;
      if (day_col < 0 || day_col >= range_days) {
        continue;
      }
      int slot = all_day_slots[day_col]++;
      if (slot >= max_slots) {
        continue;
      }
      float slot_height = 11.0f;
      float x = origin.x + kTimeColWidth + day_col * day_width;
      float width = day_width - 6.0f;
      float y = origin.y + kHeaderHeight + 2.0f + slot * slot_height;
      float height = std::min(kAllDayHeight - 4.0f, slot_height - 1.0f);
      Rect rect{ImVec2(x + 2.0f, y + 1.0f),
                ImVec2(x + width, y + height - 1.0f)};
      ImU32 fill = event_color(occ.event->id);
      draw_list->AddRectFilled(rect.min, rect.max, fill, 3.0f);
      draw_list->AddRect(rect.min, rect.max, IM_COL32(20, 20, 20, 200), 3.0f);
      draw_list->AddText(ImVec2(rect.min.x + 4, rect.min.y),
                         IM_COL32(10, 10, 10, 220),
                         occ.event->title.c_str());
      event_rects.push_back({occ.event->id, rect});
    }

    ImVec2 mouse = ImGui::GetMousePos();
    bool header_hovered = ImGui::IsItemHovered();

    int hovered_event_id = 0;
    if (header_hovered) {
      for (const auto& rect : event_rects) {
        if (rect_contains(rect.rect, mouse)) {
          hovered_event_id = rect.event_id;
          break;
        }
      }
    }

    if (!resize_.active && hovered_event_id != 0 &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
      Event* event = find_event(hovered_event_id);
      if (event) {
        open_editor(*event, false);
      }
    }

    if (!resize_.active && !drag_create_.active && header_hovered &&
        hovered_event_id == 0 &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
      float local_x = mouse.x - origin.x - kTimeColWidth;
      float local_y = mouse.y - origin.y;
      if (local_x >= 0 && local_x <= day_width * range_days &&
          local_y >= kHeaderHeight && local_y < header_height) {
        int day_index = static_cast<int>(local_x / day_width);
        int day = range_start + day_index;
        drag_create_.active = true;
        drag_create_.all_day = true;
        drag_create_.start_day = day;
        drag_create_.current_day = day;
        drag_create_.start_minute = 0;
        drag_create_.current_minute = kMinutesPerDay;
      }
    }

    if (drag_create_.active && drag_create_.all_day && header_hovered &&
        ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
      float local_x = mouse.x - origin.x - kTimeColWidth;
      if (local_x >= 0 && local_x <= day_width * range_days) {
        int day_index = static_cast<int>(local_x / day_width);
        drag_create_.current_day = range_start + day_index;
      }
    }

    if (drag_create_.active && drag_create_.all_day &&
        ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
      int start_day = drag_create_.start_day;
      int end_day = drag_create_.current_day;
      if (end_day < start_day) {
        std::swap(start_day, end_day);
      }
      open_new_event(start_day, 0, end_day, kMinutesPerDay, true);
      drag_create_ = {};
    }

    if (drag_create_.active && drag_create_.all_day) {
      int start_day = drag_create_.start_day;
      int end_day = drag_create_.current_day;
      if (end_day < start_day) {
        std::swap(start_day, end_day);
      }
      int start_col = start_day - range_start;
      int end_col = end_day - range_start;
      float x = origin.x + kTimeColWidth + start_col * day_width;
      float w = (end_col - start_col + 1) * day_width;
      Rect rect{ImVec2(x + 2, origin.y + kHeaderHeight + 2),
                ImVec2(x + w - 4,
                       origin.y + kHeaderHeight + kAllDayHeight - 2)};
      draw_list->AddRectFilled(rect.min, rect.max,
                               IM_COL32(120, 120, 160, 120), 4.0f);
    }

    ImGui::EndChild();

    float total_height = kHourHeight * 24;
    ImGui::BeginChild("WeekScroll", ImVec2(0, 0), true);
    ImVec2 scroll_origin = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("WeekScrollCanvas",
                           ImVec2(total_width, total_height));
    ImDrawList* scroll_draw = ImGui::GetWindowDrawList();

    for (int i = 0; i <= range_days; ++i) {
      float x = scroll_origin.x + kTimeColWidth + day_width * i;
      scroll_draw->AddLine(ImVec2(x, scroll_origin.y),
                           ImVec2(x, scroll_origin.y + total_height),
                           grid_color);
    }

    for (int hour = 0; hour <= 24; ++hour) {
      float y = scroll_origin.y + hour * kHourHeight;
      scroll_draw->AddLine(ImVec2(scroll_origin.x, y),
                           ImVec2(scroll_origin.x + total_width, y),
                           grid_color);
      if (hour < 24) {
        char label[8];
        std::snprintf(label, sizeof(label), "%02d:00", hour);
        scroll_draw->AddText(ImVec2(scroll_origin.x + 4, y + 2),
                             IM_COL32(180, 180, 180, 200), label);
      }
    }

    struct EventRect {
      int event_id = 0;
      Rect rect;
      int day = 0;
      int start_minute = 0;
      int end_minute = 0;
    };
    std::vector<EventRect> event_rects_scroll;

    for (const auto& occ : timed_occurrences) {
      int day_col = occ.day - range_start;
      if (day_col < 0 || day_col >= range_days) {
        continue;
      }
      float x = scroll_origin.x + kTimeColWidth + day_col * day_width;
      float width = day_width - 6.0f;
      float y = scroll_origin.y +
                (occ.start_minute / 60.0f) * kHourHeight;
      float height =
          ((occ.end_minute - occ.start_minute) / 60.0f) * kHourHeight;
      height = std::max(height, 12.0f);

      Rect rect{ImVec2(x + 2.0f, y + 1.0f),
                ImVec2(x + width, y + height - 1.0f)};
      ImU32 fill = event_color(occ.event->id);
      scroll_draw->AddRectFilled(rect.min, rect.max, fill, 4.0f);
      scroll_draw->AddRect(rect.min, rect.max, IM_COL32(20, 20, 20, 200),
                           4.0f);
      scroll_draw->AddText(ImVec2(rect.min.x + 4, rect.min.y + 2),
                           IM_COL32(10, 10, 10, 220),
                           occ.event->title.c_str());

      event_rects_scroll.push_back(
          {occ.event->id, rect, occ.day, occ.start_minute, occ.end_minute});
    }

    ImVec2 scroll_mouse = ImGui::GetMousePos();
    bool scroll_hovered = ImGui::IsItemHovered();

    int hovered_event_id_scroll = 0;
    EventRect hovered_rect{};
    if (scroll_hovered) {
      for (const auto& rect : event_rects_scroll) {
        if (rect_contains(rect.rect, scroll_mouse)) {
          hovered_event_id_scroll = rect.event_id;
          hovered_rect = rect;
          break;
        }
      }
    }

    if (!resize_.active && hovered_event_id_scroll != 0 &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
      float edge_threshold = 6.0f;
      if (std::fabs(scroll_mouse.y - hovered_rect.rect.min.y) <
          edge_threshold) {
        resize_.active = true;
        resize_.event_id = hovered_rect.event_id;
        resize_.resize_start = true;
        resize_.start_day = hovered_rect.day;
        resize_.start_minute = hovered_rect.start_minute;
        resize_.end_day = hovered_rect.day;
        resize_.end_minute = hovered_rect.end_minute;
      } else if (std::fabs(scroll_mouse.y - hovered_rect.rect.max.y) <
                 edge_threshold) {
        resize_.active = true;
        resize_.event_id = hovered_rect.event_id;
        resize_.resize_start = false;
        resize_.start_day = hovered_rect.day;
        resize_.start_minute = hovered_rect.start_minute;
        resize_.end_day = hovered_rect.day;
        resize_.end_minute = hovered_rect.end_minute;
      } else {
        Event* event = find_event(hovered_event_id_scroll);
        if (event) {
          open_editor(*event, false);
        }
      }
    }

    if (!resize_.active && !drag_create_.active && scroll_hovered &&
        hovered_event_id_scroll == 0 &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
      float local_x = scroll_mouse.x - scroll_origin.x - kTimeColWidth;
      float local_y = scroll_mouse.y - scroll_origin.y;
      if (local_x >= 0 && local_x <= day_width * range_days &&
          local_y >= 0 && local_y <= total_height) {
        int day_index = static_cast<int>(local_x / day_width);
        int day = range_start + day_index;
        int minute = snap_minutes(
            static_cast<int>((local_y / kHourHeight) * 60.0f));
        drag_create_.active = true;
        drag_create_.all_day = false;
        drag_create_.start_day = day;
        drag_create_.current_day = day;
        drag_create_.start_minute = minute;
        drag_create_.current_minute = minute;
      }
    }

    if (drag_create_.active && !drag_create_.all_day && scroll_hovered &&
        ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
      float local_x = scroll_mouse.x - scroll_origin.x - kTimeColWidth;
      float local_y = scroll_mouse.y - scroll_origin.y;
      if (local_x >= 0 && local_x <= day_width * range_days) {
        int day_index = static_cast<int>(local_x / day_width);
        drag_create_.current_day = range_start + day_index;
        int minute = snap_minutes(
            static_cast<int>((local_y / kHourHeight) * 60.0f));
        drag_create_.current_minute = minute;
      }
    }

    if (drag_create_.active && !drag_create_.all_day &&
        ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
      int start_day = drag_create_.start_day;
      int end_day = drag_create_.current_day;
      int start_minute = drag_create_.start_minute;
      int end_minute = drag_create_.current_minute;
      if (end_day < start_day) {
        std::swap(start_day, end_day);
      }
      if (end_minute < start_minute) {
        std::swap(start_minute, end_minute);
      }
      if (start_day != end_day) {
        end_day = start_day;
      }
      if (end_minute == start_minute) {
        end_minute = std::min(start_minute + 60, kMinutesPerDay);
      }
      open_new_event(start_day, start_minute, end_day, end_minute, false);
      drag_create_ = {};
    }

    if (resize_.active && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
      float local_x = scroll_mouse.x - scroll_origin.x - kTimeColWidth;
      float local_y = scroll_mouse.y - scroll_origin.y;
      if (local_x >= 0 && local_x <= day_width * range_days) {
        int day_index = static_cast<int>(local_x / day_width);
        int day = range_start + day_index;
        int minute = snap_minutes(
            static_cast<int>((local_y / kHourHeight) * 60.0f));
        if (resize_.resize_start) {
          resize_.start_day = day;
          resize_.start_minute = minute;
        } else {
          resize_.end_day = day;
          resize_.end_minute = minute;
        }
      }
    }

    if (resize_.active && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
      Event* event = find_event(resize_.event_id);
      if (event) {
        int start_day = resize_.start_day;
        int end_day = resize_.end_day;
        int start_minute = resize_.start_minute;
        int end_minute = resize_.end_minute;
        if (end_day < start_day) {
          std::swap(end_day, start_day);
        }
        if (end_day != start_day) {
          end_day = start_day;
        }
        if (start_minute > end_minute) {
          std::swap(start_minute, end_minute);
        }
        if (end_minute == start_minute) {
          end_minute = std::min(start_minute + 30, kMinutesPerDay);
        }
        event->start_day = start_day;
        event->end_day = end_day;
        event->start_minute = start_minute;
        event->end_minute = end_minute;
        storage_.save_event(*event);
        reload_events();
      }
      resize_ = {};
    }

    if (drag_create_.active && !drag_create_.all_day) {
      int start_day = drag_create_.start_day;
      int end_day = drag_create_.current_day;
      int start_minute = drag_create_.start_minute;
      int end_minute = drag_create_.current_minute;
      if (end_day < start_day) {
        std::swap(start_day, end_day);
      }
      if (end_minute < start_minute) {
        std::swap(start_minute, end_minute);
      }
      int col = start_day - range_start;
      float x = scroll_origin.x + kTimeColWidth + col * day_width;
      float y = scroll_origin.y +
                (start_minute / 60.0f) * kHourHeight;
      float h = ((end_minute - start_minute) / 60.0f) * kHourHeight;
      Rect rect{ImVec2(x + 2, y + 2),
                ImVec2(x + day_width - 4, y + h)};
      scroll_draw->AddRectFilled(rect.min, rect.max,
                                 IM_COL32(120, 120, 160, 120), 4.0f);
    }

    ImGui::EndChild();
    return;
  }

  ImVec2 avail = ImGui::GetContentRegionAvail();
  float day_width = (avail.x - kTimeColWidth) / range_days;
  float total_height = kHeaderHeight + kAllDayHeight + kHourHeight * 24;

  ImGui::BeginChild("DayWeekScroll", ImVec2(0, 0), true);
  ImVec2 origin = ImGui::GetCursorScreenPos();
  ImGui::InvisibleButton("DayWeekCanvas", ImVec2(avail.x, total_height));
  ImDrawList* draw_list = ImGui::GetWindowDrawList();

  ImU32 grid_color = IM_COL32(80, 80, 80, 80);
  ImU32 header_bg = IM_COL32(30, 30, 35, 220);
  ImU32 all_day_bg = IM_COL32(28, 28, 32, 220);

  draw_list->AddRectFilled(origin, ImVec2(origin.x + avail.x,
                                          origin.y + kHeaderHeight),
                           header_bg);
  draw_list->AddRectFilled(
      ImVec2(origin.x, origin.y + kHeaderHeight),
      ImVec2(origin.x + avail.x, origin.y + kHeaderHeight + kAllDayHeight),
      all_day_bg);

  for (int i = 0; i <= range_days; ++i) {
    float x = origin.x + kTimeColWidth + day_width * i;
    draw_list->AddLine(ImVec2(x, origin.y),
                       ImVec2(x, origin.y + total_height), grid_color);
  }
  draw_list->AddLine(ImVec2(origin.x, origin.y + kHeaderHeight),
                     ImVec2(origin.x + avail.x, origin.y + kHeaderHeight),
                     grid_color);
  draw_list->AddLine(ImVec2(origin.x, origin.y + kHeaderHeight + kAllDayHeight),
                     ImVec2(origin.x + avail.x,
                            origin.y + kHeaderHeight + kAllDayHeight),
                     grid_color);

  for (int hour = 0; hour <= 24; ++hour) {
    float y = origin.y + kHeaderHeight + kAllDayHeight + hour * kHourHeight;
    draw_list->AddLine(ImVec2(origin.x, y),
                       ImVec2(origin.x + avail.x, y), grid_color);
    if (hour < 24) {
      char label[8];
      std::snprintf(label, sizeof(label), "%02d:00", hour);
      draw_list->AddText(ImVec2(origin.x + 4, y + 2),
                         IM_COL32(180, 180, 180, 200), label);
    }
  }

  for (int day = 0; day < range_days; ++day) {
    int day_index = range_start + day;
    Date date = civil_from_days(day_index);
    float x = origin.x + kTimeColWidth + day * day_width;
    draw_list->AddText(ImVec2(x + 6, origin.y + 4),
                       IM_COL32(220, 220, 220, 220),
                       kWeekdayNames[day_of_week(day_index)]);
    char day_label[16];
    std::snprintf(day_label, sizeof(day_label), "%d/%d", date.month, date.day);
    draw_list->AddText(ImVec2(x + 6, origin.y + 16),
                       IM_COL32(170, 170, 170, 200), day_label);
  }

  struct EventRect {
    int event_id = 0;
    Rect rect;
    bool all_day = false;
    int day = 0;
    int start_minute = 0;
    int end_minute = 0;
  };
  std::vector<EventRect> event_rects;

  for (const auto& occ : occurrences) {
    int day_col = occ.day - range_start;
    if (day_col < 0 || day_col >= range_days) {
      continue;
    }
    float x = origin.x + kTimeColWidth + day_col * day_width;
    float width = day_width - 6.0f;
    float y;
    float height;
    if (occ.all_day) {
      y = origin.y + kHeaderHeight + 2.0f;
      height = kAllDayHeight - 4.0f;
    } else {
      y = origin.y + kHeaderHeight + kAllDayHeight +
          (occ.start_minute / 60.0f) * kHourHeight;
      height = ((occ.end_minute - occ.start_minute) / 60.0f) * kHourHeight;
      height = std::max(height, 12.0f);
    }

    Rect rect{ImVec2(x + 2.0f, y + 1.0f),
              ImVec2(x + width, y + height - 1.0f)};
    ImU32 fill = event_color(occ.event->id);
    draw_list->AddRectFilled(rect.min, rect.max, fill, 4.0f);
    draw_list->AddRect(rect.min, rect.max, IM_COL32(20, 20, 20, 200), 4.0f);
    draw_list->AddText(ImVec2(rect.min.x + 4, rect.min.y + 2),
                       IM_COL32(10, 10, 10, 220), occ.event->title.c_str());

    event_rects.push_back(
        {occ.event->id, rect, occ.all_day, occ.day, occ.start_minute,
         occ.end_minute});
  }

  ImVec2 mouse = ImGui::GetMousePos();
  bool canvas_hovered = ImGui::IsItemHovered();

  int hovered_event_id = 0;
  EventRect hovered_rect{};
  if (canvas_hovered) {
    for (const auto& rect : event_rects) {
      if (rect_contains(rect.rect, mouse)) {
        hovered_event_id = rect.event_id;
        hovered_rect = rect;
        break;
      }
    }
  }

  if (!resize_.active && hovered_event_id != 0 &&
      ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
    float edge_threshold = 6.0f;
    if (!hovered_rect.all_day &&
        std::fabs(mouse.y - hovered_rect.rect.min.y) < edge_threshold) {
      resize_.active = true;
      resize_.event_id = hovered_rect.event_id;
      resize_.resize_start = true;
      resize_.start_day = hovered_rect.day;
      resize_.start_minute = hovered_rect.start_minute;
      resize_.end_day = hovered_rect.day;
      resize_.end_minute = hovered_rect.end_minute;
    } else if (!hovered_rect.all_day &&
               std::fabs(mouse.y - hovered_rect.rect.max.y) < edge_threshold) {
      resize_.active = true;
      resize_.event_id = hovered_rect.event_id;
      resize_.resize_start = false;
      resize_.start_day = hovered_rect.day;
      resize_.start_minute = hovered_rect.start_minute;
      resize_.end_day = hovered_rect.day;
      resize_.end_minute = hovered_rect.end_minute;
    } else {
      Event* event = find_event(hovered_event_id);
      if (event) {
        open_editor(*event, false);
      }
    }
  }

  if (!resize_.active && !drag_create_.active && hovered_event_id == 0 &&
      canvas_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
    float local_x = mouse.x - origin.x - kTimeColWidth;
    float local_y = mouse.y - origin.y - kHeaderHeight;
    if (local_x >= 0 && local_x <= day_width * range_days) {
      int day_index = static_cast<int>(local_x / day_width);
      int day = range_start + day_index;
      if (local_y >= 0 && local_y < kAllDayHeight) {
        drag_create_.active = true;
        drag_create_.all_day = true;
        drag_create_.start_day = day;
        drag_create_.current_day = day;
        drag_create_.start_minute = 0;
        drag_create_.current_minute = kMinutesPerDay;
      } else if (local_y >= kAllDayHeight) {
        float time_y = local_y - kAllDayHeight;
        int minute = snap_minutes(
            static_cast<int>((time_y / kHourHeight) * 60.0f));
        drag_create_.active = true;
        drag_create_.all_day = false;
        drag_create_.start_day = day;
        drag_create_.current_day = day;
        drag_create_.start_minute = minute;
        drag_create_.current_minute = minute;
      }
    }
  }

  if (drag_create_.active && canvas_hovered &&
      ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
    float local_x = mouse.x - origin.x - kTimeColWidth;
    float local_y = mouse.y - origin.y - kHeaderHeight;
    if (local_x >= 0 && local_x <= day_width * range_days) {
      int day_index = static_cast<int>(local_x / day_width);
      drag_create_.current_day = range_start + day_index;
      if (!drag_create_.all_day && local_y >= kAllDayHeight) {
        float time_y = local_y - kAllDayHeight;
        int minute = snap_minutes(
            static_cast<int>((time_y / kHourHeight) * 60.0f));
        drag_create_.current_minute = minute;
      }
    }
  }

  if (drag_create_.active && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
    int start_day = drag_create_.start_day;
    int end_day = drag_create_.current_day;
    int start_minute = drag_create_.start_minute;
    int end_minute = drag_create_.current_minute;
    if (end_day < start_day) {
      std::swap(start_day, end_day);
    }
    if (!drag_create_.all_day) {
      if (end_minute < start_minute) {
        std::swap(start_minute, end_minute);
      }
      if (start_day != end_day) {
        end_day = start_day;
      }
      if (end_minute == start_minute) {
        end_minute = std::min(start_minute + 60, kMinutesPerDay);
      }
    } else {
      start_minute = 0;
      end_minute = kMinutesPerDay;
    }
    open_new_event(start_day, start_minute, end_day, end_minute,
                   drag_create_.all_day);
    drag_create_ = {};
  }

  if (resize_.active && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
    float local_x = mouse.x - origin.x - kTimeColWidth;
    float local_y = mouse.y - origin.y - kHeaderHeight;
    if (local_x >= 0 && local_x <= day_width * range_days) {
      int day_index = static_cast<int>(local_x / day_width);
      int day = range_start + day_index;
      if (local_y >= kAllDayHeight) {
        float time_y = local_y - kAllDayHeight;
        int minute = snap_minutes(
            static_cast<int>((time_y / kHourHeight) * 60.0f));
        if (resize_.resize_start) {
          resize_.start_day = day;
          resize_.start_minute = minute;
        } else {
          resize_.end_day = day;
          resize_.end_minute = minute;
        }
      }
    }
  }

  if (resize_.active && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
    Event* event = find_event(resize_.event_id);
    if (event) {
      int start_day = resize_.start_day;
      int end_day = resize_.end_day;
      int start_minute = resize_.start_minute;
      int end_minute = resize_.end_minute;
      if (end_day < start_day) {
        std::swap(end_day, start_day);
      }
      if (end_day != start_day) {
        end_day = start_day;
      }
      if (start_minute > end_minute) {
        std::swap(start_minute, end_minute);
      }
      if (end_minute == start_minute) {
        end_minute = std::min(start_minute + 30, kMinutesPerDay);
      }
      event->start_day = start_day;
      event->end_day = end_day;
      event->start_minute = start_minute;
      event->end_minute = end_minute;
      storage_.save_event(*event);
      reload_events();
    }
    resize_ = {};
  }

  if (drag_create_.active) {
    int start_day = drag_create_.start_day;
    int end_day = drag_create_.current_day;
    int start_minute = drag_create_.start_minute;
    int end_minute = drag_create_.current_minute;
    if (end_day < start_day) {
      std::swap(start_day, end_day);
    }
    if (drag_create_.all_day) {
      int start_col = start_day - range_start;
      int end_col = end_day - range_start;
      float x = origin.x + kTimeColWidth + start_col * day_width;
      float w = (end_col - start_col + 1) * day_width;
      Rect rect{ImVec2(x + 2, origin.y + kHeaderHeight + 2),
                ImVec2(x + w - 4,
                       origin.y + kHeaderHeight + kAllDayHeight - 2)};
      draw_list->AddRectFilled(rect.min, rect.max,
                               IM_COL32(120, 120, 160, 120), 4.0f);
    } else {
      if (end_minute < start_minute) {
        std::swap(start_minute, end_minute);
      }
      int col = start_day - range_start;
      float x = origin.x + kTimeColWidth + col * day_width;
      float y = origin.y + kHeaderHeight + kAllDayHeight +
                (start_minute / 60.0f) * kHourHeight;
      float h = ((end_minute - start_minute) / 60.0f) * kHourHeight;
      Rect rect{ImVec2(x + 2, y + 2),
                ImVec2(x + day_width - 4, y + h)};
      draw_list->AddRectFilled(rect.min, rect.max,
                               IM_COL32(120, 120, 160, 120), 4.0f);
    }
  }

  ImGui::EndChild();
}

void CalendarApp::draw_month_view() {
  Date date = civil_from_days(current_day_);
  int first_day = days_from_civil(date.year, date.month, 1);
  int first_dow = day_of_week(first_day);
  int grid_start = first_day - first_dow;
  int grid_days = 42;
  int range_start = grid_start;
  int range_end = grid_start + grid_days - 1;

  std::vector<Occurrence> occurrences;
  occurrences.reserve(events_.size() * 2);
  for (const auto& event : events_) {
    collect_occurrences(event, range_start, range_end, occurrences);
  }

  ImVec2 avail = ImGui::GetContentRegionAvail();
  float cell_width = avail.x / 7.0f;
  float cell_height = std::max(80.0f, avail.y / 6.0f);

  ImGui::BeginChild("MonthView", ImVec2(0, 0), true);
  ImVec2 origin = ImGui::GetCursorScreenPos();
  ImGui::InvisibleButton("MonthCanvas",
                         ImVec2(avail.x, cell_height * 6.0f));
  ImDrawList* draw_list = ImGui::GetWindowDrawList();

  ImU32 grid_color = IM_COL32(90, 90, 90, 80);
  for (int row = 0; row <= 6; ++row) {
    float y = origin.y + row * cell_height;
    draw_list->AddLine(ImVec2(origin.x, y),
                       ImVec2(origin.x + avail.x, y), grid_color);
  }
  for (int col = 0; col <= 7; ++col) {
    float x = origin.x + col * cell_width;
    draw_list->AddLine(ImVec2(x, origin.y),
                       ImVec2(x, origin.y + cell_height * 6), grid_color);
  }

  for (int col = 0; col < 7; ++col) {
    draw_list->AddText(ImVec2(origin.x + col * cell_width + 6,
                              origin.y + 4),
                       IM_COL32(200, 200, 200, 220), kWeekdayNames[col]);
  }

  struct CellEvent {
    int event_id;
    Rect rect;
  };
  std::vector<CellEvent> cell_events;

  for (int cell = 0; cell < grid_days; ++cell) {
    int day = grid_start + cell;
    Date cell_date = civil_from_days(day);
    int row = cell / 7;
    int col = cell % 7;
    float x = origin.x + col * cell_width;
    float y = origin.y + row * cell_height;
    ImU32 label_color = cell_date.month == date.month
                            ? IM_COL32(220, 220, 220, 220)
                            : IM_COL32(140, 140, 140, 180);
    char day_label[8];
    std::snprintf(day_label, sizeof(day_label), "%d", cell_date.day);
    draw_list->AddText(ImVec2(x + 6, y + 22), label_color, day_label);

    float event_y = y + 40;
    int shown = 0;
    for (const auto& occ : occurrences) {
      if (occ.day != day) {
        continue;
      }
      if (shown >= 3) {
        continue;
      }
      Rect rect{ImVec2(x + 4, event_y),
                ImVec2(x + cell_width - 6, event_y + 16)};
      draw_list->AddRectFilled(rect.min, rect.max,
                               event_color(occ.event->id), 3.0f);
      draw_list->AddText(ImVec2(rect.min.x + 4, rect.min.y + 1),
                         IM_COL32(20, 20, 20, 220),
                         occ.event->title.c_str());
      cell_events.push_back({occ.event->id, rect});
      event_y += 18;
      shown++;
    }
  }

  ImVec2 mouse = ImGui::GetMousePos();
  bool hovered = ImGui::IsItemHovered();
  int hovered_event_id = 0;
  if (hovered) {
    for (const auto& entry : cell_events) {
      if (rect_contains(entry.rect, mouse)) {
        hovered_event_id = entry.event_id;
        break;
      }
    }
  }

  if (hovered && hovered_event_id != 0 &&
      ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
    Event* event = find_event(hovered_event_id);
    if (event) {
      open_editor(*event, false);
    }
  }

  if (!drag_create_.active && hovered && hovered_event_id == 0 &&
      ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
    float local_x = mouse.x - origin.x;
    float local_y = mouse.y - origin.y;
    if (local_x >= 0 && local_y >= 0) {
      int col = static_cast<int>(local_x / cell_width);
      int row = static_cast<int>(local_y / cell_height);
      int day = grid_start + row * 7 + col;
      drag_create_.active = true;
      drag_create_.all_day = true;
      drag_create_.start_day = day;
      drag_create_.current_day = day;
    }
  }

  if (drag_create_.active && hovered &&
      ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
    float local_x = mouse.x - origin.x;
    float local_y = mouse.y - origin.y;
    int col = std::clamp(static_cast<int>(local_x / cell_width), 0, 6);
    int row = std::clamp(static_cast<int>(local_y / cell_height), 0, 5);
    drag_create_.current_day = grid_start + row * 7 + col;
  }

  if (drag_create_.active && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
    int start_day = drag_create_.start_day;
    int end_day = drag_create_.current_day;
    if (end_day < start_day) {
      std::swap(start_day, end_day);
    }
    open_new_event(start_day, 0, end_day, kMinutesPerDay, true);
    drag_create_ = {};
  }

  if (drag_create_.active) {
    int start_day = drag_create_.start_day;
    int end_day = drag_create_.current_day;
    if (end_day < start_day) {
      std::swap(start_day, end_day);
    }
    int start_offset = start_day - grid_start;
    int end_offset = end_day - grid_start;
    int start_row = start_offset / 7;
    int start_col = start_offset % 7;
    int end_row = end_offset / 7;
    int end_col = end_offset % 7;
    for (int row = start_row; row <= end_row; ++row) {
      int col_start = (row == start_row) ? start_col : 0;
      int col_end = (row == end_row) ? end_col : 6;
      float x = origin.x + col_start * cell_width;
      float y = origin.y + row * cell_height;
      float w = (col_end - col_start + 1) * cell_width;
      Rect rect{ImVec2(x + 2, y + 2),
                ImVec2(x + w - 4, y + cell_height - 4)};
      draw_list->AddRectFilled(rect.min, rect.max,
                               IM_COL32(120, 120, 160, 90), 6.0f);
    }
  }

  ImGui::EndChild();
}

void CalendarApp::draw_event_editor() {
  if (editor_.open && editor_.just_opened) {
    ImGui::OpenPopup("Event Editor");
    editor_.just_opened = false;
  }

  bool is_open = true;
  if (ImGui::BeginPopupModal("Event Editor", &is_open,
                             ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::InputText("Title", editor_.title.data(),
                     editor_.title.size());
    ImGui::InputText("Location", editor_.location.data(),
                     editor_.location.size());
    ImGui::InputTextMultiline("Notes", editor_.notes.data(),
                              editor_.notes.size(), ImVec2(360, 80));

    ImGui::Checkbox("All day", &editor_.draft.all_day);

    ImGui::InputText("Start Date", editor_.start_date.data(),
                     editor_.start_date.size());
    if (!editor_.draft.all_day) {
      ImGui::InputText("Start Time", editor_.start_time.data(),
                       editor_.start_time.size());
    }
    ImGui::InputText("End Date", editor_.end_date.data(),
                     editor_.end_date.size());
    if (!editor_.draft.all_day) {
      ImGui::InputText("End Time", editor_.end_time.data(),
                       editor_.end_time.size());
    }

    const char* freq_labels[] = {"None", "Daily", "Weekly", "Monthly", "Yearly"};
    int freq_index = static_cast<int>(editor_.draft.recurrence.freq);
    if (ImGui::Combo("Recurrence", &freq_index, freq_labels,
                     IM_ARRAYSIZE(freq_labels))) {
      editor_.draft.recurrence.freq =
          static_cast<RecurrenceFreq>(freq_index);
    }
    ImGui::InputInt("Interval", &editor_.draft.recurrence.interval);
    if (editor_.draft.recurrence.interval < 1) {
      editor_.draft.recurrence.interval = 1;
    }
    if (editor_.draft.recurrence.freq == RecurrenceFreq::Weekly) {
      ImGui::Text("Repeat on:");
      for (int i = 0; i < 7; ++i) {
        ImGui::SameLine();
        ImGui::Checkbox(kWeekdayNames[i],
                        &editor_.draft.recurrence.by_weekday[i]);
      }
    }

    ImGui::Checkbox("Until", &editor_.use_until);
    if (editor_.use_until) {
      ImGui::InputText("Until Date", editor_.until_date.data(),
                       editor_.until_date.size());
    }
    ImGui::Checkbox("Count", &editor_.use_count);
    if (editor_.use_count) {
      ImGui::InputInt("Count", &editor_.count);
      if (editor_.count < 1) {
        editor_.count = 1;
      }
    }

    ImGui::Separator();
    ImGui::Text("Reminders");
    ImGui::InputInt("Minutes before", &editor_.reminder_input);
    if (ImGui::Button("Add Reminder")) {
      editor_.draft.reminders.push_back({editor_.reminder_input});
    }
    for (size_t i = 0; i < editor_.draft.reminders.size(); ++i) {
      ImGui::PushID(static_cast<int>(i));
      ImGui::Text("%d min before", editor_.draft.reminders[i].minutes_before);
      ImGui::SameLine();
      if (ImGui::SmallButton("Remove")) {
        editor_.draft.reminders.erase(editor_.draft.reminders.begin() +
                                      static_cast<long>(i));
        ImGui::PopID();
        break;
      }
      ImGui::PopID();
    }

    ImGui::Separator();
    bool save_clicked = ImGui::Button("Save");
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
      editor_.open = false;
      ImGui::CloseCurrentPopup();
    }
    if (editor_.draft.id != 0) {
      ImGui::SameLine();
      if (ImGui::Button("Delete")) {
        editor_.delete_requested = true;
      }
    }

    if (save_clicked) {
      int start_day = 0;
      int end_day = 0;
      int start_minute = editor_.draft.start_minute;
      int end_minute = editor_.draft.end_minute;
      bool ok = parse_date(editor_.start_date.data(), start_day) &&
                parse_date(editor_.end_date.data(), end_day);
      if (!editor_.draft.all_day) {
        ok = ok && parse_time(editor_.start_time.data(), start_minute) &&
             parse_time(editor_.end_time.data(), end_minute);
      } else {
        start_minute = 0;
        end_minute = kMinutesPerDay;
      }
      if (ok) {
        editor_.draft.title = editor_.title.data();
        editor_.draft.location = editor_.location.data();
        editor_.draft.notes = editor_.notes.data();
        editor_.draft.start_day = start_day;
        editor_.draft.end_day = end_day;
        editor_.draft.start_minute = start_minute;
        editor_.draft.end_minute = end_minute;
        editor_.draft.recurrence.until_day = 0;
        editor_.draft.recurrence.count = 0;
        if (editor_.use_until) {
          int until_day = 0;
          if (parse_date(editor_.until_date.data(), until_day)) {
            editor_.draft.recurrence.until_day = until_day;
          }
        }
        if (editor_.use_count) {
          editor_.draft.recurrence.count = editor_.count;
        }
        storage_.save_event(editor_.draft);
        reload_events();
        editor_.open = false;
        ImGui::CloseCurrentPopup();
      }
    }

    if (editor_.delete_requested) {
      storage_.delete_event(editor_.draft.id);
      reload_events();
      editor_.open = false;
      ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
  } else {
    editor_.open = false;
  }
}
