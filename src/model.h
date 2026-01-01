#pragma once

#include <array>
#include <string>
#include <vector>

enum class RecurrenceFreq {
  None = 0,
  Daily,
  Weekly,
  Monthly,
  Yearly,
};

struct Recurrence {
  RecurrenceFreq freq = RecurrenceFreq::None;
  int interval = 1;
  int count = 0;
  int until_day = 0;
  std::array<bool, 7> by_weekday{};
};

struct Reminder {
  int minutes_before = 10;
};

struct Event {
  int id = 0;
  std::string title;
  std::string location;
  std::string notes;
  int start_day = 0;
  int start_minute = 0;
  int end_day = 0;
  int end_minute = 0;
  bool all_day = false;
  Recurrence recurrence;
  std::vector<Reminder> reminders;
};

std::string serialize_recurrence(const Recurrence& recurrence);
bool parse_recurrence(const std::string& text, Recurrence& recurrence);
