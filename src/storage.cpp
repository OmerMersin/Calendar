#include "storage.h"

#include <sqlite3.h>

#include <cstdio>

#include "model.h"

namespace {

const char* kCreateEvents = R"SQL(
CREATE TABLE IF NOT EXISTS events (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  title TEXT NOT NULL,
  location TEXT,
  notes TEXT,
  start_day INTEGER NOT NULL,
  start_minute INTEGER NOT NULL,
  end_day INTEGER NOT NULL,
  end_minute INTEGER NOT NULL,
  all_day INTEGER NOT NULL,
  recurrence TEXT NOT NULL
);
)SQL";

const char* kCreateReminders = R"SQL(
CREATE TABLE IF NOT EXISTS reminders (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  event_id INTEGER NOT NULL,
  minutes_before INTEGER NOT NULL,
  FOREIGN KEY(event_id) REFERENCES events(id) ON DELETE CASCADE
);
)SQL";

}  // namespace

Storage::Storage(const std::string& path) {
  if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK) {
    db_ = nullptr;
    return;
  }
  exec("PRAGMA foreign_keys = ON;");
  prepare_schema();
}

Storage::~Storage() {
  if (db_) {
    sqlite3_close(db_);
  }
}

bool Storage::is_open() const {
  return db_ != nullptr;
}

bool Storage::exec(const char* sql) {
  char* error = nullptr;
  int rc = sqlite3_exec(db_, sql, nullptr, nullptr, &error);
  if (error) {
    sqlite3_free(error);
  }
  return rc == SQLITE_OK;
}

bool Storage::prepare_schema() {
  return exec(kCreateEvents) && exec(kCreateReminders);
}

std::vector<Event> Storage::load_events() {
  std::vector<Event> events;
  if (!db_) {
    return events;
  }

  const char* sql =
      "SELECT id, title, location, notes, start_day, start_minute, end_day, "
      "end_minute, all_day, recurrence FROM events;";
  sqlite3_stmt* stmt = nullptr;
  if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
    return events;
  }

  while (sqlite3_step(stmt) == SQLITE_ROW) {
    Event event;
    event.id = sqlite3_column_int(stmt, 0);
    event.title = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
    const unsigned char* location = sqlite3_column_text(stmt, 2);
    const unsigned char* notes = sqlite3_column_text(stmt, 3);
    event.location = location ? reinterpret_cast<const char*>(location) : "";
    event.notes = notes ? reinterpret_cast<const char*>(notes) : "";
    event.start_day = sqlite3_column_int(stmt, 4);
    event.start_minute = sqlite3_column_int(stmt, 5);
    event.end_day = sqlite3_column_int(stmt, 6);
    event.end_minute = sqlite3_column_int(stmt, 7);
    event.all_day = sqlite3_column_int(stmt, 8) != 0;
    const unsigned char* recurrence =
        sqlite3_column_text(stmt, 9);
    if (recurrence) {
      parse_recurrence(reinterpret_cast<const char*>(recurrence),
                       event.recurrence);
    }
    events.push_back(event);
  }
  sqlite3_finalize(stmt);

  const char* reminders_sql =
      "SELECT minutes_before FROM reminders WHERE event_id = ?;";
  for (auto& event : events) {
    sqlite3_stmt* reminder_stmt = nullptr;
    if (sqlite3_prepare_v2(db_, reminders_sql, -1, &reminder_stmt, nullptr) !=
        SQLITE_OK) {
      continue;
    }
    sqlite3_bind_int(reminder_stmt, 1, event.id);
    while (sqlite3_step(reminder_stmt) == SQLITE_ROW) {
      Reminder reminder;
      reminder.minutes_before = sqlite3_column_int(reminder_stmt, 0);
      event.reminders.push_back(reminder);
    }
    sqlite3_finalize(reminder_stmt);
  }

  return events;
}

bool Storage::save_event(Event& event) {
  if (!db_) {
    return false;
  }
  const char* insert_sql =
      "INSERT INTO events (title, location, notes, start_day, start_minute, "
      "end_day, end_minute, all_day, recurrence) VALUES (?, ?, ?, ?, ?, ?, ?, "
      "?, ?);";
  const char* update_sql =
      "UPDATE events SET title = ?, location = ?, notes = ?, start_day = ?, "
      "start_minute = ?, end_day = ?, end_minute = ?, all_day = ?, "
      "recurrence = ? WHERE id = ?;";

  sqlite3_stmt* stmt = nullptr;
  const char* sql = event.id == 0 ? insert_sql : update_sql;
  if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
    return false;
  }
  sqlite3_bind_text(stmt, 1, event.title.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(stmt, 2, event.location.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(stmt, 3, event.notes.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_int(stmt, 4, event.start_day);
  sqlite3_bind_int(stmt, 5, event.start_minute);
  sqlite3_bind_int(stmt, 6, event.end_day);
  sqlite3_bind_int(stmt, 7, event.end_minute);
  sqlite3_bind_int(stmt, 8, event.all_day ? 1 : 0);
  std::string recurrence = serialize_recurrence(event.recurrence);
  sqlite3_bind_text(stmt, 9, recurrence.c_str(), -1, SQLITE_TRANSIENT);
  if (event.id != 0) {
    sqlite3_bind_int(stmt, 10, event.id);
  }

  bool ok = sqlite3_step(stmt) == SQLITE_DONE;
  sqlite3_finalize(stmt);
  if (!ok) {
    return false;
  }
  if (event.id == 0) {
    event.id = static_cast<int>(sqlite3_last_insert_rowid(db_));
  }

  sqlite3_stmt* delete_stmt = nullptr;
  const char* delete_sql = "DELETE FROM reminders WHERE event_id = ?;";
  if (sqlite3_prepare_v2(db_, delete_sql, -1, &delete_stmt, nullptr) ==
      SQLITE_OK) {
    sqlite3_bind_int(delete_stmt, 1, event.id);
    sqlite3_step(delete_stmt);
  }
  sqlite3_finalize(delete_stmt);

  const char* reminder_sql =
      "INSERT INTO reminders (event_id, minutes_before) VALUES (?, ?);";
  for (const auto& reminder : event.reminders) {
    sqlite3_stmt* rem_stmt = nullptr;
    if (sqlite3_prepare_v2(db_, reminder_sql, -1, &rem_stmt, nullptr) !=
        SQLITE_OK) {
      continue;
    }
    sqlite3_bind_int(rem_stmt, 1, event.id);
    sqlite3_bind_int(rem_stmt, 2, reminder.minutes_before);
    sqlite3_step(rem_stmt);
    sqlite3_finalize(rem_stmt);
  }

  return true;
}

bool Storage::delete_event(int id) {
  if (!db_) {
    return false;
  }
  sqlite3_stmt* stmt = nullptr;
  const char* sql = "DELETE FROM events WHERE id = ?;";
  if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
    return false;
  }
  sqlite3_bind_int(stmt, 1, id);
  bool ok = sqlite3_step(stmt) == SQLITE_DONE;
  sqlite3_finalize(stmt);
  return ok;
}
