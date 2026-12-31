// SPDX-License-Identifier: MIT
#include "../app/src/LogScrub.h"
#include <cstdio>

static int g_failed = 0;
static void same(const std::string &got, const std::string &want)
{
    if (got == want)
        return;
    ++g_failed;
    std::printf("FAILED\n  got:  %s\n  want: %s\n", got.c_str(), want.c_str());
}

int main()
{
    // Nothing private: unchanged, line breaks too.
    const std::string plain = "22:27:40 unlocked, 1 accounts\n22:27:34 GET /api/v1/foods -> 200, 12 bytes\n\n22:27:30 started\n";
    same(scrubLog(plain), plain);
    same(scrubLog(""), "");
    same(scrubLog("10:00:00 Renamed to \"My \"best\" CV.doc\"."), "10:00:00 Renamed to \"[...]\".");
    same(scrubLog("10:00:00 cut \"half a na"), "10:00:00 cut \"[...]\"");
    same(scrubLog("10:00:00 to bob@example.com now"), "10:00:00 to [e-mail] now");
    same(scrubLog("10:00:00 +reply GET https://a.example/x?q=1 live=2"), "10:00:00 +reply GET [link] live=2");
    same(scrubLog("10:00:00 cannot open /accounts/1000/shared/My file.doc (2)"), "10:00:00 cannot open [file]");
    same(scrubLog("[tiles] conn#1 osm/14/9054/5732 -> 200, 3 KB"), "[tiles] conn#1 [tile] -> 200, 3 KB");
    same(scrubLog("[tiles] conn#1 14/9054/5732@2x FAILED"), "[tiles] conn#1 [tile] FAILED");
    same(scrubLog("3/4 entries, 2026-12-31"), "3/4 entries, 2026-12-31");
    // Logs with titles.
    same(scrubLog("12.31 22:27:40 New folder: Doctor\n12.31 22:27:41 Error (3) at: Buy: milk", true),
         "12.31 22:27:40 New folder: [...]\n12.31 22:27:41 Error (3) at: [...]");
    same(scrubLog("12.31 22:27:40 Home: 3/4 entries, 1 of them notes", true), "12.31 22:27:40 [...]: 3/4 entries, 1 of them notes");
    same(scrubLog("12.31 22:27:40 Notion: secret plan: 3/4 entries", true), "12.31 22:27:40 [...]: 3/4 entries");
    same(scrubLog("12.31 22:27:40 iCloud: Reminders: HTTP 503", true), "12.31 22:27:40 iCloud: Reminders: HTTP 503");
    same(scrubLog("12.31 22:27:40 Notion: new notes go to \"Diary\".", true), "12.31 22:27:40 Notion: new notes go to \"[...]\".");
    same(scrubLog("12.31 22:27:40 Answer: {\"title\":\"x\"}", true), "12.31 22:27:40 Answer: [...]");
    same(scrubLog("12.31 22:27:40 The previous sync (started 12.31 20:00) did not finish, it stopped at: loading Work.", true),
         "12.31 22:27:40 The previous sync (started 12.31 20:00) did not finish, it stopped at: [...]");
    same(scrubLog("12.31 22:27:40 Background sync done: 12 entries checked, 3 s.", true), "12.31 22:27:40 Background sync done: 12 entries checked, 3 s.");
    same(scrubLog("12.31 22:27:40 SyncBerry 0.18.0", true), "12.31 22:27:40 SyncBerry 0.18.0");
    std::printf(g_failed ? "%d failed\n" : "log scrub: ok\n", g_failed);
    return g_failed != 0;
}
