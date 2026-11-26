# Phoenix: the UI and engine protocol

What `phoenix` (the Cascades UI) and `phoenixd` (the engine) say to each other. The UI starts the
engine as a child process (`app/native/phoenixd --data <data dir>`) and they talk over the child's
stdin and stdout. The engine exits when its stdin closes. When the code changes, this file changes
with it. The same binary also runs alone, for [the check for new messages](#the-check-for-new-messages).

## Framing

- One JSON object per line, UTF-8, ending in `\n`. A line is at most 1 MiB.
- **Requests** (UI → engine) carry `"@"` (an id, a string the UI chooses) and `"cmd"`, and their
  own fields.
- **Replies** echo the id. They can arrive in any order.
  - success: `{"@":"7","ok":true}`, with `"result":{…}` when there is one
  - failure: `{"@":"7","ok":false,"error":{"code":"…","message":"…"}}`. Switch on `code`;
    `message` is English text for logs, except for `reddit`, where it is Reddit's own text and is
    shown to the user.
- **Events** (engine → UI) carry `"ev"` and no `"@"`. An event can come before the reply of the
  command that caused it (a `thumb` or a `media` `ready` ahead of `{"state":"pending"}`): match
  events by their `url`, not by having seen the reply.
- Commands are handled by several workers, so two sent back to back can be handled in either
  order. `ponytail:` a `media_cancel` that overtakes its `media` cancels nothing and the video then
  finishes into the cache; the UI need not guard against it.
- Ids, Reddit's included, are strings everywhere. Times are unix seconds. Text fields are plain
  text (entities already decoded) unless said to be Label HTML.

### Error codes

| `code` | Meaning |
|---|---|
| `bad_request` | invalid JSON, no `cmd`, a missing or wrongly typed field, a line over 1 MiB |
| `unknown` | no such command |
| `internal` | the handler threw |
| `network` | the host could not be reached, timed out, or answered 5xx |
| `no_client_id` | no API key is set: nothing can be asked of Reddit |
| `signed_out` | the command needs an account and none is signed in |
| `refused` | Reddit no longer accepts the key or the token (the account is then signed out) |
| `forbidden` | 403: a private, quarantined or banned place |
| `not_found` | 404 |
| `rate_limited` | the minute's allowance is spent and the wait would be over 10 s |
| `reddit` | Reddit answered with its own errors (`message`: "RATELIMIT: you are doing that too much…"), or with a 4xx the table has no row for (400, 409) |
| `unsupported` | `media`: a url no resolver knows, or a file the phone cannot play |
| `cancelled` | `media`: cancelled by `media_cancel` |

## Things

Every row a listing or a comment page returns has `"t"`: `post`, `comment`, `more`, `sub`, `user`
or `msg`. A `name` is Reddit's fullname (`t3_1abcde`); an `id` is the same without its prefix.

An **Image** is `{"url":"https://…","w":640,"h":480}`; `url` is "" when there is none. The UI gets
the file with `thumbs`.

### Post (`"t":"post"`)

| Field | |
|---|---|
| `id`, `name` | `1abcde`, `t3_1abcde` |
| `kind` | `self`, `image`, `gallery`, `video`, `gif`, `link` or `poll`. A crosspost has its parent's kind and media. |
| `title`, `subreddit`, `author`, `created`, `domain` | `subreddit` and `author` without `r/`, `u/`; `author` is `[deleted]` for a removed account |
| `url` | where the post points: the link, the picture, or the post itself for `self` |
| `permalink` | `/r/pics/comments/1abcde/a_title/` |
| `score`, `ratio`, `comments` | `ratio` is 0–1; `score_hidden` true hides `score` |
| `flair`, `author_flair`, `distinguished` | "" when none; `distinguished` is `moderator` or `admin` |
| `nsfw`, `spoiler`, `stickied`, `locked`, `archived`, `saved`, `hidden`, `edited`, `mine` | booleans; `mine`: the signed-in account wrote it |
| `likes` | 1, -1 or 0: the account's vote |
| `crosspost_from` | the parent's subreddit, "" when not a crosspost |
| `thumb` | Image for a list row: about 216 px wide |
| `preview` | Image for the post's page: the widest rendition up to 720 px |
| `full` | Image to zoom: the largest with both sides up to 2048 px |
| `snippet` | `self`, `poll`: the first 300 characters of the text, plain |
| `text` | `self`, `poll`, and any post with a body: Label HTML. Only in a `post` reply, "" in listings. |
| `text_md` | the body's markdown source, for editing: only when `mine` and in a `post` or `edit` reply, "" otherwise |
| `gallery` | `gallery`: `[{"preview":Image,"full":Image,"caption":"…","link":"…","media":"…"}]`; `media` is set for an animated entry (an MP4 to hand to `media`) |
| `media` | `video`, `gif`: the url to hand to `media`. "" otherwise. |
| `duration_s`, `audio` | `video`, `gif`: when Reddit says; 0 and true otherwise |
| `poll` | `poll`: `{"total":123,"ends":1700000000,"options":[{"text":"…","votes":12}]}`; `votes` is -1 while the poll is open and hides them |

How `kind` is chosen, first match: Reddit's own video (`media.reddit_video`; `gif` when it says
`is_gif`) → gallery → a poll → self → a picture with an MP4 variant (`gif`) → a picture (`post_hint`
`image`, or a url ending in jpg, jpeg, png or gif) → `i.imgur.com` gifv/mp4 (`gif`), redgifs,
streamable, a url ending in mp4 (`video`) → Reddit's own video preview of an embed
(`preview.reddit_video_preview`, `video`) → `link`.

