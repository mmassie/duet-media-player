#include "today_feed.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>

// =====================================================================
// Characters
// =====================================================================
static int utf8Put(uint32_t cp, char* out) {
  if (cp < 0x80) { out[0] = (char)cp; return 1; }
  if (cp < 0x800) { out[0] = (char)(0xC0 | cp >> 6); out[1] = (char)(0x80 | (cp & 0x3F)); return 2; }
  if (cp < 0x10000) {
    out[0] = (char)(0xE0 | cp >> 12); out[1] = (char)(0x80 | ((cp >> 6) & 0x3F)); out[2] = (char)(0x80 | (cp & 0x3F));
    return 3;
  }
  out[0] = (char)(0xF0 | cp >> 18); out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
  out[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); out[3] = (char)(0x80 | (cp & 0x3F));
  return 4;
}

struct Named { const char* name; uint16_t cp; };
static const Named NAMED[] = {
  {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''}, {"nbsp", 0xA0},
  {"ndash", 0x2013}, {"mdash", 0x2014}, {"lsquo", 0x2018}, {"rsquo", 0x2019}, {"ldquo", 0x201C}, {"rdquo", 0x201D},
  {"sbquo", 0x201A}, {"bdquo", 0x201E}, {"hellip", 0x2026}, {"bull", 0x2022}, {"middot", 0xB7}, {"deg", 0xB0},
  {"times", 0xD7}, {"copy", 0xA9}, {"reg", 0xAE}, {"trade", 0x2122}, {"laquo", 0xAB}, {"raquo", 0xBB},
  {"eacute", 0xE9}, {"egrave", 0xE8}, {"ecirc", 0xEA}, {"euml", 0xEB}, {"aacute", 0xE1}, {"agrave", 0xE0},
  {"acirc", 0xE2}, {"auml", 0xE4}, {"aring", 0xE5}, {"ccedil", 0xE7}, {"iacute", 0xED}, {"icirc", 0xEE},
  {"iuml", 0xEF}, {"ntilde", 0xF1}, {"oacute", 0xF3}, {"ocirc", 0xF4}, {"ouml", 0xF6}, {"oslash", 0xF8},
  {"uacute", 0xFA}, {"ucirc", 0xFB}, {"uuml", 0xFC}, {"szlig", 0xDF}, {"Eacute", 0xC9}, {"Ouml", 0xD6},
  {"Uuml", 0xDC}, {"Auml", 0xC4}, {"pound", 0xA3}, {"euro", 0x20AC}, {"cent", 0xA2}, {"frac12", 0xBD},
  {"thinsp", 0x2009}, {"ensp", 0x2002}, {"emsp", 0x2003}, {"shy", 0xAD}, {"zwnj", 0x200C}, {"prime", 0x2032},
};

// 0x80-0x9F are curly quotes and dashes in Windows-1252, which old feeds often really use
static uint32_t cp1252(uint32_t c) {
  static const uint16_t W[32] = {0x20AC, 0, 0x201A, 0x192, 0x201E, 0x2026, 0x2020, 0x2021, 0x2C6, 0x2030, 0x160, 0x2039, 0x152, 0, 0x17D, 0,
                                 0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x2DC, 0x2122, 0x161, 0x203A, 0x153, 0, 0x17E, 0x178};
  return c >= 0x80 && c < 0xA0 ? W[c - 0x80] : c;
}

// Decodes the inside of "&...;". Returns bytes written to out (0 = not an entity we know).
static int decodeEntity(const char* e, char* out) {
  uint32_t cp = 0;
  if (e[0] == '#') {
    cp = (e[1] == 'x' || e[1] == 'X') ? strtoul(e + 2, nullptr, 16) : strtoul(e + 1, nullptr, 10);
    cp = cp1252(cp);                                   // Windows-1252 numbers seen in old feeds
    if (cp == 0 || cp > 0x10FFFF) return 0;
    if (cp < 0x20) cp = ' ';                           // never let a control character through
  } else {
    for (const Named& n : NAMED) if (strcmp(n.name, e) == 0) { cp = n.cp; break; }
    if (!cp) return 0;
  }
  return utf8Put(cp, out);
}

