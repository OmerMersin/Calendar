#include "date_time.h"

#include <cstdlib>
#include <ctime>
#include <iomanip>
#include <sstream>

bool is_leap(int year) {
  return (year % 4 == 0) && ((year % 100 != 0) || (year % 400 == 0));
}

int days_in_month(int year, int month) {
  static const int kDays[12] = {31, 28, 31, 30, 31, 30,
                                31, 31, 30, 31, 30, 31};
  if (month == 2 && is_leap(year)) {
    return 29;
  }
  return kDays[month - 1];
}

int days_from_civil(int year, int month, int day) {
  year -= month <= 2;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(year - era * 400);
  const unsigned doy =
      (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const unsigned doe =
      yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int>(doe) - 719468;
}

Date civil_from_days(int days) {
  days += 719468;
  const int era = (days >= 0 ? days : days - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(days - era * 146097);
  const unsigned yoe =
      (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  int year = static_cast<int>(yoe) + era * 400;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  const unsigned day = doy - (153 * mp + 2) / 5 + 1;
  const unsigned month = mp + (mp < 10 ? 3 : -9);
  year += (month <= 2);
  return Date{year, static_cast<int>(month), static_cast<int>(day)};
}

int day_of_week(int days) {
  int value = (days + 4) % 7;
  if (value < 0) {
    value += 7;
  }
  return value;
}

int today_local_days() {
  std::time_t now = std::time(nullptr);
  std::tm local = *std::localtime(&now);
  return days_from_civil(local.tm_year + 1900, local.tm_mon + 1,
                         local.tm_mday);
}

std::string format_date(int days) {
  Date date = civil_from_days(days);
  std::ostringstream out;
  out << std::setw(4) << std::setfill('0') << date.year << '-'
      << std::setw(2) << std::setfill('0') << date.month << '-'
      << std::setw(2) << std::setfill('0') << date.day;
  return out.str();
}

std::string format_time(int minutes) {
  if (minutes < 0) {
    minutes = 0;
  }
  if (minutes > kMinutesPerDay) {
    minutes = kMinutesPerDay;
  }
  int hour = minutes / 60;
  int min = minutes % 60;
  std::ostringstream out;
  out << std::setw(2) << std::setfill('0') << hour << ':'
      << std::setw(2) << std::setfill('0') << min;
  return out.str();
}

bool parse_date(const std::string& text, int& days) {
  if (text.size() != 10) {
    return false;
  }
  if (text[4] != '-' || text[7] != '-') {
    return false;
  }
  int year = std::atoi(text.substr(0, 4).c_str());
  int month = std::atoi(text.substr(5, 2).c_str());
  int day = std::atoi(text.substr(8, 2).c_str());
  if (month < 1 || month > 12) {
    return false;
  }
  int dim = days_in_month(year, month);
  if (day < 1 || day > dim) {
    return false;
  }
  days = days_from_civil(year, month, day);
  return true;
}

bool parse_time(const std::string& text, int& minutes) {
  if (text.size() != 5) {
    return false;
  }
  if (text[2] != ':') {
    return false;
  }
  int hour = std::atoi(text.substr(0, 2).c_str());
  int min = std::atoi(text.substr(3, 2).c_str());
  if (hour < 0 || hour > 24 || min < 0 || min > 59) {
    return false;
  }
  if (hour == 24 && min != 0) {
    return false;
  }
  minutes = hour * 60 + min;
  return true;
}
