/*
  Duet — Today: a daily paper that downloads once and reads offline.

  Hold R on the Today card and Duet joins your Wi-Fi, reads the feeds listed in
  /today/feeds.opml, saves every new story to the book card and switches Wi-Fi off.
  Nothing here needs a server or a computer. Optionally it also fetches one encrypted
  page about your own day (docs/today.md).

  Uses the Inkplate's own Wi-Fi; the music board can stay off.
*/
#if ESP_ARDUINO_VERSION_MAJOR < 3
#error "Today needs a newer board package: update \"Soldered Inkplate Boards\" to 2.0 or later in Tools -> Board -> Boards Manager"
#endif
#include <WiFi.h>
#include <NetworkClientSecure.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <time.h>
#include <sys/time.h>
#include "Fonts/Fraunces19pt7b.h"
#include "Fonts/Fraunces16pt7b.h"

// Secure connections need more than the usual 8 KB. Keep this line out of duet-reader.ino: it
// hides a function, and Arduino puts its automatic prototypes in front of the first function
// it finds, which would then be before the types they mention.
SET_LOOP_TASK_STACK_SIZE(16 * 1024);

const GFXfont* HEADLINE = &Fraunces19pt7b;
const GFXfont* SECTION = &Fraunces16pt7b;

// The certificates every browser trusts, built into the ESP32 core
extern const uint8_t caBundleStart[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t caBundleEnd[] asm("_binary_x509_crt_bundle_end");

RTC_DATA_ATTR TodayPlace todaySaved = {};              // where you were, kept through sleep

PaperHead paper = {};
bool paperLooked = false, paperOk = false;             // header read? is there an edition?
Story* stories = nullptr;
int16_t* storyOrder = nullptr;                         // stories by section, newest first
int sectionFirst[TODAY_MAX_SECTIONS + 1];

char* dayRaw = nullptr;                                // the unlocked page about your day
char* dayText = nullptr;
char dayHeadline[200], dayDate[48];
const char* dayWhen[4]; const char* dayDoes[4]; int dayActs = 0;
const char* dayArt[80]; int dayArts = 0;
DayBlock dayBlocks[80]; int dayBlockCount = 0;
int dayPages = 0;

TodayView tdView = TV_CONTENTS;
int tdDayPage = 0, tdSection = 0, tdSel = 0, tdStory = -1, tdPage = 0, tdContents = 0;
uint32_t tdPages[TODAY_MAX_PAGES + 1]; int tdPageCount = 0, tdTextTop = 0;
SdFile tdFile;

// =====================================================================
// Clock and small helpers
// =====================================================================
bool clockSet() { return (uint32_t)time(nullptr) > TODAY_CLOCK_OK; }

int32_t localDay(time_t t) {
  struct tm d;
  localtime_r(&t, &d);
  return (d.tm_year + 1900) * 10000 + (d.tm_mon + 1) * 100 + d.tm_mday;
}
int32_t todayNumber() { return clockSet() ? localDay(time(nullptr)) : 0; }

// yyyymmdd -> days since 1970, to compare dates
int32_t dayCount(int32_t ymd) {
  char s[16];
  snprintf(s, sizeof(s), "%04d-%02d-%02d", (int)(ymd / 10000), (int)(ymd / 100 % 100), (int)(ymd % 100));
  return todayParseDate(s) / 86400;
}

int todayRandom(void*, unsigned char* out, size_t len) { esp_fill_random(out, len); return 0; }

void clockText(uint32_t t, const char* fmt, char* out, size_t cap) {
  time_t tt = t;
  struct tm d;
  localtime_r(&tt, &d);
  strftime(out, cap, fmt, &d);
}
void timeText(uint32_t t, char* out, size_t cap) {      // "7:32 AM"
  clockText(t, "%I:%M %p", out, cap);
  if (out[0] == '0') memmove(out, out + 1, strlen(out));
}
void dateText(uint32_t t, char* out, size_t cap) {      // "Dec 4"
  char d[8];
  clockText(t, "%b ", out, cap);
  clockText(t, "%d", d, sizeof(d));
  strncat(out, d[0] == '0' ? d + 1 : d, cap - strlen(out) - 1);
}

bool readWholeFile(const char* path, char* out, size_t cap, size_t* len) {
  SdFile f;
  if (!f.open(path, O_RDONLY)) return false;
  int n = f.read(out, cap - 1);
  f.close();
  if (n < 0) return false;
  out[n] = 0;
  if (len) *len = n;
  return true;
}

void writeWholeFile(const char* path, const char* text) {
  SdFile f;
  if (!f.open(path, O_WRONLY | O_CREAT | O_TRUNC)) return;
  f.write((const uint8_t*)text, strlen(text));
  f.close();
}

// =====================================================================
// Setup file, Wi-Fi password and Duet's own key
// =====================================================================
const char TODAY_TEMPLATE[] =
  "# Duet - Today\n"
  "# Fill in your Wi-Fi (2.4 GHz) and put your feed list next to this file as feeds.opml.\n"
  "# After the first download the password is kept inside Duet and taken out of this file.\n"
  "wifi =\n"
  "password =\n"
  "\n"
  "# Your time zone, as a POSIX TZ string (this one is US Central)\n"
  "zone = CST6CDT,M3.2.0,M11.1.0\n"
  "\n"
  "# The most stories to take from one feed\n"
  "per feed = 15\n"
  "\n"
  "# Optional: the address of an encrypted page about your own day\n"
  "day =\n";

// "key = value" -> value, or nullptr if the line is something else
char* settingValue(char* line, const char* key) {
  while (*line == ' ' || *line == '\t') line++;
  size_t n = strlen(key);
  if (strncasecmp(line, key, n) != 0) return nullptr;
  char* p = line + n;
  while (*p == ' ' || *p == '\t') p++;
  if (*p != '=') return nullptr;
  p++;
  while (*p == ' ' || *p == '\t') p++;
  char* e = p + strlen(p);
  while (e > p && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) *--e = 0;
  return p;
}

bool loadTodayConfig(TodayConfig& c) {
  memset(&c, 0, sizeof(c));
  strcpy(c.zone, "CST6CDT,M3.2.0,M11.1.0");
  c.perFeed = 15;
  static char data[2048];
  if (!readWholeFile(TODAY_SETUP, data, sizeof(data), nullptr)) return false;
  char* start = data;
  if (strncmp(data, "\xEF\xBB\xBF", 3) == 0) start += 3;
  for (char* line = strtok(start, "\n"); line; line = strtok(nullptr, "\n")) {
    char* v;
    if ((v = settingValue(line, "wifi"))) strncpy(c.ssid, v, sizeof(c.ssid) - 1);
    else if ((v = settingValue(line, "password"))) strncpy(c.pass, v, sizeof(c.pass) - 1);
    else if ((v = settingValue(line, "zone"))) { if (v[0]) { strncpy(c.zone, v, sizeof(c.zone) - 1); c.zone[sizeof(c.zone) - 1] = 0; } }
    else if ((v = settingValue(line, "day"))) strncpy(c.dayUrl, v, sizeof(c.dayUrl) - 1);
    else if ((v = settingValue(line, "per feed"))) { int n = atoi(v); if (n > 0 && n <= 100) c.perFeed = n; }
  }
  if (!c.pass[0] && c.ssid[0]) {                       // already moved inside Duet
    Preferences p;
    if (p.begin("duet-today", true)) {
      if (p.getString("ssid", "") == c.ssid) strncpy(c.pass, p.getString("pass", "").c_str(), sizeof(c.pass) - 1);
      p.end();
    }
  }
  return c.ssid[0] != 0;
}

// The password worked: keep it in the Inkplate's memory and take it off the card
void movePasswordInside(const TodayConfig& c) {
  static char data[2048], out[2100];
  if (!c.pass[0] || !readWholeFile(TODAY_SETUP, data, sizeof(data), nullptr)) return;
  size_t o = 0;
  bool found = false;
  for (char* p = data; *p;) {
    char* nl = strchr(p, '\n');
    size_t n = nl ? (size_t)(nl - p) + 1 : strlen(p);
    char line[160];
    size_t m = n < sizeof(line) - 1 ? n : sizeof(line) - 1;
    memcpy(line, p, m); line[m] = 0;
    if (char* e = strchr(line, '\n')) *e = 0;
    char* v = settingValue(line, "password");
    if (v && v[0]) { memcpy(out + o, "password =\n", 11); o += 11; found = true; }
    else { memcpy(out + o, p, n); o += n; }
    p += n;
  }
  out[o] = 0;
  if (!found) return;
  Preferences pr;
  if (!pr.begin("duet-today", false)) return;
  bool kept = pr.putString("ssid", c.ssid) && pr.putString("pass", c.pass) && pr.getString("pass", "") == c.pass;
  pr.end();
  if (kept) writeWholeFile(TODAY_SETUP, out);
}

// The key that unlocks "your day". Made once, kept in the Inkplate's memory.
bool todayPrivateKey(uint8_t priv[32]) {
  Preferences p;
  if (!p.begin("duet-today", false)) return false;
  bool ok = p.getBytes("priv", priv, 32) == 32;
  if (!ok) {
    uint8_t pub[32];
    ok = sealMakeKey(priv, pub, todayRandom) && p.putBytes("priv", priv, 32) == 32;
  }
  p.end();
  return ok;
}

void writePublicKey() {                                // the half anyone may have
  uint8_t priv[32], pub[32];
  if (!todayPrivateKey(priv) || !sealPublicKey(priv, pub, todayRandom)) return;
  memset(priv, 0, sizeof(priv));
  char text[240];
  int o = snprintf(text, sizeof(text), "Duet's public key. It can only lock pages for this Duet, not open them.\n");
  for (int k = 0; k < 32; k++) o += snprintf(text + o, sizeof(text) - o, "%02x", pub[k]);
  snprintf(text + o, sizeof(text) - o, "\n");
  writeWholeFile(TODAY_KEY, text);
}

void ensureTodayFiles() {
  SdFat& sd = display.getSdFat();
  if (!sd.exists(TODAY_DIR)) sd.mkdir(TODAY_DIR);
  if (!sd.exists(PAPER_DIR)) sd.mkdir(PAPER_DIR);
  if (!sd.exists(TODAY_SETUP)) writeWholeFile(TODAY_SETUP, TODAY_TEMPLATE);
  if (!sd.exists(TODAY_KEY)) writePublicKey();
}

// =====================================================================
// The download screen
// =====================================================================
void checkBox(int x, int y, uint8_t state) {           // 0 = waiting, 1 = done, 2 = under way
  boxOutline(x, y, 26, 26, 3, BLACK);
  if (state == 1) {
    display.fillRect(x, y, 26, 26, BLACK);
    thickLine(x + 6, y + 13, x + 11, y + 18, 3, WHITE);
    thickLine(x + 11, y + 18, x + 19, y + 7, 3, WHITE);
  }
  if (state == 2) display.fillTriangle(x, y, x, y + 25, x + 25, y + 25, BLACK);
}

void drawTodayProgress(const TodayProgress& p, bool full) {
  display.clearDisplay();
  drawTopBar("Today", "Wi-Fi on");
  drawText(HEADLINE, 32, 110, "Getting today's paper");
  int w = display.width() - 64;
  boxOutline(32, 136, w, 18, 2, BLACK);
  if (p.feeds) display.fillRect(32, 136, w * p.tried / p.feeds, 18, BLACK);
  char t[48];
  if (p.feeds && !p.step) snprintf(t, sizeof(t), "%d of %d feeds", p.tried, p.feeds);
  else snprintf(t, sizeof(t), "%s", p.step ? p.step : "");
  drawText(UI, 32, 182, t);
  int y = 206;
  int rows = p.sections + (p.hasDay ? 1 : 0);
  int rowH = rows > 8 ? 40 : 54;
  if (p.hasDay) {
    checkBox(32, y + (rowH - 26) / 2, p.dayState == 1 ? 1 : 0);
    drawText(MENU_BOLD, 74, y + rowH / 2 + 8, "Your day");
    drawTextRight(UI, 32 + w, y + rowH / 2 + 6, p.dayState == 1 ? "saved" : p.dayState == 2 ? "not ready yet" : "");
    y += rowH;
    display.drawFastHLine(32, y - 1, w, BLACK);
  }
  for (int k = 0; k < p.sections; k++) {
    checkBox(32, y + (rowH - 26) / 2, p.done[k] >= p.total[k] ? 1 : p.done[k] ? 2 : 0);
    drawFitted(MENU_BOLD, 74, y + rowH / 2 + 8, w - 150, p.names[k]);
    snprintf(t, sizeof(t), "%d of %d", p.done[k], p.total[k]);
    drawTextRight(UI, 32 + w, y + rowH / 2 + 6, t);
    y += rowH;
    display.drawFastHLine(32, y - 1, w, BLACK);
  }
  drawText(UI, 32, 712, "Wi-Fi turns itself off when this finishes.");
  drawHints("hold [L] stop", "", "");
  if (full || screenFresh) { display.display(); screenFresh = false; }
  else display.partialUpdate();
}

// =====================================================================
// Downloading
// =====================================================================
bool todayStop = false;
// True once L has been held down. The keys can only be read between pieces of a download.
bool todayCancelled() {
  static uint32_t lastLook = 0, downSince = 0;
  uint32_t now = millis();
  if (todayStop) return true;
  if (now - lastLook < 120) return false;
  lastLook = now;
  lastActivity = now;
  if (!readButton(BTN_BACK)) downSince = 0;
  else if (!downSince) downSince = now | 1;
  else if (now - downSince >= 400) todayStop = true;
  return todayStop;
}

class TodaySink : public Stream {                      // where HTTPClient puts what it reads
 public:
  typedef bool (*OnData)(const uint8_t* data, size_t len, void* ctx);
  TodaySink(OnData f, void* c, uint32_t cap) : onData(f), ctx(c), limit(cap) {}
  size_t write(const uint8_t* b, size_t n) override {
    if (finished) return 0;
    total += n;
    if (total > limit) { tooBig = finished = true; return 0; }
    if (todayCancelled() || !onData(b, n, ctx)) { finished = true; return 0; }
    return n;
  }
  size_t write(uint8_t c) override { return write(&c, 1); }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
  OnData onData; void* ctx;
  uint32_t limit, total = 0;
  bool finished = false, tooBig = false;               // finished: we had enough, not an error
};

NetworkClientSecure* todayTls = nullptr;
NetworkClient* todayPlain = nullptr;

// GETs `url`, following redirects (also from http to https). 200 = all read, else an
// HTTP status, or a negative HTTPClient error.
int todayGet(const char* url, TodaySink& sink) {
  String at = url;
  for (int hop = 0; hop < 6; hop++) {
    bool secure = at.startsWith("https://");
    HTTPClient http;
    http.setReuse(false);
    http.setConnectTimeout(8000);
    http.setTimeout(10000);
    http.setUserAgent(String("Duet/") + DUET_VERSION + " (+https://github.com/mmassie/duet-media-player)");
    const char* keep[] = {"Date"};
    http.collectHeaders(keep, 1);
    if (!(secure ? http.begin(*todayTls, at) : http.begin(*todayPlain, at))) return -1;
    http.addHeader("Accept", "application/rss+xml, application/atom+xml, application/xml;q=0.9, */*;q=0.5");
    int code = http.GET();
    if (code > 0 && !clockSet()) {                     // no time server answered: any web server knows the time
      uint32_t t = todayParseDate(http.header("Date").c_str());
      if (t > TODAY_CLOCK_OK) { struct timeval tv = {(time_t)t, 0}; settimeofday(&tv, nullptr); }
    }
    if (code == 301 || code == 302 || code == 303 || code == 307 || code == 308) {
      String to = http.getLocation();
      http.end();
      if (!to.length()) return code;
      if (to.startsWith("//")) to = String(secure ? "https:" : "http:") + to;
      else if (to.startsWith("/")) { int s = at.indexOf('/', secure ? 8 : 7); to = (s < 0 ? at : at.substring(0, s)) + to; }
      else if (!to.startsWith("http")) return code;
      if (secure && !to.startsWith("https://")) return -20;   // never step down from https
      at = to;
      if (todayCancelled()) return -21;
      continue;
    }
    if (code == 200) {
      int r = http.writeToStream(&sink);
      if (r < 0 && !sink.finished) code = r;
      if (sink.tooBig) code = -22;
    }
    http.end();
    return code;
  }
  return -23;
}

// ---------- your day ----------
struct DayDownload { uint8_t* buf; size_t len; };
bool onDayData(const uint8_t* d, size_t n, void* ctx) {
  DayDownload* b = (DayDownload*)ctx;
  if (b->len + n > TODAY_DAY_CAP) return false;
  memcpy(b->buf + b->len, d, n);
  b->len += n;
  return true;
}

// Unlocks the file into dayRaw/dayText. False if it isn't for this Duet or isn't for `day`.
bool unlockDay(uint8_t* box, size_t len, int32_t day) {
  uint8_t priv[32];
  if (!todayPrivateKey(priv)) return false;
  int n = sealOpen(box, len, priv, todayRandom);
  memset(priv, 0, sizeof(priv));
  if (n <= 0) return false;
  char* t = (char*)box + SEAL_HEADER;
  char* d = strstr(t, "date:");
  if (!d) return false;
  uint32_t when = todayParseDate(d + 5);
  char want[16];
  snprintf(want, sizeof(want), "%04d-%02d-%02d", (int)(day / 10000), (int)(day / 100 % 100), (int)(day % 100));
  return when && when / 86400 == todayParseDate(want) / 86400;
}

// ---------- one feed ----------
struct FeedJob {
  SdFile* out;
  Story* list; int count;
  SeenStory* seen; int seenCount;
  int32_t day; uint32_t now, oldest;
  int section, perFeed, taken, skipped, stale, undated;
  const char* feed;
  FeedParser* parser;
  uint32_t textEnd;
  bool cardFull, firstEver;
};

bool onFeedItem(FeedItem& it, void* ctx) {
  FeedJob* j = (FeedJob*)ctx;
  if (it.date && j->now && it.date + 7 * 86400u < j->now) return ++j->stale < 8;   // feeds run newest first: the rest is old too
  if (j->now && it.date > j->now + 86400) it.date = j->now;
  bool known = false;
  for (int k = 0; k < j->seenCount && !known; k++) if (j->seen[k].id == it.id) {
    if (j->seen[k].day != j->day) return true;         // it was in an earlier paper
    known = true;
  }
  if (!known && j->seenCount < TODAY_MAX_SEEN) { j->seen[j->seenCount].id = it.id; j->seen[j->seenCount++].day = j->day; }
  for (int k = 0; k < j->count; k++) if (j->list[k].id == it.id) return true;   // another feed had it
  // Left out today, but noted above, so it doesn't turn up tomorrow as if it were new
  if (it.date && it.date < j->oldest) return true;
  if (!it.date && j->firstEver && ++j->undated > 3) return true;
  if (j->taken >= j->perFeed || j->count >= TODAY_MAX_STORIES) { j->skipped++; return true; }

  Story& s = j->list[j->count];
  memset(&s, 0, sizeof(s));
  strncpy(s.title, it.title, sizeof(s.title) - 1);
  strncpy(s.feed, j->feed, sizeof(s.feed) - 1);
  if (strcasecmp(it.author, j->feed) != 0) strncpy(s.author, it.author, sizeof(s.author) - 1);
  size_t o = 0;                                        // the preview: how it begins, on one line
  for (size_t k = 0; k < it.textLen && o < sizeof(s.preview) - 1; k++) {
    char c = it.text[k];
    if ((uint8_t)c < 0x20) c = ' ';
    if (c == ' ' && (o == 0 || s.preview[o - 1] == ' ')) continue;
    s.preview[o++] = c;
  }
  while (o && ((uint8_t)s.preview[o - 1] & 0xC0) == 0x80) o--;   // don't end inside a character
  if (o && (uint8_t)s.preview[o - 1] >= 0xC0) o--;
  s.preview[o] = 0;
  s.date = it.date; s.id = it.id; s.section = (uint8_t)j->section; s.cut = it.cut;
  s.off = j->textEnd;
  s.len = it.textLen;
  if (j->out->write((const uint8_t*)it.text, it.textLen) != it.textLen || j->out->write((const uint8_t*)"\n", 1) != 1) { j->cardFull = true; return false; }
  j->textEnd += it.textLen + 1;
  j->count++;
  j->taken++;
  return true;
}
bool onFeedData(const uint8_t* d, size_t n, void* ctx) { return ((FeedJob*)ctx)->parser->feed(d, n); }

// ---------- the feed list ----------
struct FeedList { OpmlFeed* feeds; int count; TodayProgress* prog; uint8_t* section; };
void onOpmlFeed(const OpmlFeed& f, void* ctx) {
  FeedList* l = (FeedList*)ctx;
  if (l->count >= TODAY_MAX_FEEDS) return;
  TodayProgress& p = *l->prog;
  int s = 0;
  while (s < p.sections && strcmp(p.names[s], f.section) != 0) s++;
  if (s == p.sections) {
    if (p.sections == TODAY_MAX_SECTIONS) s--;         // too many folders: the last one takes the rest
    else { strcpy(p.names[s], f.section); p.total[s] = p.done[s] = 0; p.sections++; }
  }
  p.total[s]++;
  l->section[l->count] = (uint8_t)s;
  l->feeds[l->count++] = f;
}

bool replaceFile(const char* from, const char* to) {
  SdFat& sd = display.getSdFat();
  if (sd.exists(to)) sd.remove(to);
  return sd.rename(from, to);
}

void wifiOff() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  delete todayTls; todayTls = nullptr;
  delete todayPlain; todayPlain = nullptr;
}

