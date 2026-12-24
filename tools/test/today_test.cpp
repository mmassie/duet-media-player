// Tests for today_feed.cpp. Run with tools/test-today.sh
#include "today_feed.h"
#include <stdio.h>
#include <string>
#include <vector>

static int failures = 0;
#define EQ(got, want) do { std::string g = (got), w = (want); if (g != w) { printf("line %d:\n  got  \"%s\"\n  want \"%s\"\n", __LINE__, g.c_str(), w.c_str()); failures++; } } while (0)
#define OK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); failures++; } } while (0)

static std::string text(std::string s) { s.resize(todayHtmlToText(&s[0], s.size())); return s; }

struct Got { std::string title, author, text; uint32_t date, id; };
static std::vector<Got> read(const std::string& xml, size_t step, bool* isFeed = nullptr) {
  static char body[4096];
  std::vector<Got> out;
  FeedParser p;
  p.begin(body, sizeof(body), [](FeedItem& i, void* c) { ((std::vector<Got>*)c)->push_back({i.title, i.author, i.text, i.date, i.id}); return true; }, &out);
  for (size_t k = 0; k < xml.size(); k += step) p.feed((const uint8_t*)xml.data() + k, std::min(step, xml.size() - k));
  if (isFeed) *isFeed = p.isFeed();
  return out;
}

int main() {
  // dates
  OK(todayParseDate("Thu, 24 Dec 2026 11:47:00 -0600") == 1798134420);
  OK(todayParseDate("2026-12-24T17:47:00Z") == 1798134420);
  OK(todayParseDate("2026-12-24T11:47:00.123-06:00") == 1798134420);
  OK(todayParseDate("24 Dec 2026 12:47 EST") == 1798134420);
  OK(todayParseDate("2026-12-24") == 1798070400);
  OK(todayParseDate("yesterday") == 0);
  OK(todayParseDate("") == 0);

  // HTML
  EQ(text("<p>One</p>\n\n<p>Two <b>bold</b>&nbsp;three</p>"), "One\n\nTwo bold three");
  EQ(text("<h2>Head</h2>text"), "\x01" "Head\n\ntext");
  EQ(text("a<br>b<br><br>c"), "a b\n\nc");
  EQ(text("<ul><li>x<li>y</ul>"), "* x\n\n* y");
  EQ(text("a<script>if (a<b) x();</script>b"), "ab");
  EQ(text("1 < 2 &amp; 3 &#8212; caf&eacute; &bogus; &"), "1 < 2 & 3 \xE2\x80\x94 caf\xC3\xA9 &bogus; &");
  EQ(text("<p>Real.</p><p>The post <a>T</a> appeared first on <a>S</a>.</p>"), "Real.");
  EQ(text("<img alt=\"a > b\" src=x>ok"), "ok");
  EQ(text("\x01\x02 plain &#1; x"), "plain x");
  EQ(text(""), "");

  const std::string rss = "<?xml version=\"1.0\"?><rss><channel><title>Site</title><!-- <item> -- > --><item><title>A &amp;amp; B</title>"
    "<dc:creator><![CDATA[Ann]]></dc:creator><pubDate>Thu, 24 Dec 2026 11:47:00 -0600</pubDate><guid>1</guid>"
    "<description><![CDATA[<p>Short</p>]]></description><content:encoded><![CDATA[<p>Long ]] > ]]]]><![CDATA[> text</p>]]></content:encoded></item>"
    "<item><title>Second</title><description>&lt;p&gt;Escaped &amp;amp; fine&lt;/p&gt;</description></item></channel></rss>";
  const std::string atom = "<feed xmlns='x'><title>S</title><author><name>Site</name></author><entry><id>i</id><title type='html'>T</title>"
    "<updated>2020-01-01T00:00:00Z</updated><published>2026-12-24T17:47:00Z</published><author><name>Bo</name><uri>u</uri></author>"
    "<summary>Sum</summary><content type='xhtml'><div><p>One <em>two</em></p><div>three</div></div></content></entry></feed>";
  for (size_t step : {1, 2, 3, 7, 64, 5000}) {         // however the network cuts it up, the result is the same
    auto r = read(rss, step);
    OK(r.size() == 2);
    if (r.size() == 2) {
      EQ(r[0].title, "A & B"); EQ(r[0].author, "Ann"); EQ(r[0].text, "Long ]] > ]]> text"); OK(r[0].date == 1798134420);
      EQ(r[1].text, "Escaped & fine"); OK(r[1].date == 0); OK(r[0].id != r[1].id);
    }
    auto a = read(atom, step);
    OK(a.size() == 1);
    if (a.size() == 1) { EQ(a[0].title, "T"); EQ(a[0].author, "Bo"); EQ(a[0].text, "One two\n\nthree"); OK(a[0].date == 1798134420); }
  }
  auto l = read("<?xml version='1.0' encoding='ISO-8859-1'?><rss><item><title>Caf\xE9 \x93q\x94</title></item></rss>", 4);
  OK(l.size() == 1);
  if (l.size() == 1) EQ(l[0].title, "Caf\xC3\xA9 \xE2\x80\x9Cq\xE2\x80\x9D");
  bool feed = true;
  OK(read("<html><body>gone</body></html>", 9, &feed).empty() && !feed);
  auto big = read("<rss><item><title>Big</title><description>" + std::string(100000, 'x') + "</description></item></rss>", 999);
  OK(big.size() == 1 && big[0].text.size() < 4096);

  // rubbish must not crash it
  unsigned seed = 1;
  for (int k = 0; k < 20000; k++) {
    std::string s = k & 1 ? rss : atom;
    for (int j = 0; j < 6; j++) { seed = seed * 1103515245 + 12345; s[(seed >> 8) % s.size()] = "<>&;\"'/!-[] x\x01\xFF"[(seed >> 3) % 15]; }
    read(s, 1 + (seed >> 5) % 50);
    text(s);
  }

  // OPML
  std::vector<std::string> f;
  OpmlParser o;
  o.begin([](const OpmlFeed& x, void* c) { ((std::vector<std::string>*)c)->push_back(std::string(x.section) + "|" + x.title + "|" + x.url); }, &f);
  const std::string opml = "<opml><head><title>x</title></head><body><!-- <outline xmlUrl='no'/> -->"
    "<outline text=\"Local\" title=\"Local\"><outline type=\"rss\" text=\"A &amp;amp; B\" title=\"A &amp;amp; B\" xmlUrl=\"http://a/?x=1&amp;y=2\" htmlUrl=\"h\"/>"
    "<outline text='only text' xmlUrl='http://b'></outline></outline><outline text=\"Loose\" xmlUrl=\"http://c\"/></body></opml>";
  for (char c : opml) o.feed((const uint8_t*)&c, 1);
  OK(f.size() == 3);
  if (f.size() == 3) { EQ(f[0], "Local|A & B|http://a/?x=1&y=2"); EQ(f[1], "Local|only text|http://b"); EQ(f[2], "Feeds|Loose|http://c"); }

  printf(failures ? "%d FAILED\n" : "All feed reader tests passed\n", failures);
  return failures ? 1 : 0;
}
