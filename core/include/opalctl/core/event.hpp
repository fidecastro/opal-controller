#pragma once
// One recorded fact. The recorder port stores these; the JSON form is defined
// here so that every adapter writes the same line.

#include <map>
#include <string>

namespace opalctl::core {

struct Event {
    double wallTime = 0;  // unix seconds
    std::string kind;     // e.g. "bus", "boot_ok", "first_frame", "log", "outcome"
    std::map<std::string, std::string> fields;
};

std::string toJsonLine(const Event& e);

}  // namespace opalctl::core