void todayMessage(const char* heading, const char* detail) {
  messageScreen(heading, detail);
  waitForKey();
  lastActivity = millis();
}

// Downloads a new paper. The old one stays until the new one is complete.
bool todayDownload() {
  ensureTodayFiles();
  TodayConfig cfg;
  bool haveWifi = loadTodayConfig(cfg);
  bool haveFeeds = display.getSdFat().exists(TODAY_FEEDS);
  if (!haveWifi || (!haveFeeds && !cfg.dayUrl[0])) { drawTodaySetup(haveWifi, haveFeeds); waitForKey(); lastActivity = millis(); return false; }
  setenv("TZ", cfg.zone, 1); tzset();

  static TodayProgress prog;
  memset(&prog, 0, sizeof(prog));
  prog.hasDay = cfg.dayUrl[0] != 0;

  // Big buffers live in the Inkplate's extra memory only while downloading
  OpmlFeed* feeds = (OpmlFeed*)ps_malloc(TODAY_MAX_FEEDS * sizeof(OpmlFeed));
  uint8_t* feedSection = (uint8_t*)ps_malloc(TODAY_MAX_FEEDS);
  Story* list = (Story*)ps_malloc(TODAY_MAX_STORIES * sizeof(Story));
  SeenStory* seen = (SeenStory*)ps_malloc(TODAY_MAX_SEEN * sizeof(SeenStory));
  char* body = (char*)ps_malloc(TODAY_BODY_CAP);
  uint8_t* box = (uint8_t*)ps_malloc(TODAY_DAY_CAP + 1);
  FeedParser* parser = new FeedParser();
  OpmlParser* opml = new OpmlParser();
  auto release = [&]() { free(feeds); free(feedSection); free(list); free(seen); free(body); free(box); delete parser; delete opml; };
  if (!feeds || !feedSection || !list || !seen || !body || !box) { release(); todayMessage("Not enough memory", "Turn Duet off and on, then try again"); return false; }

  FeedList fl = {feeds, 0, &prog, feedSection};
  SdFile f;
  if (f.open(TODAY_FEEDS, O_RDONLY)) {
    opml->begin(onOpmlFeed, &fl);
    int n;
    while ((n = f.read(buf, BUF_SIZE)) > 0) opml->feed(buf, n);
    f.close();
  }
  prog.feeds = fl.count;
  prog.step = "Joining Wi-Fi...";
  todayStop = false;
  drawTodayProgress(prog, true);

  // ---- Wi-Fi
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.begin(cfg.ssid, cfg.pass);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 25000 && !todayCancelled()) delay(50);
  if (WiFi.status() != WL_CONNECTED) {
    wifiOff();
    release();
    if (!todayStop) { char d[100]; snprintf(d, sizeof(d), "Couldn't join \"%s\". Check setup.txt on the book card.", cfg.ssid); todayMessage("No Wi-Fi", d); }
    return false;
  }
  movePasswordInside(cfg);
  todayTls = new NetworkClientSecure();
  todayTls->setCACertBundle(caBundleStart, caBundleEnd - caBundleStart);
  todayPlain = new NetworkClient();
  configTzTime(cfg.zone, "pool.ntp.org", "time.google.com");
  bool hadClock = clockSet();
  t0 = millis();
  while (!clockSet() && millis() - t0 < 8000 && !todayCancelled()) delay(50);
  if (hadClock) delay(300);                            // give a drifting clock its correction

  SdFile log;
  log.open(TODAY_LOG, O_WRONLY | O_CREAT | O_TRUNC);
  char line[160];
  auto note = [&](const char* s) { if (log.isOpen()) log.write((const uint8_t*)s, strlen(s)); };

  // ---- your day
  const char* newDay = "/today/.paper/day.new";
  bool gotDay = false;
  if (prog.hasDay && !todayCancelled()) {
    prog.step = "Your day...";
    DayDownload d = {box, 0};
    TodaySink sink(onDayData, &d, TODAY_DAY_CAP);
    int code = todayGet(cfg.dayUrl, sink);
    const char* why = "saved";
    if (code != 200 || sink.finished) why = "couldn't be downloaded";
    else {
      SdFile o;
      bool wrote = o.open(newDay, O_WRONLY | O_CREAT | O_TRUNC) && o.write(box, d.len) == d.len;   // still encrypted
      o.close();
      if (!wrote) why = "couldn't be written to the card";
      else if (!unlockDay(box, d.len, todayNumber())) why = "isn't today's, or was locked for a different Duet";
      else gotDay = true;
    }
    memset(box, 0, TODAY_DAY_CAP);
    prog.dayState = gotDay ? 1 : 2;
    snprintf(line, sizeof(line), "Your day: %s (%d)\r\n", why, code);
    note(line);
  }

  // ---- the feeds
  const char* newText = "/today/.paper/stories.new";
  FeedJob job = {};
  size_t seenBytes = 0;
  job.seen = seen;
  job.firstEver = !readWholeFile(PAPER_SEEN, (char*)seen, TODAY_MAX_SEEN * sizeof(SeenStory), &seenBytes);
  job.now = clockSet() ? (uint32_t)time(nullptr) : 0;
  job.day = todayNumber();
  int kept = 0;
  int32_t dayNow = job.day ? dayCount(job.day) : 0;
  for (size_t k = 0; k < seenBytes / sizeof(SeenStory); k++)   // forget stories too old to come back
    if (!job.day || dayNow - dayCount(seen[k].day) <= 14) seen[kept++] = seen[k];
  job.seenCount = kept;
  job.oldest = job.day && job.firstEver ? job.now - 2 * 86400u : 0;   // the first paper: two days' worth
  job.list = list; job.parser = parser; job.perFeed = cfg.perFeed;
  SdFile text;
  job.out = &text;
  int failed = 0;
  bool textOk = text.open(newText, O_WRONLY | O_CREAT | O_TRUNC);
  uint32_t drawnAt = 0;
  prog.step = nullptr;
  for (int k = 0; textOk && k < fl.count && !todayCancelled() && !job.cardFull; k++) {
    int s = feedSection[k];
    if (!drawnAt || millis() - drawnAt > 4000) { drawTodayProgress(prog, false); drawnAt = millis(); }
    job.section = s; job.feed = feeds[k].title;
    job.taken = job.skipped = job.stale = job.undated = 0;
    parser->begin(body, TODAY_BODY_CAP, onFeedItem, &job);
    TodaySink sink(onFeedData, &job, TODAY_FEED_CAP);
    int code = todayGet(feeds[k].url, sink);
    bool ok = code == 200 && parser->isFeed();
    if (todayStop) break;
    if (!ok) failed++;
    if (ok && job.skipped) snprintf(line, sizeof(line), "OK      %3d new   %s (%d more left out)\r\n", job.taken, feeds[k].title, job.skipped);
    else if (ok) snprintf(line, sizeof(line), "OK      %3d new   %s\r\n", job.taken, feeds[k].title);
    else if (code == 200) snprintf(line, sizeof(line), "FAILED  not a feed   %s   %s\r\n", feeds[k].title, feeds[k].url);
    else snprintf(line, sizeof(line), "FAILED  %d   %s   %s\r\n", code, feeds[k].title, feeds[k].url);
    line[sizeof(line) - 2] = '\n';
    note(line);
    prog.done[s]++; prog.tried++;
  }
  if (textOk) text.close();
  bool stopped = todayStop, cardFull = job.cardFull || !textOk;
  wifiOff();

  // ---- keep it
  bool ok = !stopped && !cardFull && (job.count > 0 || gotDay);
  if (ok) {
    PaperHead h = {};
    h.magic = PAPER_MAGIC; h.storySize = sizeof(Story);
    h.savedAt = clockSet() ? (uint32_t)time(nullptr) : 0;
    h.day = todayNumber();
    h.stories = job.count; h.sections = prog.sections; h.feeds = fl.count; h.failed = failed;
    memcpy(h.names, prog.names, sizeof(h.names));
    const char* newIndex = "/today/.paper/index.new";
    SdFile o;
    size_t bytes = job.count * sizeof(Story);
    ok = o.open(newIndex, O_WRONLY | O_CREAT | O_TRUNC) && o.write((const uint8_t*)&h, sizeof(h)) == sizeof(h) &&
         (!bytes || o.write((const uint8_t*)list, bytes) == bytes);
    o.close();
    if (ok) {
      display.getSdFat().remove(PAPER_INDEX);          // last in, first out: an index always has its text
      ok = replaceFile(newText, PAPER_TEXT);
      if (gotDay) replaceFile(newDay, PAPER_DAY); else display.getSdFat().remove(PAPER_DAY);
      ok = ok && replaceFile(newIndex, PAPER_INDEX);
      if (job.day && o.open(PAPER_SEEN, O_WRONLY | O_CREAT | O_TRUNC)) { o.write((const uint8_t*)seen, job.seenCount * sizeof(SeenStory)); o.close(); }
    } else cardFull = true;
  }
  snprintf(line, sizeof(line), "%d stories from %d feeds, %d failed\r\n", job.count, fl.count, failed);
  note(line);
  log.close();
  int count = job.count;
  release();
  forgetPaper();
  musicSeenAt = lastActivity = millis();
  if (ok || stopped) return ok;
  if (cardFull) todayMessage("Can't write to the card", "Is the book card full or locked?");
  else if (failed == fl.count) todayMessage("Nothing came through", "Wi-Fi is on, but no feed answered. See /today/log.txt");
  else if (count == 0) todayMessage("Nothing new", "No feed has a story you haven't already had.");
  return false;
}

