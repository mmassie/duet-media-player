// today.h — types and state for Today, the daily paper. The code is in today.ino.
#pragma once
#include "src/today/today_feed.h"
#include "src/today/today_seal.h"

const char* const TODAY_DIR   = "/today";
const char* const TODAY_SETUP = "/today/setup.txt";
const char* const TODAY_FEEDS = "/today/feeds.opml";
const char* const TODAY_KEY   = "/today/duet-key.txt";
const char* const TODAY_LOG   = "/today/log.txt";
const char* const PAPER_DIR   = "/today/.paper";        // everything below is made by Duet; safe to delete
const char* const PAPER_INDEX = "/today/.paper/index.bin";
const char* const PAPER_TEXT  = "/today/.paper/stories.txt";
const char* const PAPER_DAY   = "/today/.paper/day.bin"; // still encrypted; unlocked in memory only
const char* const PAPER_SEEN  = "/today/.paper/seen.bin";

const int TODAY_MAX_FEEDS = 100;
const int TODAY_MAX_STORIES = 400;
const int TODAY_MAX_SECTIONS = 12;
const int TODAY_MAX_SEEN = 8000;
const int TODAY_MAX_PAGES = 80;                         // of one story
const uint32_t TODAY_BODY_CAP = 64 * 1024;              // longest story kept
const uint32_t TODAY_FEED_CAP = 3 * 1024 * 1024;        // give up on a feed bigger than this
const uint32_t TODAY_DAY_CAP = 64 * 1024;
const uint32_t TODAY_CLOCK_OK = 1767225600;             // 1 Jan 2026: an earlier clock isn't set

struct TodayConfig {
  char ssid[33], pass[65], zone[48], dayUrl[160];
  int perFeed;
};

struct Story {
  char title[128];
  char feed[48];
  char author[40];
  char preview[160];
  uint32_t date, id, off, len;
  uint8_t section, cut;
};

struct PaperHead {
  uint32_t magic, storySize;
  uint32_t savedAt;                                     // Unix time of the download
  int32_t day;                                          // local date as yyyymmdd (0 = clock not set)
  uint16_t stories, sections, feeds, failed;
  char names[TODAY_MAX_SECTIONS][32];
};
const uint32_t PAPER_MAGIC = 0x31594454;                // "TDY1"

struct SeenStory { uint32_t id; int32_t day; };

class TodaySink;                                        // Arduino writes prototypes that mention it early

enum TodayView : uint8_t { TV_DAY, TV_CONTENTS, TV_LIST, TV_STORY };
struct TodayPlace { uint8_t valid, view, section; int16_t dayPage, sel, page; int32_t day; };

enum DayType : uint8_t { DB_SECTION, DB_TITLE, DB_TEXT, DB_NOTE };
struct DayBlock { DayType type; const char* text; };

struct TodayProgress {                                  // what the download screen shows
  char names[TODAY_MAX_SECTIONS][32];
  int total[TODAY_MAX_SECTIONS], done[TODAY_MAX_SECTIONS];
  int sections, feeds, tried;
  bool hasDay; uint8_t dayState;                        // 0 = waiting, 1 = saved, 2 = not ready
  const char* step;
};
