# Today: your daily paper

Today turns the RSS feeds you follow into a paper you read offline. Hold **R** on the
Today card and Duet joins your Wi-Fi, saves every new story to the book card, and turns
Wi-Fi off again. Nothing runs on a server or a computer.

## Set it up

1. Open **Today** on Duet once. It makes a `today` folder on the book card.
2. Put the card in your computer and open `today/setup.txt`. Fill in your Wi-Fi name and
   password. Duet can only use 2.4 GHz networks.
3. Save your feed list in the same folder as `feeds.opml`. Feedly, Inoreader, NetNewsWire
   and most other readers can export one. Each folder becomes a section of the paper.
4. Put the card back and hold **R** on Today.

After the first download, Duet moves the Wi-Fi password into the Inkplate's own memory
and takes it out of `setup.txt`.

## setup.txt

| Setting | What it does |
|---|---|
| `wifi`, `password` | Your network. To change the password later, just type the new one here |
| `zone` | Your time zone as a POSIX TZ string. US Eastern is `EST5EDT,M3.2.0,M11.1.0`, UK is `GMT0BST,M3.5.0/1,M10.5.0` |
| `per feed` | The most stories to take from one feed (15) |
| `day` | Optional: the address of an encrypted page about your own day |

## What you get

- The first paper has the last two days of stories. After that, each paper has only what
  you haven't had before. Downloading again on the same day gives you the whole day:
  choose **Download again** at the end of the contents page, or hold **R** on the front page.
- Duet shows whatever text the feed carries. Some feeds send full articles, others an
  excerpt or just a headline. Pictures are skipped.
- `today/log.txt` lists every feed with how many stories it gave, or why it failed. That
  is the place to look for feeds that have died.
- If a download fails or you stop it (hold **L**), the last paper stays.
- Limits: 100 feeds, 12 sections, 400 stories, 64 KB per story.

## Your day (optional)

Today can open with a page about your own day: a headline, a drawing, the shape of the
day, and short lists. Something else has to write that page and put it online, so it is
an extra. Without it, the paper starts with your feeds.

The page is locked with Duet's **public key**, which Duet writes to `today/duet-key.txt`.
That key can only lock, so it's safe to share. The key that unlocks is made inside the
Inkplate and never written to the card. The page also stays locked on the card.

One limit to know about: the Inkplate's memory isn't encrypted itself, so someone with
the opened device, a USB cable and the right tools could read the key and the Wi-Fi
password from it.

Write the page as plain text:

```
date: 2026-12-24
headline: A quiet Christmas Eve, with the year's work behind you.
when: 8 - noon | Cloudy, about 22 F.
when: Noon - 4 | Windy, with a slight chance of snow.
# Needs attention
## Pack for tomorrow
The train leaves at 8:40.
+ 2 more in the inbox
```

`# ` starts a section, `## ` an item, `+ ` a small note. Then lock it:

```
pip install cryptography
python3 tools/publish-today.py day.txt --key duet-key.txt --out public/today.bin
```

`publish-today.py` also accepts a Claude Morning Brief page (`.html`) and turns its
drawing into lines Duet can draw. Put `today.bin` anywhere with an https address and add
that address to `setup.txt` as `day`. Duet shows the page only on the date it was
written for.