void drawTodaySetup(bool haveWifi, bool haveFeeds) {
  display.clearDisplay();
  drawTopBar("Today", " ");
  drawText(HEADLINE, 32, 110, "Set up Today");
  drawTodayText(UI, "A daily paper from your own feeds. Duet downloads it over Wi-Fi, then you read it offline.", 32, 146, display.width() - 64, 3, true);
  const char* steps[4] = {
    "Put the book card in your computer and open its \"today\" folder.",
    "Open setup.txt and fill in your Wi-Fi name and password.",
    "Save your feed list in the same folder as feeds.opml. Feedly and most readers can export one.",
    "Put the card back and open Today again."};
  int y = 226;
  for (int k = 0; k < 4; k++) {
    if ((k == 1 && haveWifi) || (k == 2 && haveFeeds)) checkBox(32, y - 20, 1);
    else { char n[2] = {(char)('1' + k), 0}; drawText(MENU_BOLD, 36, y, n); }
    y += 29 * drawTodayText(MENU, steps[k], 74, y, display.width() - 106, 4, true) + 22;
  }
  drawHints("Press a page key to continue", "", "");
  display.display();
  screenFresh = false;
}

// =====================================================================
// The saved paper
// =====================================================================
void forgetPaper() {
  if (tdFile.isOpen()) tdFile.close();
  free(stories); stories = nullptr;
  free(storyOrder); storyOrder = nullptr;
  if (dayRaw) { memset(dayRaw, 0, TODAY_DAY_CAP); free(dayRaw); dayRaw = nullptr; }
  dayPages = dayBlockCount = dayActs = dayArts = 0;
  paperLooked = paperOk = false;
  tdStory = -1;
}

