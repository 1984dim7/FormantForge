-- Site events sent by the landing page, the trial demo and /thanks (site-worker/src/stats.js).
CREATE TABLE IF NOT EXISTS events (
  ts      INTEGER NOT NULL,  -- unix ms
  day     TEXT    NOT NULL,  -- YYYY-MM-DD, Japan time
  type    TEXT    NOT NULL,  -- view | pricing_seen | demo_click | buy_click | demo_open | demo_buy_click | thanks_view
  path    TEXT,
  label   TEXT,              -- which button (hero | pricing | ...)
  ref     TEXT,              -- referring host, e.g. l.instagram.com
  utm     TEXT,              -- utm_source or ?ref= from the link
  country TEXT,
  device  TEXT,              -- mobile | tablet | desktop
  vid     TEXT               -- daily visitor hash, no cookie
);
CREATE INDEX IF NOT EXISTS events_day_type ON events (day, type);
