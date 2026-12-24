// today_feed.h — reads RSS and Atom feeds, and the OPML list that names them.
//
// Everything is fed in small pieces as it arrives over Wi-Fi, so a feed of any size
// needs only one story's worth of memory. No Arduino code in here: it is tested on a
// desktop computer (tools/test-today.sh).
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

// ---------- text ----------
// HTML (UTF-8) -> the reader's own text format, in place: paragraphs separated by a blank
// line, '\x01' in front of a heading. Returns the new length; `s` stays 0-terminated.
size_t todayHtmlToText(char* s, size_t len);
// The same, squeezed onto one line (titles, previews)
size_t todayOneLine(char* s);
// "Thu, 24 Dec 2026 11:47:00 -0600" or "2026-12-24T17:47:00Z" -> Unix time; 0 if unreadable
uint32_t todayParseDate(const char* s);
uint32_t todayHash(const char* s);     // FNV-1a, never 0

// ---------- feeds ----------
struct FeedItem {
  char title[200];
  char author[64];
  uint32_t date;                       // Unix time, 0 = the feed didn't say
  uint32_t id;                         // the same story gives the same number every day
  char* text;                          // reader text, 0-terminated; whatever the feed carries
  size_t textLen;
  bool cut;                            // longer than the buffer: the end is missing
};

class FeedParser {
 public:
  // `body` holds one story while it is read. onItem returns false to stop reading.
  typedef bool (*OnItem)(FeedItem& item, void* ctx);
  void begin(char* body, size_t bodyCap, OnItem onItem, void* ctx);
  bool feed(const uint8_t* data, size_t len);          // false = onItem asked to stop
  bool isFeed() const { return sawFeed; }              // was there an <rss>, <feed> or <rdf>?
  int count() const { return items; }

 private:
  enum Mode : uint8_t { TEXT, TAG, CDATA, SKIP };      // SKIP: comments and declarations
  enum Field : uint8_t { F_NONE, F_TITLE, F_AUTHOR, F_DATE, F_ID, F_SUMMARY, F_CONTENT };
  void put(char c);
  void putText(uint8_t c);
  void endTag();
  void openField(Field f, const char* name);
  void closeField();
  void finishItem();

  OnItem cb; void* cbCtx;
  char* body; size_t cap;
  size_t contentLen, summaryLen;       // content fills body from the front; a summary is kept when there is none
  bool stopped, sawFeed, latin1, inItem, isCut;
  int items;
  Mode mode;
  Field field;
  char fieldTag[24];
  int fieldDepth;                      // same-named tags nested inside the field
  bool dateIsPublished;
  char tag[512]; size_t tagLen; char quote;
  int cdataEnd;
  char ent[12]; uint8_t entLen; bool inEnt;
  char small[256]; size_t smallLen;    // title, author, date and id are collected here
  FeedItem item;
};

// ---------- the feed list ----------
struct OpmlFeed { char section[32]; char title[48]; char url[256]; };
class OpmlParser {
 public:
  typedef void (*OnFeed)(const OpmlFeed& f, void* ctx);
  void begin(OnFeed onFeed, void* ctx);
  void feed(const uint8_t* data, size_t len);
 private:
  void endTag();
  OnFeed cb; void* cbCtx;
  bool inTag, inComment; char quote; int dashes;
  char tag[1024]; size_t tagLen;
  int depth, sectionDepth;
  char section[32];
};