bool lookAtPaper() {                                   // only the first few hundred bytes: Home asks for this
  if (paperLooked) return paperOk;
  paperLooked = true;
  paperOk = false;
  SdFile f;
  if (!f.open(PAPER_INDEX, O_RDONLY)) return false;
  paperOk = f.read(&paper, sizeof(paper)) == (int)sizeof(paper) && paper.magic == PAPER_MAGIC && paper.storySize == sizeof(Story) &&
            paper.stories <= TODAY_MAX_STORIES && paper.sections <= TODAY_MAX_SECTIONS;
  f.close();
  return paperOk;
}
bool paperIsToday() { return lookAtPaper() && (!clockSet() || paper.day == todayNumber()); }

void parseDay(char* t) {
  dayActs = dayArts = dayBlockCount = 0;
  dayHeadline[0] = dayDate[0] = 0;
  char* next;
  for (char* line = t; line && *line; line = next) {
    next = strchr(line, '\n');
    if (next) *next++ = 0;
    size_t n = strlen(line);
    if (n && line[n - 1] == '\r') line[--n] = 0;
    while (*line == ' ') line++;
    if (!*line) continue;
    char* v;
    if (strncmp(line, "date:", 5) == 0) {
      time_t d = todayParseDate(line + 5) + 43200;
      struct tm g;
      gmtime_r(&d, &g);
      strftime(dayDate, sizeof(dayDate), "%A, %B %d, %Y", &g);
    }
    else if (strncmp(line, "headline:", 9) == 0) { v = line + 9; while (*v == ' ') v++; strncpy(dayHeadline, v, sizeof(dayHeadline) - 1); }
    else if (strncmp(line, "when:", 5) == 0) {
      v = line + 5; while (*v == ' ') v++;
      char* bar = strchr(v, '|');
      if (bar && dayActs < 4) { *bar = 0; char* does = bar + 1; while (*does == ' ') does++; dayWhen[dayActs] = v; dayDoes[dayActs++] = does; }
    }
    else if (strncmp(line, "art:", 4) == 0) { if (dayArts < 80) dayArt[dayArts++] = line + 4; }
    else if (dayBlockCount < 80) {
      DayBlock& b = dayBlocks[dayBlockCount++];
      if (strncmp(line, "## ", 3) == 0) { b.type = DB_TITLE; b.text = line + 3; }
      else if (strncmp(line, "# ", 2) == 0) { b.type = DB_SECTION; b.text = line + 2; }
      else if (strncmp(line, "+ ", 2) == 0) { b.type = DB_NOTE; b.text = line; }
      else { b.type = DB_TEXT; b.text = line; }
    }
  }
}

