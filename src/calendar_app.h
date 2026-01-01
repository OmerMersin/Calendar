#pragma once

#include <array>
#include <vector>

#include "model.h"
#include "storage.h"

enum class ViewMode {
  Day = 0,
  Week,
  Month,
};

struct EventEditorState {
  bool open = false;
  bool just_opened = false;
  bool delete_requested = false;
  Event draft;
  std::array<char, 128> title{};
  std::array<char, 128> location{};
  std::array<char, 1024> notes{};
  std::array<char, 16> start_date{};
  std::array<char, 8> start_time{};
  std::array<char, 16> end_date{};
  std::array<char, 8> end_time{};
  std::array<char, 16> until_date{};
  bool use_until = false;
  bool use_count = false;
  int count = 0;
  int reminder_input = 10;
};

struct DragCreateState {
  bool active = false;
  bool all_day = false;
  int start_day = 0;
  int current_day = 0;
  int start_minute = 0;
  int current_minute = 0;
};

struct ResizeState {
  bool active = false;
  int event_id = 0;
  bool resize_start = false;
  int start_day = 0;
  int start_minute = 0;
  int end_day = 0;
  int end_minute = 0;
};

class CalendarApp {
 public:
  explicit CalendarApp(Storage& storage);

  void reload_events();
  void draw_ui();

 private:
  void draw_top_bar();
  void draw_day_week_view();
  void draw_month_view();
  void draw_event_editor();

  void open_editor(const Event& event, bool is_new);
  void open_new_event(int start_day, int start_minute, int end_day,
                      int end_minute, bool all_day);

  Event* find_event(int id);
  std::vector<Event> events_;
  Storage& storage_;
  ViewMode view_mode_ = ViewMode::Week;
  int current_day_ = 0;

  EventEditorState editor_;
  DragCreateState drag_create_;
  ResizeState resize_;
};
