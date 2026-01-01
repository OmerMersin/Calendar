#pragma once

#include <string>
#include <vector>

#include "model.h"

struct sqlite3;

class Storage {
 public:
  explicit Storage(const std::string& path);
  ~Storage();

  bool is_open() const;
  std::vector<Event> load_events();
  bool save_event(Event& event);
  bool delete_event(int id);

 private:
  bool exec(const char* sql);
  bool prepare_schema();

  sqlite3* db_ = nullptr;
};