bool loadPaper() {
  if (stories) return true;
  if (!lookAtPaper()) return false;
  stories = (Story*)ps_malloc((paper.stories + 1) * sizeof(Story));
  storyOrder = (int16_t*)ps_malloc((paper.stories + 1) * sizeof(int16_t));
  if (!stories || !storyOrder) { forgetPaper(); return false; }
  SdFile f;
  int bytes = paper.stories * sizeof(Story);
  bool ok = f.open(PAPER_INDEX, O_RDONLY) && f.seekSet(sizeof(PaperHead)) && (!bytes || f.read(stories, bytes) == bytes);
  f.close();
  ok = ok && tdFile.open(PAPER_TEXT, O_RDONLY);
  if (!ok) { forgetPaper(); paperLooked = true; return false; }

  // Sections in feed-list order, empty ones left out; newest story first
  int n = 0, used = 0;
  for (int s = 0; s < paper.sections; s++) {
    int first = n;
    for (int k = 0; k < paper.stories; k++) if (stories[k].section == s) {
      int at = n++;
      while (at > first && stories[storyOrder[at - 1]].date < stories[k].date) { storyOrder[at] = storyOrder[at - 1]; at--; }
      storyOrder[at] = k;
    }
    if (n > first) { sectionFirst[used] = first; if (used != s) strcpy(paper.names[used], paper.names[s]); used++; }
  }
  paper.sections = used;
  sectionFirst[used] = n;

  size_t len = 0;
  dayRaw = (char*)ps_malloc(TODAY_DAY_CAP + 1);
  if (dayRaw && readWholeFile(PAPER_DAY, dayRaw, TODAY_DAY_CAP + 1, &len) && unlockDay((uint8_t*)dayRaw, len, paper.day)) {
    dayText = dayRaw + SEAL_HEADER;
    parseDay(dayText);
    dayPages = 1;
    layoutDay(-1, false);                              // counts the pages
  }
  return true;
}

