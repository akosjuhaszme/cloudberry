// SPDX-License-Identifier: MIT
#include "LogScrub.h"

#include <cstring>

namespace {

const char *const kHidden = "[...]";

// What follows the colon in these lines is a technical message, not a name.
// Quoted names in them are still hidden.
const char *const kSafeHeads[] = {"Connection", "HTTP ", "Background sync done", "Chosen to sync, ", "TickTick", "Notion", "iCloud", "Finished"};

bool isDigit(char c) { return c >= '0' && c <= '9'; }

// "12.31 22:27:40 text": where the text begins.
size_t textStart(const std::string &line)
{
    size_t i = 0;
    while (i < line.size() && (isDigit(line[i]) || std::strchr(".:- ", line[i])))
        ++i;
    return i;
}

// "Groceries: 3/4 entries": the name of a list comes before the colon.
bool isEntryCount(const std::string &tail)
{
    size_t i = 0;
    while (i < tail.size() && isDigit(tail[i]))
        ++i;
    if (i == 0 || i >= tail.size() || tail[i] != '/')
        return false;
    const size_t second = ++i;
    while (i < tail.size() && isDigit(tail[i]))
        ++i;
    return i > second && tail.compare(i, 8, " entries") == 0;
}

std::string hideTitles(const std::string &line)
{
    const size_t start = textStart(line);
    // The last one, because the name of a list can hold a colon too.
    for (size_t p = line.rfind(": "); p != std::string::npos && p >= start; p = p ? line.rfind(": ", p - 1) : std::string::npos)
        if (isEntryCount(line.substr(p + 2)))
            return line.substr(0, start) + kHidden + line.substr(p);
    const size_t colon = line.find(": ", start);
    if (colon == std::string::npos)
        return line;
    for (size_t i = 0; i < sizeof kSafeHeads / sizeof *kSafeHeads; ++i)
        if (line.compare(start, std::strlen(kSafeHeads[i]), kSafeHeads[i]) == 0)
            return line;
    return line.substr(0, colon + 2) + kHidden;
}

bool isTile(const std::string &word)
{
    int parts = 0;
    size_t i = 0;
    while (i < word.size()) {
        if (!isDigit(word[i])) {
            parts = 0;
            ++i;
            continue;
        }
        while (i < word.size() && isDigit(word[i]))
            ++i;
        if (++parts == 3)
            return true;
        if (i < word.size() && word[i] == '/')
            ++i;
        else
            parts = 0;
    }
    return false;
}

std::string hideWord(const std::string &word)
{
    if (word.find("://") != std::string::npos)
        return "[link]";
    const size_t at = word.find('@');
    if (at != std::string::npos && word.find('.', at) != std::string::npos)
        return "[e-mail]";
    return isTile(word) ? "[tile]" : word;
}

std::string hideInLine(std::string line)
{
    // From the first quote to the last: a name can hold quotes itself.
    const size_t open = line.find('"'), close = line.rfind('"');
    if (open != std::string::npos)
        line = line.substr(0, open) + "\"" + kHidden + (close > open ? line.substr(close) : std::string("\""));
    // File names can hold spaces, so the rest of the line goes too.
    const char *const roots[] = {"/accounts/", "file:/"};
    for (size_t i = 0; i < 2; ++i) {
        const size_t path = line.find(roots[i]);
        if (path != std::string::npos)
            line = line.substr(0, path) + "[file]";
    }
    std::string out;
    size_t from = 0;
    while (from <= line.size()) {
        size_t to = line.find(' ', from);
        if (to == std::string::npos)
            to = line.size();
        out += hideWord(line.substr(from, to - from));
        if (to < line.size())
            out += ' ';
        from = to + 1;
    }
    return out;
}

} // namespace

std::string scrubLog(const std::string &log, bool titles)
{
    std::string out;
    size_t from = 0;
    while (from < log.size()) {
        size_t to = log.find('\n', from);
        if (to == std::string::npos)
            to = log.size();
        const std::string line = log.substr(from, to - from);
        out += hideInLine(titles ? hideTitles(line) : line);
        if (to < log.size())
            out += '\n';
        from = to + 1;
    }
    return out;
}
