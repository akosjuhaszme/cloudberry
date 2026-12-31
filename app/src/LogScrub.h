// SPDX-License-Identifier: MIT
// Hides private things in a log before it goes into a feedback e-mail.
// Shared between the Berry apps. No Qt, so that it can be tested on a computer.
#pragma once
#include <string>

// Always hidden: "quoted" names, e-mail addresses, links, file paths, map tiles
// (z/x/y gives the place away).
// titles = true is for logs with names of notes and lists after a colon: everything
// after the first colon goes, except in lines known to hold none.
std::string scrubLog(const std::string &log, bool titles = false);