int sectionCount(int s) { return sectionFirst[s + 1] - sectionFirst[s]; }
int paperPages() { return dayPages + 1 + paper.sections; }

// =====================================================================
// Drawing
// =====================================================================
// Wraps text of any length. Returns the number of lines; draws them if `draw`.
int drawTodayText(const GFXfont* f, const char* s, int x, int y, int maxW, int maxLines, bool draw) {
  static char clean[2400];
  asciiClean(s, clean, sizeof(clean));
  if (draw) display.setFont(f);
  int lines = 0;
  const char* p = clean;
  while (true) {
    while (*p == ' ') p++;
    if (!*p || lines >= maxLines) return lines;
    const char* end = p; const char* brk = nullptr;
    int w = 0;
    while (*end) {
      int a = glyphAdvance(f, *end);
      if (*end == ' ') brk = end;
      if (w + a > maxW && end > p) break;
      w += a; end++;
    }
    bool more = *end != 0;
    if (more && brk && brk > p) end = brk;
    char line[160];
    size_t n = end - p; if (n > sizeof(line) - 4) n = sizeof(line) - 4;
    memcpy(line, p, n); line[n] = 0;
    while (*end == ' ') end++;
    if (more && *end && lines == maxLines - 1) {       // no room for the rest
      while (n && (textWidth(f, line) + 3 * glyphAdvance(f, '.') > maxW || line[n - 1] == ' ')) line[--n] = 0;
      strcat(line, "...");
    }
    if (draw) { display.setCursor(x, y); display.print(line); }
    y += f->yAdvance;
    lines++;
    p = end;
  }
}

void iconPaper(int x, int y, uint16_t c, uint16_t bg) {   // 48 x 40 newspaper
  boxOutline(x + 8, y + 8, 40, 32, 3, c);
  display.fillRect(x, y, 40, 40, bg);
  boxOutline(x, y, 40, 40, 3, c);
  display.fillRect(x + 7, y + 8, 26, 4, c);
  boxOutline(x + 21, y + 17, 12, 15, 3, c);
  for (int k = 0; k < 3; k++) display.fillRect(x + 7, y + 17 + k * 6, 11, 3, c);
}

void drawArt(int x, int y) {                           // "art: x,y x,y ..." lines, one per stroke
  for (int k = 0; k < dayArts; k++) {
    const char* p = dayArt[k];
    int px = 0, py = 0, ax, ay, n;
    bool first = true;
    while (sscanf(p, " %d,%d%n", &ax, &ay, &n) == 2) {
      if (!first) thickLine(x + px, y + py, x + ax, y + ay, 3, BLACK);
      px = ax; py = ay; first = false;
      p += n;
    }
  }
}
int artHeight() {
  int h = 0;
  for (int k = 0; k < dayArts; k++) {
    const char* p = dayArt[k]; int ax, ay, n;
    while (sscanf(p, " %d,%d%n", &ax, &ay, &n) == 2) { if (ay > h) h = ay; p += n; }
  }
  return dayArts ? h + 4 : 0;
}

void drawFrontPage() {
  const int x = 32, w = display.width() - 64, bottom = 738;
  drawText(UI, x, 72, dayDate);
  int y = 114;
  y += HEADLINE->yAdvance * drawTodayText(HEADLINE, dayHeadline, x, y, w, 4, true) - 22;
  const int whenW = 124;
  const GFXfont* f = MENU; const GFXfont* fb = UI_BOLD;
  int art = artHeight(), need = 0;
  for (int pass = 0; pass < 3; pass++) {               // too much for one page? smaller type, then no drawing
    if (pass == 1) f = UI;
    if (pass == 2) art = 0;
    need = art ? art + 26 : 0;
    for (int k = 0; k < dayActs; k++) need += 24 + f->yAdvance * drawTodayText(f, dayDoes[k], 0, 0, w - whenW, 8, false);
    if (y + need <= bottom) break;
  }
  if (art) { drawArt(x, y); y += art + 22; }
  for (int k = 0; k < dayActs; k++) {
    display.drawFastHLine(x, y, w, BLACK);
    y += f->yAdvance + 4;
    drawTodayText(fb, dayWhen[k], x, y - 2, whenW - 10, 2, true);
    y += f->yAdvance * (drawTodayText(f, dayDoes[k], x + whenW, y, w - whenW, 8, true) - 1) + 20;
    if (y > bottom) break;
  }
}

// Lays out the sections after the front page and counts them. Draws only page `want`.
void layoutDay(int want, bool draw) {
  const int x = 32, w = display.width() - 64, top = 60, bottom = 738;
  int page = 0, y = bottom + 1, number = 0;            // the front page is 0; the first section opens page 1
  const GFXfont* f = MENU;                             // smaller for a section that would just spill over
  auto height = [&](int k) {
    const DayBlock& b = dayBlocks[k];
    switch (b.type) {
      case DB_SECTION: return 62;
      case DB_TITLE: return 18 + MENU_BOLD->yAdvance * drawTodayText(MENU_BOLD, b.text, 0, 0, w - 30, 3, false);
      case DB_TEXT: return 4 + f->yAdvance * drawTodayText(f, b.text, 0, 0, w - 30, 16, false);
      default: return 14 + UI->yAdvance * drawTodayText(UI, b.text, 0, 0, w - 30, 3, false);
    }
  };
  for (int k = 0; k < dayBlockCount; k++) {
    const DayBlock& b = dayBlocks[k];
    int need;                                          // what has to stay together
    if (b.type == DB_SECTION) {
      number = 0;
      for (int pass = 0; pass < 2; pass++) {
        f = pass ? UI : MENU;
        need = height(k);
        for (int j = k + 1; j < dayBlockCount && dayBlocks[j].type != DB_SECTION; j++) need += height(j);
        if (need <= bottom - top) break;
        if (pass) f = MENU;                            // too long either way: spread it over pages
      }
    } else need = height(k);
    if (b.type == DB_TITLE && k + 1 < dayBlockCount && dayBlocks[k + 1].type == DB_TEXT) need += height(k + 1);
    if (y + need > bottom && y > top) { page++; y = top; }
    bool on = draw && page == want;
    int h = height(k);
    if (b.type == DB_SECTION) {
      if (on && y > top) display.fillRect(x, y + 14, w, 2, BLACK);
      if (y > top) y += 16;
      if (on) drawText(SECTION, x, y + 42, b.text);
    } else if (b.type == DB_TITLE) {
      number++;
      if (on) {
        char n[12]; snprintf(n, sizeof(n), "%d", number);
        drawText(MENU, x, y + 34, n);
        drawTodayText(MENU_BOLD, b.text, x + 30, y + 34, w - 30, 3, true);
      }
    } else if (b.type == DB_TEXT) { if (on) drawTodayText(f, b.text, x + 30, y + (f == UI ? 19 : 24), w - 30, 16, true); }
    else if (on) drawTodayText(UI, b.text, x + 30, y + 28, w - 30, 3, true);
    y += h;
  }
  dayPages = 1 + page;
}