uint32_t todayHash(const char* s) {
  uint32_t h = 2166136261u;
  while (*s) { h ^= (uint8_t)*s++; h *= 16777619u; }
  return h ? h : 1;
}

// =====================================================================
// Dates
// =====================================================================
static uint32_t unixTime(int y, int mo, int d, int h, int mi, int s, int offsetMin) {
  if (y < 1990 || y > 2100 || mo < 1 || mo > 12 || d < 1 || d > 31) return 0;
  int yy = mo <= 2 ? y - 1 : y;                        // days from civil (Howard Hinnant)
  int era = yy / 400, yoe = yy - era * 400;
  int doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  int64_t days = (int64_t)era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
  return (uint32_t)(days * 86400 + h * 3600 + mi * 60 + s - offsetMin * 60);
}

static int zoneMinutes(const char* z) {
  while (*z == ' ') z++;
  if (*z == '+' || *z == '-') {
    int sign = *z == '-' ? -1 : 1, a = 0, n = 0;
    for (z++; *z && n < 4; z++) if (isdigit((unsigned char)*z)) { a = a * 10 + (*z - '0'); n++; } else if (*z != ':') break;
    return n == 4 ? sign * (a / 100 * 60 + a % 100) : sign * a * 60;
  }
  static const struct { const char* n; int m; } Z[] = {{"EST", -300}, {"EDT", -240}, {"CST", -360}, {"CDT", -300}, {"MST", -420}, {"MDT", -360}, {"PST", -480}, {"PDT", -420}};
  for (auto& k : Z) if (strncasecmp(z, k.n, 3) == 0) return k.m;
  return 0;                                            // GMT, UTC, Z
}

uint32_t todayParseDate(const char* s) {
  while (*s && isspace((unsigned char)*s)) s++;
  int y, mo, d, h = 0, mi = 0, sec = 0;
  if (isdigit((unsigned char)s[0]) && isdigit((unsigned char)s[1]) && isdigit((unsigned char)s[2]) && isdigit((unsigned char)s[3])) {
    if (sscanf(s, "%d-%d-%d%*1[T ]%d:%d:%d", &y, &mo, &d, &h, &mi, &sec) < 3) return 0;
    const char* t = strpbrk(s, "T ");
    const char* z = t ? strpbrk(t, "+-Zz") : nullptr;
    return unixTime(y, mo, d, h, mi, sec, z ? zoneMinutes(z) : 0);
  }
  const char* c = strchr(s, ',');
  if (c) s = c + 1;
  char mon[12] = "";
  int n = 0;
  if (sscanf(s, " %d%*[ -]%11[A-Za-z]%*[ -]%d %d:%d%n", &d, mon, &y, &h, &mi, &n) < 3) return 0;
  const char* rest = n ? s + n : "";
  if (*rest == ':') { sec = atoi(rest + 1); rest++; while (isdigit((unsigned char)*rest)) rest++; }
  static const char* const M = "janfebmaraprmayjunjulaugsepoctnovdec";
  char m3[4] = {(char)tolower(mon[0]), (char)tolower(mon[1]), (char)tolower(mon[2]), 0};
  const char* p = strlen(m3) == 3 ? strstr(M, m3) : nullptr;
  if (!p || (p - M) % 3) return 0;
  if (y < 100) y += 2000;
  return unixTime(y, (int)(p - M) / 3 + 1, d, h, mi, sec, zoneMinutes(rest));
}

// =====================================================================
// HTML -> text
// =====================================================================
static bool tagIs(const char* t, const char* list) {   // list: " p div li "
  char k[16];
  snprintf(k, sizeof(k), " %.12s ", t);
  return strstr(list, k) != nullptr;
}

