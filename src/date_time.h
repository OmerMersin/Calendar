#pragma once

#include <string>

struct Date {
  int year = 1970;
  int month = 1;
  int day = 1;
};

constexpr int kMinutesPerDay = 24 * 60;

bool is_leap(int year);
int days_in_month(int year, int month);
int days_from_civil(int year, int month, int day);
Date civil_from_days(int days);
int day_of_week(int days);

int today_local_days();

std::string format_date(int days);
std::string format_time(int minutes);
bool parse_date(const std::string& text, int& days);
bool parse_time(const std::string& text, int& minutes);
