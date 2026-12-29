// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdio>
#include <ctime>
#include <string>

namespace csweb::ui {

// Formats local time in 12-hour format ("%d:%02d AM/PM", e.g. "9:10 PM").
inline std::string format_clock_12h(const std::tm &tm) {
    const int hour24 = tm.tm_hour;
    const char *ampm = hour24 >= 12 ? "PM" : "AM";
    int hour12 = hour24 % 12;
    if (hour12 == 0) hour12 = 12;
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%d:%02d %s", hour12, tm.tm_min, ampm);
    return buf;
}

}  // namespace csweb::ui