size_t todayHtmlToText(char* s, size_t len) {
  // The output is never longer than the input: every mark written replaces a longer tag.
  size_t o = 0, i = 0;
  bool space = false, heading = false;
  int breaks = 0;                                      // blank lines owed before the next word
  char skipping[12] = "";                              // inside <script>, <style>...
  size_t paraStart = 0;
  auto endPara = [&]() {                               // WordPress adds a line about itself to every story
    if (o - paraStart > 20 && strncmp(s + paraStart, "The post ", 9) == 0) {
      s[o] = 0;                                        // safe: o <= i, and s[i] was already read
      if (strstr(s + paraStart, " appeared first on ")) o = paraStart;
    }
    if (o > 0) breaks = 2;
    space = false;
  };
  auto word = [&](char c) {
    if (breaks && o > 0) { while (o && (s[o - 1] == '\n' || s[o - 1] == ' ')) o--; if (o) { s[o++] = '\n'; s[o++] = '\n'; } }
    if (breaks || o == 0) { paraStart = o; if (heading) s[o++] = '\x01'; }
    else if (space) s[o++] = ' ';
    breaks = 0; space = false;
    s[o++] = c;
  };
  while (i < len) {
    char c = s[i];
    if (skipping[0] && !(c == '<' && i + 1 < len && s[i + 1] == '/')) { i++; continue; }   // code may hold a "<"
    if (c == '<' && i + 1 < len && (isalpha((unsigned char)s[i + 1]) || s[i + 1] == '/' || s[i + 1] == '!')) {
      if (strncmp(s + i, "<!--", 4) == 0) {
        const char* e = (const char*)memmem(s + i, len - i, "-->", 3);
        i = e ? (size_t)(e - s) + 3 : len;
        continue;
      }
      size_t j = i + 1; char q = 0;
      while (j < len && (q || s[j] != '>')) { if (q) { if (s[j] == q) q = 0; } else if (s[j] == '"' || s[j] == '\'') q = s[j]; j++; }
      if (j >= len && q) { j = i + 1; while (j < len && s[j] != '>') j++; }   // a stray quote mark: ignore it
      char t[12]; int n = 0; size_t k = i + 1;
      bool closing = s[k] == '/'; if (closing) k++;
      while (k < j && n < 11 && isalnum((unsigned char)s[k])) t[n++] = (char)tolower(s[k++]);
      t[n] = 0;
      i = j < len ? j + 1 : len;
      if (skipping[0]) { if (closing && strcmp(t, skipping) == 0) skipping[0] = 0; continue; }
      if (!closing && tagIs(t, " script style iframe svg noscript form button video audio ") && s[i - 2] != '/') { strcpy(skipping, t); continue; }
      if (tagIs(t, " h1 h2 h3 h4 h5 h6 ")) { endPara(); heading = !closing; }
      else if (tagIs(t, " p div li ul ol blockquote figure figcaption table tr section article header footer aside pre hr dl dt dd ")) {
        endPara();
        if (closing || t[0] != 'h') heading = false;
        if (!closing && strcmp(t, "li") == 0) { word('*'); space = true; }
      }
      else if (strcmp(t, "br") == 0) {                 // one <br> is a space, two are a new paragraph
        size_t m = i; while (m < len && isspace((unsigned char)s[m])) m++;
        if (len - m > 3 && strncasecmp(s + m, "<br", 3) == 0) endPara(); else space = true;
      }
      else if (tagIs(t, " td th ")) space = true;
      continue;
    }
    if (c == '&') {
      size_t j = i + 1;
      while (j < len && j - i < 11 && s[j] != ';' && s[j] != '&' && !isspace((unsigned char)s[j])) j++;
      if (j < len && s[j] == ';') {
        char e[12]; memcpy(e, s + i + 1, j - i - 1); e[j - i - 1] = 0;
        char u[4]; int n = decodeEntity(e, u);
        if (n) {
          i = j + 1;
          if (n == 2 && (uint8_t)u[0] == 0xC2 && (uint8_t)u[1] == 0xA0) { space = true; continue; }
          if (n == 1 && u[0] == ' ') { space = true; continue; }
          word(u[0]); for (int k = 1; k < n; k++) s[o++] = u[k];
          continue;
        }
      }
    }
    i++;
    if ((uint8_t)c <= 0x20) { space = true; continue; }
    word(c);
  }
  endPara();
  while (o && (s[o - 1] == '\n' || s[o - 1] == ' ')) o--;
  s[o] = 0;
  return o;
}