void drawContents() {
  const int x0 = 28, w = display.width() - 56, ROWS = 5, H = 116;
  char t[64];
  drawText(SECTION, 28, 92, "From your feeds");
  snprintf(t, sizeof(t), "%d of %d", dayPages + 1, paperPages());
  drawTextRight(UI, display.width() - 28, 92, t);
  display.fillRect(x0, 108, w, 2, BLACK);
  if (!paper.sections) drawText(MENU, 28, 160, "No new stories today.");
  int pages_ = paper.sections ? (paper.sections + ROWS - 1) / ROWS : 1;
  int page = tdContents >= paper.sections ? pages_ - 1 : tdContents / ROWS;
  int next = paper.sections ? 110 : 180;               // where the row after the sections goes
  for (int r = 0; r < ROWS; r++) {
    int s = page * ROWS + r;
    if (s >= paper.sections) break;
    const Story& top = stories[storyOrder[sectionFirst[s]]];
    int y = 110 + r * H;
    bool on = s == tdContents;
    uint16_t ink = on ? WHITE : BLACK;
    if (on) display.fillRect(x0, y, w, H - 2, BLACK);
    display.fillRect(x0, y + H - 2, w, 2, BLACK);
    display.setTextColor(ink);
    snprintf(t, sizeof(t), sectionCount(s) == 1 ? "%d story" : "%d stories", sectionCount(s));
    drawTextRight(UI, x0 + w - 42, y + 36, t);
    drawFitted(MENU_BOLD, x0 + 14, y + 37, w - 80 - textWidth(UI, t), paper.names[s]);
    drawFitted(MENU, x0 + 14, y + 70, w - 60, top.title);
    drawFitted(UI, x0 + 14, y + 98, w - 60, top.feed);
    iconChevron(x0 + w - 26, y + H / 2 - 12, 20, ink);
    next = y + H;
  }
  if (page == pages_ - 1) {                            // the last row fetches the paper again
    bool on = tdContents == paper.sections;
    if (on) display.fillRect(x0, next, w, 44, BLACK);
    display.setTextColor(on ? WHITE : BLACK);
    drawText(UI_BOLD, x0 + 14, next + 29, "Download again");
    if (paper.failed) { snprintf(t, sizeof(t), paper.failed == 1 ? "%d feed didn't answer" : "%d feeds didn't answer", paper.failed); drawTextRight(UI, x0 + w - 14, next + 29, t); }
    display.setTextColor(BLACK);
  } else pageIndicator(page, pages_, 722);
  drawHints("[L][R] move", "hold [R] open", dayPages ? "hold [L] front page" : "hold [L] home");
}

const int LIST_ROWS = 5;
void drawStoryList() {
  const int x0 = 28, w = display.width() - 56, H = 116;
  int n = sectionCount(tdSection);
  char t[96], d[16];
  snprintf(t, sizeof(t), "%d of %d", dayPages + 2 + tdSection, paperPages());
  drawTextRight(UI, display.width() - 28, 92, t);
  drawFitted(SECTION, 28, 92, w - 100, paper.names[tdSection]);
  display.fillRect(x0, 108, w, 2, BLACK);
  int page = tdSel >= n ? (n - 1) / LIST_ROWS : tdSel / LIST_ROWS;
  int y = 110;
  for (int r = 0; r < LIST_ROWS; r++) {
    int k = page * LIST_ROWS + r;
    if (k >= n) break;
    const Story& s = stories[storyOrder[sectionFirst[tdSection] + k]];
    bool on = k == tdSel;
    uint16_t ink = on ? WHITE : BLACK;
    if (on) display.fillRect(x0, y, w, H - 2, BLACK);
    display.fillRect(x0, y + H - 2, w, 2, BLACK);
    display.setTextColor(ink);
    int lines = drawTodayText(MENU_BOLD, s.title, x0 + 14, y + 27, w - 28, 2, true);
    if (s.preview[0]) drawTodayText(UI, s.preview, x0 + 14, y + 27 + lines * 29 - 6, w - 28, lines == 1 ? 2 : 1, true);
    if (s.date) dateText(s.date, d, sizeof(d)); else d[0] = 0;
    snprintf(t, sizeof(t), d[0] ? "%s  -  %s" : "%s", s.feed, d);
    drawFitted(UI_BOLD, x0 + 14, y + 102, w - 28, t);
    y += H;
  }
  if ((page + 1) * LIST_ROWS >= n) {                   // after the last story: on to the next section
    bool on = tdSel == n;
    uint16_t ink = on ? WHITE : BLACK;
    if (on) display.fillRect(x0, y, w, 44, BLACK);
    display.setTextColor(ink);
    if (tdSection + 1 < paper.sections) snprintf(t, sizeof(t), "Next: %s", paper.names[tdSection + 1]);
    else snprintf(t, sizeof(t), dayPages ? "Back to the front page" : "Back to the contents");
    drawFitted(UI_BOLD, x0 + 14, y + 29, w - 60, t);
    iconChevron(x0 + w - 26, y + 14, 16, ink);
  }
  display.setTextColor(BLACK);
  int pages_ = (n + LIST_ROWS - 1) / LIST_ROWS;
  if (pages_ > 1) snprintf(t, sizeof(t), "page %d/%d", page + 1, pages_); else t[0] = 0;
  drawHints("[L][R] move", t[0] ? t : "hold [R] open", t[0] ? "hold [R] open" : "hold [L] contents");
}

// ---------- one story ----------
void layoutFromStory(bool on, int top) {               // points layoutPage() at the story's text and back
  layFile = on ? &tdFile : &book;
  layEnd = on ? stories[tdStory].off + stories[tdStory].len : 0;
  layTop = on ? top : TOP;
  layFoot = on ? 68 : FOOTER_H;
}

int storyHeadHeight(const Story& s, bool draw) {       // returns where the text begins
  int y = 104;
  y += SECTION->yAdvance * drawTodayText(SECTION, s.title, MARGIN_X, y, display.width() - 2 * MARGIN_X, 5, draw) - 10;
  if (draw) {
    char t[128], d[16] = "";
    if (s.date) dateText(s.date, d, sizeof(d));
    snprintf(t, sizeof(t), "%s%s%s%s%s", s.author, s.author[0] ? "  -  " : "", s.feed, d[0] ? "  -  " : "", d);
    drawFitted(UI, MARGIN_X, y, display.width() - 2 * MARGIN_X, t);
  }
  return y + 14;
}

void openStory(int k, int page) {
  tdStory = k;
  tdPageCount = 0;
  const Story& s = stories[k];
  int top = storyHeadHeight(s, false);
  uint32_t at = s.off, end = s.off + s.len;
  while (tdPageCount < TODAY_MAX_PAGES) {              // where each page starts
    tdPages[tdPageCount++] = at;
    if (at >= end) break;
    layoutFromStory(true, tdPageCount == 1 ? top : TOP);
    uint32_t next = layoutPage(at, false);
    if (!lastLayoutHadText && tdPageCount > 1) { tdPageCount--; break; }
    if (next <= at || next >= end) break;
    at = next;
  }
  layoutFromStory(false, 0);
  tdPage = page < 0 ? tdPageCount - 1 : page < tdPageCount ? page : 0;
}

void drawStory() {
  const Story& s = stories[tdStory];
  int n = sectionCount(tdSection);
  char t[64];
  snprintf(t, sizeof(t), "%d of %d", tdSel + 1, n);
  drawTextRight(UI, display.width() - MARGIN_X, 30, t);
  drawFitted(UI, MARGIN_X, 30, 360, paper.names[tdSection]);
  display.fillRect(MARGIN_X, 43, display.width() - 2 * MARGIN_X, 2, BLACK);
  int top = tdPage == 0 ? storyHeadHeight(s, true) : TOP;
  if (s.len) {
    layoutFromStory(true, top);
    layoutPage(tdPages[tdPage], true);
    layoutFromStory(false, 0);
  } else if (tdPage == 0) drawText(MENU, MARGIN_X, top + 40, "This feed only sent the headline.");
  if (tdPageCount > 1) snprintf(t, sizeof(t), "page %d/%d", tdPage + 1, tdPageCount); else t[0] = 0;
  const char* next = tdPage + 1 < tdPageCount ? "next page [R]" : tdSel + 1 < n ? "next story [R]" : "back to list [R]";
  if (t[0]) drawHints("hold [L] list", t, next); else drawHints("hold [L] list", next, "");
}