### Comment (`"t":"comment"`)

`id`, `name`, `parent` (a fullname: the post's or a comment's), `depth` (0 for a top-level one),
`author`, `op` (written by the post's author), `mine`, `body` (Label HTML), `body_md` (the markdown
source, for editing: only when `mine`, "" otherwise), `score`, `score_hidden`,
`created`, `edited`, `likes`, `saved`, `stickied`, `locked`, `distinguished`, `flair`, `collapsed`
(Reddit folds it by default), `permalink`, `subreddit`, `link_id` (the post's id, no prefix) and
`link_title` ("" where Reddit gives none: in a post's own tree). In a listing (a profile, saved,
search) `depth` is 0.

### More (`"t":"more"`)

`{"t":"more","parent":"t1_abc","depth":2,"count":14,"children":["id1","id2"]}`: comments not sent.
Hand `children` to `more`. `count` 0 with no `children` is "continue this thread": ask `post` with
`comment` set to `parent`'s id.

### Sub (`"t":"sub"`)

`name` (`pics`), `fullname` (`t5_…`), `title`, `desc` (plain, one paragraph), `subscribers`,
`active` (-1 unknown), `icon` (Image), `banner` (Image), `nsfw`, `subscribed`, `created`, and in
`sub_about` only: `about` (Label HTML, the sidebar), `submit_text` (plain), `allow` (`any`, `self`
or `link`: what may be submitted).

### User (`"t":"user"`)

`name`, `id`, `icon` (Image), `link_karma`, `comment_karma`, `created`, `desc` (plain), `nsfw`,
`suspended`.

### Msg (`"t":"msg"`)

`id`, `name` (`t4_…` for a message, `t1_…` for a comment reply or a mention), `kind` (`message`,
`comment_reply`, `post_reply` or `mention`), `author`, `dest`, `subject`, `body` (Label HTML),
`created`, `new` (unread), `subreddit`, `link_title`, `context` (for the three comment kinds: the
permalink with `?context=3`; hand it to `route`), `parent` (a fullname or "").

### Label HTML

A string that begins `<html>` and ends `</html>`, holding only what a Cascades `Label` with
`TextFormat.Html` is known to show on the phone: `<br/> <b> <i> <s> <tt> <a href="…">` and
`<span style='…'>`. It is always well-formed, and text is escaped (`&amp; &lt; &gt;`). Paragraphs
are parted by `<br/><br/>`. Lists come as lines beginning `• ` or `1. `, indented with no-break
spaces when nested; a quote's lines begin with a grey `▎ `; code is in `<tt>`, a block's lines kept
with `<br/>` and no-break spaces; a table is a line per row, cells parted by ` │ `, the header
bold; headings are bold lines; a rule is `———`. Every `href` is absolute: `/r/pics` becomes
`https://www.reddit.com/r/pics`. An inline picture is a link with the text `[image]`.

A spoiler is veiled: its text sits in exactly `<span style='color:#666666;background-color:#666666'>`.
To reveal the spoilers of a text, the UI replaces every occurrence of that tag with `<span>`.

An empty text is "" (not `<html></html>`).

## Commands

| `cmd` | Fields | `result` |
|---|---|---|
| `status` | | `{"version":"0.1.0","proto":1}` |
| `probe` | `url` | `{"status":401,"bytes":123,"ms":412,"error":""}`: one GET; `error` is the transport's when it failed. For checking TLS on the phone. |
| `quit` | | `{}`, then the engine exits |
| `account` | none, or one of: `client_id` (string; "" forgets it and signs out), `sign_out`: true | `{"state":"none\|anon\|in","client_id":"…","name":"…","icon":Image,"error":""}`. `none`: no API key. `anon`: a key, no account: Reddit is read as a guest. `in`: signed in. Setting `client_id` asks Reddit for a guest token first: `refused` when Reddit does not know the key (the old one stays). `sign_out` revokes the token at Reddit, best effort, and goes to `anon`. An `account` event follows every change. |
| `signin_start` | | `{"url":"http://192.168.1.20:8970/","local_url":"http://127.0.0.1:8970/","redirect_uri":"http://127.0.0.1:8970/cb"}`. Starts the setup page (below); `url` is "" when the phone has no address but loopback. Already started: the same answer. `network` when the port cannot be opened. |
| `signin_stop` | | `{}`. Stops the setup page. |
| `me` | | `{"user":User,"inbox_count":3}`; `signed_out` |
| `listing` | `path`; `params` (object of strings, optional); `after` (optional); `limit` (default 25, at most 100) | `{"items":[Thing],"after":"t3_…"}`; `after` is "" at the end. `path` is a Reddit listing path without `.json`: `/best`, `/hot`, `/r/pics/top`, `/r/popular/hot`, `/user/x/submitted`, `/user/x/comments`, `/user/x/saved`, `/search`, `/r/pics/search`, `/subreddits/mine/subscriber`, `/subreddits/search`, `/subreddits/popular`, `/users/search`, `/message/inbox`, `/message/unread`, `/message/sent`, `/api/subreddit_autocomplete_v2`. `params` go on as they are (`t`, `q`, `sort`, `restrict_sr`, `type`, `include_over_18`, `query`); `raw_json`, `limit` and `after` are the engine's. Rows of kinds the engine does not know are left out. A path that needs an account (`/message/…`, `/subreddits/mine…`, a user's `saved`, `upvoted`, `downvoted`, `hidden`) gets `signed_out` without one. `bad_request` unless `path` begins with `/` and has none of `? # % \ ..`, spaces or non-ASCII; a `limit` outside 1–100 is clamped. |
| `post` | `id`; `sort` (`confidence` default, `top`, `new`, `controversial`, `old`, `qa`); `comment` (optional: only this comment's thread); `context` (with `comment`: parents to show, 0–8, default 0) | `{"post":Post,"comments":[Comment or More]}`: the comments flat, in display order, each with its `depth`. |
| `more` | `link` (the post's fullname), `children` ([id], at most 100), `sort` | `{"comments":[Comment or More]}`: flat, in display order. `depth` is Reddit's, counted from the post; a page that shows one comment's thread counts from its own top, so the UI shifts the answer to the More row's depth (`format.js` `rebase`). |
| `sub_about` | `name` | `{"sub":Sub}` |
| `user_about` | `name` | `{"user":User}` |
| `route` | `url` (absolute, or a Reddit path) | Where a link leads, without the network: `{"kind":"post","id":"1abcde","comment":"","context":0}`, `{"kind":"sub","name":"pics"}`, `{"kind":"user","name":"x"}`, `{"kind":"image","url":"…"}`, `{"kind":"video","media":"…"}` or `{"kind":"link","url":"…"}` (the system opens it). Knows `reddit.com` in its forms (`www`, `old`, `np`, `m`, `redd.it/<id>`, `/r/x/s/…` share links are `link`), `i.redd.it`, `v.redd.it`, and the hosts `media` resolves. |
| `vote` | `name`, `dir`: 1, 0 or -1 | `{}` |
| `save` | `name`, `on` | `{}` |
| `hide` | `name`, `on` | `{}` |
| `subscribe` | `sub` (its name), `on` | `{}` |
| `comment` | `parent` (the fullname of a post, a comment or a message), `text` (markdown) | `{"comment":Comment}` with `depth` 0 (the UI places it), or `{"msg":Msg}` when `parent` is a message |
| `edit` | `name` (a comment's or a self post's), `text` | `{"comment":Comment}` or `{"post":Post}` |
| `delete` | `name` | `{}` |
| `submit` | `sub`, `kind` (`self` or `link`), `title`, `text` or `url`, `nsfw`, `spoiler` (optional booleans) | `{"id":"1abcde","name":"t3_1abcde","permalink":"/r/…"}` |
| `compose` | `to` (a user's name), `subject`, `text` | `{}` |
| `read` | `names` ([fullname]) or `all`: true; `on` (default true: mark as read) | `{}`. `all` with `on` false is `bad_request`: Reddit has no "unread all". |
| `thumbs` | `urls`: [string] (at most 200), `front` (optional bool: ahead of what is queued) | `{"files":{"<url>":"<path>"}}`: the urls already in the cache, each with its file's absolute path. The others are fetched in the background and each arrives as a `thumb` event. For every picture: thumbnails, previews, full pictures, icons. A url that is empty or not http(s) is skipped: no file, no event. |
| `media` | `url` (a Post's `media`), `max_height` (default 480: the rendition's shorter side at most this, Reddit's "480p") | `{"state":"ready","file":"/…/x.mp4","w":480,"h":854,"duration_s":14.1,"audio":true}` when it is in the cache, else `{"state":"pending"}` and `media` events follow. `w`, `h` and `duration_s` are 0 when the engine does not know them (a file taken as it came, or one found in the cache after a restart): the player tells then. A url no resolver knows fails the command with `unsupported`; what goes wrong later comes as an `error` event (`not_found`, `network`, `unsupported`, `cancelled`, `internal`). One video is prepared at a time; a new `media` for another url cancels the one before. |
| `media_cancel` | `url` | `{}` |
| `cache` | `cap_mb` (optional: 128, 256, 512 or 1024), `clear` (optional: true) | `{"bytes":0,"cap_mb":256}`: pictures and videos on disk, the least recently used out first. |

Commands that write (`vote` … `read`) need an account: `signed_out` otherwise. Everything that asks
Reddit needs an API key: `no_client_id` otherwise.

## Events

| `ev` | Fields | When |
|---|---|---|
| `account` | as the `account` result | every change: a key set, a sign-in done or failed (`error`), a sign-out, a refresh refused |
| `thumb` | `url`, `file`, `error` | a picture asked for with `thumbs` is in the cache (`file`), or could not be had (`file` "", `error`: `network`, `not_found`, or `unsupported` for a format the phone cannot show: AVIF, HEIC). A WebP is decoded by the engine and cached as a PNG (an animation's first frame; scaled down to 2048 px on its longer side) |
| `media` | `url`, `state`: `progress` (`done`, `total` bytes; `total` 0 when unknown), `ready` (with `file`, `w`, `h`, `duration_s`, `audio`) or `error` (`code`, `message`) | while a video is prepared, at most four `progress` a second |

## The setup page

While `signin_start` is in force the engine serves a small page on port 8970, on every interface:

- `GET /` — the page: the API key (a field; a saved key is not sent back), how to make one at
  reddit.com/prefs/apps (type *installed app*, redirect URI `http://127.0.0.1:8970/cb`), "Sign in
  with Reddit" (to `https://www.reddit.com/api/v1/authorize.compact`, `duration=permanent`), and a
  field to paste the address the browser ends on. The page is in three numbered steps (API key, sign
  in, signing in from another device; step 3 only once a key is saved) and in the language of the
  browser's `Accept-Language` (en it fr de pl ru hi vi id; English otherwise). The HTTP error pages
  and the messages that come back from the engine stay English.
- `POST /key` — sets the API key (as `account` with `client_id`). An empty field changes nothing: the
  page never shows a saved key (the field is empty, with asterisks as its placeholder).
- `GET /cb?state=…&code=…` — Reddit's redirect, when the browser runs on the phone itself.
- `POST /paste` — the pasted address, when the browser runs elsewhere: the same `state` and `code`.

`state` is random per `signin_start` and checked. The page says what happened; the UI hears it as
an `account` event.

## The check for new messages

With "Check for new messages" on in Settings (30 min to 4 h), the engine looks for unread messages
while the app is closed. It speaks no protocol then.

- **Launch.** The UI registers a recurrence timer (id `com.zsavajji.phoenix.check`) on the headless
  invoke target of the same name; each fire starts `phoenixd` as the entry point `PhoenixCheck`,
  which exits when it is done. A change of the setting removes the timer and registers it again; each
  start of the UI registers it again too, and a refusal then (it stands already) is only logged.
  When the user turns the check on, the UI also invokes the target once at once (action
  `com.zsavajji.phoenix.CHECK`): the system asks for the entry point's permissions on its first
  launch, and that should be with the UI on screen, not at the first fire hours later.
- **Check mode** is entered with `--check`, with an argument beginning `invoke://`, and on the phone
  with no `--data` (the UI always passes it). The data folder is `--data`, else `$HOME`. No
  dispatcher, setup page or media. On the phone the process connects to the navigator before
  anything else.
- **`check-since`** (in the data folder): the unix seconds up to which nothing needs telling. Only
  the UI creates it: "now" when the setting is turned on, and at its start when the setting is on and
  the file is missing; it removes it when the setting is turned off. When it is missing or unreadable
  the engine asks Reddit nothing and writes nothing, so a timer that outlives "No" stays silent.
  When the first page of the Inbox (All or Unread) arrives, the UI moves it forward to the newest
  `created` there (never back, never creating it), so what was seen there does not notify later.
- **The request**: without an API key or an account, none. Else one `GET /message/unread` with
  `limit=25` and `mark=false` (nothing is marked read). New is `created_utc` after `check-since`.
- **The notification** (none when nothing is new): title `Phoenix`, one item (`phoenix_unread`) that
  replaces the one before. Its text has no words to translate: one new message is
  `u/author: first line of the body` (markdown source, at most 100 bytes), several are
  `3 · u/a, u/b, u/c` (at most three distinct senders). A message with no author is from
  `r/subreddit`, else its subject. Only when it was posted does `check-since` move to the newest
  message. A tap invokes the UI (`com.zsavajji.phoenix`, `bb.action.OPEN`, type
  `application/vnd.zsavajji.phoenix.inbox`), which shows the Inbox; the Inbox, when loaded, deletes
  the app's notifications.
- Reddit Chat is not covered.
- **Log**: `check.log` in the data folder, started over once past 256 KB. On the phone it holds no
  message text; a host build, which posts nothing, logs the notification's line instead.