size_t todayOneLine(char* s) {
  size_t n = todayHtmlToText(s, strlen(s)), o = 0;
  for (size_t i = 0; i < n; i++) {
    char c = s[i];
    if ((uint8_t)c < 0x20) c = ' ';
    if (c == ' ' && (o == 0 || s[o - 1] == ' ')) continue;
    s[o++] = c;
  }
  while (o && s[o - 1] == ' ') o--;
  s[o] = 0;
  return o;
}

// =====================================================================
// RSS / Atom
// =====================================================================
void FeedParser::begin(char* b, size_t bodyCap, OnItem onItem, void* ctx) {
  cb = onItem; cbCtx = ctx; body = b; cap = bodyCap;
  contentLen = summaryLen = 0;
  stopped = sawFeed = latin1 = inItem = isCut = false;
  items = 0; mode = TEXT; field = F_NONE; fieldDepth = 0; dateIsPublished = false;
  tagLen = 0; quote = 0; cdataEnd = 0; entLen = 0; inEnt = false; smallLen = 0;
  memset(&item, 0, sizeof(item));
}

// One decoded character of the open field
void FeedParser::put(char c) {
  if (field == F_NONE) return;
  if (field == F_SUMMARY || field == F_CONTENT) {
    size_t& n = field == F_CONTENT ? contentLen : summaryLen;
    if (n + 4 < cap) body[n++] = c; else isCut = true;
  } else if (smallLen < sizeof(small) - 1) small[smallLen++] = c;
}

// One character of ordinary XML text: entities are decoded once here
void FeedParser::putText(uint8_t c) {
  if (field == F_NONE) return;
  if (inEnt) {
    if (c == ';') {
      ent[entLen] = 0;
      char u[4]; int n = decodeEntity(ent, u);
      if (n) for (int k = 0; k < n; k++) put(u[k]);
      else { put('&'); for (int k = 0; k < entLen; k++) put(ent[k]); put(';'); }
      inEnt = false;
      return;
    }
    if (entLen < sizeof(ent) - 1 && (isalnum(c) || c == '#')) { ent[entLen++] = (char)c; return; }
    put('&'); for (int k = 0; k < entLen; k++) put(ent[k]);
    inEnt = false;
  }
  if (c == '&') { inEnt = true; entLen = 0; return; }
  if (latin1 && c >= 0x80) { char u[4]; int n = utf8Put(cp1252(c), u); for (int k = 0; k < n; k++) put(u[k]); return; }
  put((char)c);
}

void FeedParser::openField(Field f, const char* name) {
  field = f; fieldDepth = 0; smallLen = 0; inEnt = false;
  strncpy(fieldTag, name, sizeof(fieldTag) - 1); fieldTag[sizeof(fieldTag) - 1] = 0;
}

void FeedParser::closeField() {
  small[smallLen] = 0;
  switch (field) {
    case F_TITLE:  if (!item.title[0]) { todayOneLine(small); strncpy(item.title, small, sizeof(item.title) - 1); } break;
    case F_AUTHOR: if (!item.author[0]) {
      todayOneLine(small);
      char* p = strchr(small, '(');                    // "someone@example.com (Real Name)"
      if (p && strchr(small, '@') && p > strchr(small, '@')) { char* e = strchr(p, ')'); if (e) *e = 0; strncpy(item.author, p + 1, sizeof(item.author) - 1); }
      else if (!strchr(small, '@')) strncpy(item.author, small, sizeof(item.author) - 1);
      break;
    }
    break;
    case F_DATE: { uint32_t d = todayParseDate(small); if (d) item.date = d; break; }
    case F_ID:   { todayOneLine(small); if (small[0]) item.id = todayHash(small); break; }
    default: break;
  }
  field = F_NONE;
}

void FeedParser::finishItem() {
  inItem = false;
  field = F_NONE;
  item.text = body;
  body[contentLen] = 0;
  item.textLen = todayHtmlToText(body, contentLen);
  item.cut = isCut;
  if (!item.id) item.id = todayHash(item.title);
  if (!item.title[0]) {                                // some posts have no title: use how they begin
    strncpy(item.title, body, 90);
    todayOneLine(item.title);
    if (item.textLen > 90) strcat(item.title, "...");
  }
  if (item.title[0]) { items++; if (cb && !cb(item, cbCtx)) stopped = true; }
}