void drawToday() {
  display.clearDisplay();
  display.setTextColor(BLACK);
  if (tdView == TV_STORY) { drawStory(); return; }
  char extra[48], c[16];
  if (paper.savedAt) {
    timeText(paper.savedAt, c, sizeof(c));
    if (paperIsToday()) snprintf(extra, sizeof(extra), "Saved %s", c);
    else { char d[16]; dateText(paper.savedAt, d, sizeof(d)); snprintf(extra, sizeof(extra), "From %s", d); }
  } else strcpy(extra, " ");
  drawTopBar("Today", extra);
  if (tdView == TV_CONTENTS) { drawContents(); return; }
  if (tdView == TV_LIST) { drawStoryList(); return; }
  if (tdDayPage == 0) drawFrontPage(); else layoutDay(tdDayPage, true);
  char t[24];
  snprintf(t, sizeof(t), "%d of %d", tdDayPage + 1, paperPages());
  if (tdDayPage == 0) drawHints("[L] home", "hold [R] download again", "next [R]");
  else drawHints("[L] back", t, "next [R]");
}

// What the Today card on Home says
void todaySubtitle(char* out, size_t cap) {
  char d[24] = "", t[16];
  if (clockSet()) {
    char day[16];
    clockText(time(nullptr), "%A, ", d, sizeof(d));
    dateText(time(nullptr), day, sizeof(day));
    strncat(d, day, sizeof(d) - strlen(d) - 1);
  }
  if (!lookAtPaper()) snprintf(out, cap, "%s%s", d, d[0] ? "  -  ready to download" : "Your feeds as a daily paper");
  else if (paperIsToday()) {
    if (paper.savedAt) { timeText(paper.savedAt, t, sizeof(t)); snprintf(out, cap, "%s  -  saved %s", d, t); }
    else snprintf(out, cap, "%d stories saved", paper.stories);
  }
  else snprintf(out, cap, "%s  -  ready to download", d);
}

// =====================================================================
// Getting around
// =====================================================================
void showPaper() {
  if (!loadPaper()) { gotoScreen(SCR_HOME); return; }
  tdDayPage = 0; tdContents = 0; tdSection = 0; tdSel = 0;
  tdView = dayPages ? TV_DAY : TV_CONTENTS;
  needFull = true;
  gotoScreen(SCR_TODAY);
}

void downloadAndShow() {
  bool ok = todayDownload();
  needFull = true;
  if (ok || lookAtPaper()) showPaper();                // no luck: the last paper is still there
  else gotoScreen(SCR_HOME);
}

void openToday() {                                     // from Home
  if (paperIsToday()) showPaper(); else downloadAndShow();
}

void openSection(int s) { tdSection = s; tdSel = 0; tdView = TV_LIST; needFull = dirty = true; }

void handleToday(DuetEvent ev) {
  int step = ev == EV_R ? 1 : ev == EV_L ? -1 : 0;
  if (!stories) { gotoScreen(SCR_HOME); return; }
  dirty = true;
  switch (tdView) {
    case TV_DAY:
      if (step > 0) { needFull = true; if (tdDayPage + 1 < dayPages) tdDayPage++; else { tdView = TV_CONTENTS; tdContents = 0; } }
      else if (step < 0) { if (tdDayPage > 0) { tdDayPage--; needFull = true; } else gotoScreen(SCR_HOME); }
      else if (ev == EV_HOLD_L) gotoScreen(SCR_HOME);
      else if (ev == EV_HOLD_R) { if (tdDayPage == 0) downloadAndShow(); else { tdView = TV_CONTENTS; needFull = true; } }
      break;

    case TV_CONTENTS:
      if (step < 0 && tdContents == 0 && dayPages) { tdView = TV_DAY; tdDayPage = dayPages - 1; needFull = true; }
      else if (step) moveSel(tdContents, step, 0, paper.sections);   // the row after the last section = download again
      else if (ev == EV_HOLD_R) { if (tdContents < paper.sections) openSection(tdContents); else downloadAndShow(); }
      else if (ev == EV_HOLD_L) { if (dayPages) { tdView = TV_DAY; tdDayPage = 0; needFull = true; } else gotoScreen(SCR_HOME); }
      break;

    case TV_LIST: {
      int n = sectionCount(tdSection);
      if (step) moveSel(tdSel, step, 0, n);            // n = the "Next" row
      else if (ev == EV_HOLD_L) { tdView = TV_CONTENTS; tdContents = tdSection; needFull = true; }
      else if (ev == EV_HOLD_R) {
        if (tdSel < n) { openStory(storyOrder[sectionFirst[tdSection] + tdSel], 0); tdView = TV_STORY; needFull = true; }
        else if (tdSection + 1 < paper.sections) openSection(tdSection + 1);
        else { tdContents = 0; tdDayPage = 0; tdView = dayPages ? TV_DAY : TV_CONTENTS; needFull = true; }
      }
      break;
    }

    case TV_STORY: {
      int n = sectionCount(tdSection);
      if (step > 0 && tdPage + 1 < tdPageCount) tdPage++;
      else if (step > 0 && tdSel + 1 < n) { tdSel++; openStory(storyOrder[sectionFirst[tdSection] + tdSel], 0); }
      else if (step < 0 && tdPage > 0) tdPage--;
      else if (step < 0 && tdSel > 0) { tdSel--; openStory(storyOrder[sectionFirst[tdSection] + tdSel], -1); }
      else if (step || ev == EV_HOLD_L) { if (step > 0) tdSel = n; tdView = TV_LIST; needFull = true; }
      else if (ev == EV_HOLD_R) gotoScreen(SCR_PLAYING);
      break;
    }
  }
}

// ---------- sleep and wake ----------
void rememberToday() {
  todaySaved.valid = screen == SCR_TODAY && stories;
  todaySaved.view = tdView; todaySaved.section = tdSection; todaySaved.dayPage = tdDayPage;
  todaySaved.sel = tdView == TV_CONTENTS ? tdContents : tdSel; todaySaved.page = tdPage; todaySaved.day = paper.day;
  if (tdFile.isOpen()) tdFile.close();
}

bool resumeToday() {                                   // true if it woke up in Today
  TodayPlace p = todaySaved;
  todaySaved.valid = 0;
  if (!p.valid || !loadPaper() || paper.day != p.day) return false;
  tdView = (TodayView)p.view; tdDayPage = p.dayPage; tdSection = p.section; tdContents = 0; tdSel = p.sel;
  if (tdView == TV_CONTENTS) { tdContents = p.sel <= paper.sections ? p.sel : 0; tdSel = 0; }
  if (tdView == TV_DAY && tdDayPage >= dayPages) tdView = TV_CONTENTS;
  if ((tdView == TV_LIST || tdView == TV_STORY) && (tdSection >= paper.sections || tdSel > sectionCount(tdSection))) tdView = TV_CONTENTS;
  if (tdView == TV_STORY) { if (tdSel < sectionCount(tdSection)) openStory(storyOrder[sectionFirst[tdSection] + tdSel], p.page); else tdView = TV_LIST; }
  return true;
}

void beginToday() {                                    // the clock keeps running in sleep; the time zone doesn't
  TodayConfig c;
  loadTodayConfig(c);
  setenv("TZ", c.zone, 1);
  tzset();
}
