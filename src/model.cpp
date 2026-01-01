#include "model.h"

#include <algorithm>
#include <cstdlib>
#include <sstream>

namespace {

std::string freq_to_string(RecurrenceFreq freq) {
  switch (freq) {
    case RecurrenceFreq::Daily:
      return "DAILY";
    case RecurrenceFreq::Weekly:
      return "WEEKLY";
    case RecurrenceFreq::Monthly:
      return "MONTHLY";
    case RecurrenceFreq::Yearly:
      return "YEARLY";
    default:
      return "NONE";
  }
}

RecurrenceFreq string_to_freq(const std::string& value) {
  if (value == "DAILY") {
    return RecurrenceFreq::Daily;
  }
  if (value == "WEEKLY") {
    return RecurrenceFreq::Weekly;
  }
  if (value == "MONTHLY") {
    return RecurrenceFreq::Monthly;
  }
  if (value == "YEARLY") {
    return RecurrenceFreq::Yearly;
  }
  return RecurrenceFreq::None;
}

}  // namespace

std::string serialize_recurrence(const Recurrence& recurrence) {
  std::ostringstream out;
  out << "FREQ=" << freq_to_string(recurrence.freq) << ";";
  out << "INTERVAL=" << recurrence.interval << ";";
  out << "COUNT=" << recurrence.count << ";";
  out << "UNTIL=" << recurrence.until_day << ";";
  out << "BYDAY=";
  for (size_t i = 0; i < recurrence.by_weekday.size(); ++i) {
    out << (recurrence.by_weekday[i] ? "1" : "0");
    if (i + 1 < recurrence.by_weekday.size()) {
      out << ",";
    }
  }
  return out.str();
}

bool parse_recurrence(const std::string& text, Recurrence& recurrence) {
  Recurrence parsed;
  std::istringstream input(text);
  std::string part;
  while (std::getline(input, part, ';')) {
    auto pos = part.find('=');
    if (pos == std::string::npos) {
      continue;
    }
    std::string key = part.substr(0, pos);
    std::string value = part.substr(pos + 1);
    if (key == "FREQ") {
      parsed.freq = string_to_freq(value);
    } else if (key == "INTERVAL") {
      parsed.interval = std::max(1, std::atoi(value.c_str()));
    } else if (key == "COUNT") {
      parsed.count = std::max(0, std::atoi(value.c_str()));
    } else if (key == "UNTIL") {
      parsed.until_day = std::max(0, std::atoi(value.c_str()));
    } else if (key == "BYDAY") {
      std::istringstream days(value);
      std::string token;
      size_t idx = 0;
      while (std::getline(days, token, ',') && idx < parsed.by_weekday.size()) {
        parsed.by_weekday[idx++] = (token == "1");
      }
    }
  }
  recurrence = parsed;
  return true;
}