void FeedParser::endTag() {
  tag[tagLen] = 0;
  if (tag[0] == '?') {                                 // <?xml ... encoding="ISO-8859-1"?>
    for (char* p = tag; *p; p++) *p = (char)tolower(*p);
    if (strstr(tag, "iso-8859-1") || strstr(tag, "windows-1252")) latin1 = true;
    return;
  }
  bool closing = tag[0] == '/';
  bool selfClosing = tagLen && tag[tagLen - 1] == '/';
  char name[24]; int n = 0;
  for (const char* p = tag + (closing ? 1 : 0); *p && !isspace((unsigned char)*p) && *p != '/' && n < 23; p++) name[n++] = *p;
  name[n] = 0;

  if (field != F_NONE) {                               // inside a field: its end, or XHTML that belongs to it
    if (strcmp(name, fieldTag) == 0) {
      if (closing) { if (fieldDepth-- == 0) { closeField(); return; } }
      else if (!selfClosing) fieldDepth++;
    }
    if (field == F_SUMMARY || field == F_CONTENT) { put('<'); for (size_t k = 0; k < tagLen; k++) put(tag[k]); put('>'); }
    else if (field == F_AUTHOR && !closing && strcmp(name, "name") == 0) { openField(F_AUTHOR, "name"); }
    return;
  }
  if (!closing && (!strcasecmp(name, "rss") || !strcasecmp(name, "feed") || !strcasecmp(name, "rdf:RDF"))) sawFeed = true;
  if (strcmp(name, "item") == 0 || strcmp(name, "entry") == 0) {
    if (closing) { if (inItem) finishItem(); }
    else { inItem = true; isCut = false; dateIsPublished = false; contentLen = summaryLen = 0; memset(&item, 0, sizeof(item)); }
    return;
  }
  if (!inItem || closing || selfClosing) return;
  if (!strcmp(name, "title")) openField(F_TITLE, name);
  else if (!strcmp(name, "author") || !strcmp(name, "dc:creator")) openField(F_AUTHOR, name);
  else if (!strcmp(name, "pubDate") || !strcmp(name, "published") || !strcmp(name, "dc:date")) { dateIsPublished = true; openField(F_DATE, name); }
  else if (!strcmp(name, "updated")) { if (!dateIsPublished) openField(F_DATE, name); }
  else if (!strcmp(name, "guid") || !strcmp(name, "id")) openField(F_ID, name);
  else if (!strcmp(name, "content:encoded") || !strcmp(name, "content")) { contentLen = 0; isCut = false; summaryLen = 0; openField(F_CONTENT, name); }
  else if (!strcmp(name, "description") || !strcmp(name, "summary")) {
    if (contentLen == 0) openField(F_CONTENT, name);   // full text, if it follows, replaces it
  }
}

bool FeedParser::feed(const uint8_t* data, size_t len) {
  for (size_t i = 0; i < len && !stopped; i++) {
    uint8_t c = data[i];
    switch (mode) {
      case TEXT:
        if (c == '<') { mode = TAG; tagLen = 0; quote = 0; }
        else putText(c);
        break;
      case TAG:
        if (tagLen == 3 && memcmp(tag, "!--", 3) == 0) { mode = SKIP; cdataEnd = c == '-' ? 1 : 0; break; }
        if (tagLen == 8 && memcmp(tag, "![CDATA[", 8) == 0) { mode = CDATA; cdataEnd = 0; i--; break; }
        if (quote) { if (c == quote) quote = 0; }
        else if ((c == '"' || c == '\'') && tagLen && tag[0] != '!') quote = (char)c;
        else if (c == '>') { mode = TEXT; endTag(); break; }
        if (tagLen < sizeof(tag) - 1) tag[tagLen++] = (char)c;
        break;
      case CDATA:                                      // ends with ]]>
        if (c == ']') { if (cdataEnd == 2) put(']'); else cdataEnd++; break; }
        if (c == '>' && cdataEnd == 2) { mode = TEXT; break; }
        while (cdataEnd) { put(']'); cdataEnd--; }
        if (latin1 && c >= 0x80) { char u[4]; int n = utf8Put(cp1252(c), u); for (int k = 0; k < n; k++) put(u[k]); }
        else put((char)c);
        break;
      case SKIP:                                       // a comment ends with -->
        if (c == '-') { if (cdataEnd < 2) cdataEnd++; }
        else { if (c == '>' && cdataEnd == 2) mode = TEXT; cdataEnd = 0; }
        break;
    }
  }
  return !stopped;
}

