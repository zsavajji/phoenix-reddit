// Reddit's HTML (body_html, selftext_html, description_html as raw_json=1 gives it) -> Label HTML
// as docs/protocol.md defines it. The input is untrusted: nothing here throws, work is linear,
// nesting deeper than 32 is flattened and the output is capped (4 MiB).
#pragma once
#include <cstddef>
#include <string>
#include <string_view>

namespace phx::text {

// "" for an empty text (nothing to show), else "<html>…</html>".
std::string label_html(std::string_view reddit_html);

// The same text, plain: no tags, entities decoded, one newline between blocks, runs of whitespace
// collapsed, spoilers left out; at most max_chars Unicode code points, "…" appended when cut.
std::string plain(std::string_view reddit_html, size_t max_chars);

// &amp; &lt; &gt; &quot; &apos; &#39; &#x27; &nbsp; &#NNN; &#xHH; and a few typographic names.
// Unknown ones are left as they are; a numeric one that is not a character becomes U+FFFD.
std::string decode_entities(std::string_view text);

// & < > for Label HTML text; with attribute = true also " and '.
std::string escape(std::string_view text, bool attribute = false);

}  // namespace phx::text