// =====================================================================
// OPML
// =====================================================================
void OpmlParser::begin(OnFeed onFeed, void* ctx) {
  cb = onFeed; cbCtx = ctx; inTag = inComment = false; quote = 0; dashes = 0; tagLen = 0; depth = 0; sectionDepth = -1; section[0] = 0;
}

static bool attr(const char* tag, const char* name, char* out, size_t cap) {
  size_t n = strlen(name);
  out[0] = 0;
  char q = 0;
  for (const char* p = tag; *p; p++) {
    if (q) { if (*p == q) q = 0; continue; }
    if (*p == '"' || *p == '\'') { q = *p; continue; }
    if (p == tag || !isspace((unsigned char)p[-1]) || strncasecmp(p, name, n) != 0) continue;
    const char* v = p + n;
    while (isspace((unsigned char)*v)) v++;
    if (*v != '=') continue;
    v++;
    while (isspace((unsigned char)*v)) v++;
    if (*v != '"' && *v != '\'') return false;
    char end = *v++;
    size_t o = 0;
    while (*v && *v != end && o + 5 < cap) {
      if (*v == '&') {
        const char* e = strchr(v, ';');
        if (e && e - v < 11) {
          char t[12]; memcpy(t, v + 1, e - v - 1); t[e - v - 1] = 0;
          int k = decodeEntity(t, out + o);
          if (k) { o += k; v = e + 1; continue; }
        }
      }
      out[o++] = *v++;
    }
    out[o] = 0;
    return true;
  }
  return false;
}

void OpmlParser::endTag() {
  tag[tagLen] = 0;
  if (strncasecmp(tag, "/outline", 8) == 0) {
    if (--depth == sectionDepth) { sectionDepth = -1; section[0] = 0; }
    return;
  }
  if (strncasecmp(tag, "outline", 7) != 0) return;
  bool self = tagLen && tag[tagLen - 1] == '/';
  OpmlFeed f;
  char title[96];
  if (!attr(tag, "title", title, sizeof(title)) || !title[0]) attr(tag, "text", title, sizeof(title));
  todayOneLine(title);
  if (attr(tag, "xmlUrl", f.url, sizeof(f.url)) && f.url[0]) {
    strncpy(f.section, section[0] ? section : "Feeds", sizeof(f.section) - 1); f.section[sizeof(f.section) - 1] = 0;
    strncpy(f.title, title, sizeof(f.title) - 1); f.title[sizeof(f.title) - 1] = 0;
    if (cb) cb(f, cbCtx);
  } else if (!self && sectionDepth < 0) {              // a folder: it names the section
    strncpy(section, title, sizeof(section) - 1); section[sizeof(section) - 1] = 0;
    sectionDepth = depth;
  }
  if (!self) depth++;
}

void OpmlParser::feed(const uint8_t* data, size_t len) {
  for (size_t i = 0; i < len; i++) {
    char c = (char)data[i];
    if (inComment) {
      if (c == '-') dashes++; else { if (c == '>' && dashes >= 2) inComment = false; dashes = 0; }
      continue;
    }
    if (!inTag) { if (c == '<') { inTag = true; tagLen = 0; quote = 0; } continue; }
    if (tagLen == 3 && memcmp(tag, "!--", 3) == 0) { inTag = false; inComment = true; dashes = c == '-' ? 1 : 0; continue; }
    if (quote) { if (c == quote) quote = 0; }
    else if (c == '"' || c == '\'') quote = c;
    else if (c == '>') { inTag = false; endTag(); continue; }
    if (tagLen < sizeof(tag) - 1) tag[tagLen++] = c;
  }
}
