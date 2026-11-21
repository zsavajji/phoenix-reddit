// Reddit HTML -> Label HTML: exact outputs for small cases, invariants for everything, then a
// hostile sweep (prefixes, byte flips and deletions, deep nesting, big inputs).
#include <chrono>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "text/label_html.h"

using namespace phx::text;

namespace {

const std::string N = "\xC2\xA0";                                          // no-break space
const std::string B = "<span style='color:#888888'>\xE2\x96\x8E </span>";  // a quote bar
const std::string VEIL = "<span style='color:#666666;background-color:#666666'>";

std::string L(const std::string &inner) { return "<html>" + inner + "</html>"; }
std::string rep(const std::string &s, int n) {
    std::string o;
    for (int i = 0; i < n; i++) o += s;
    return o;
}

bool valid_utf8(const std::string &s) {
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        if (!n || i + n > s.size()) return false;
        for (size_t k = 1; k < n; k++)
            if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) return false;
        i += n;
    }
    return true;
}

// The invariants of Label HTML. Returns "" when all hold, else what is wrong.
std::string validate(const std::string &o) {
    if (o.empty()) return "";
    if (o.compare(0, 6, "<html>") != 0) return "no <html>";
    if (o.size() < 13 || o.compare(o.size() - 7, 7, "</html>") != 0) return "no </html>";
    const std::string in = o.substr(6, o.size() - 13);
    if (in.empty()) return "empty html";
    if (!valid_utf8(o)) return "invalid utf-8";
    if (in.compare(0, 5, "<br/>") == 0) return "leading <br/>";
    if (in.size() >= 5 && in.compare(in.size() - 5, 5, "<br/>") == 0) return "trailing <br/>";
    if (in.find("<br/><br/><br/>") != std::string::npos) return "three <br/>";
    std::vector<std::string> st;
    for (size_t i = 0; i < in.size();) {
        const unsigned char c = static_cast<unsigned char>(in[i]);
        if (c < 0x20 || c == 0x7F) return "control character";
        if (c == '>') return "raw >";
        if (c == '&') {
            static const char *ok[] = {"&amp;", "&lt;", "&gt;", "&quot;", "&#39;"};
            bool good = false;
            for (const char *e : ok)
                if (in.compare(i, std::string(e).size(), e) == 0) good = true;
            if (!good) return "raw &";
            i++;
            continue;
        }
        if (c != '<') {
            i++;
            continue;
        }
        auto at = [&](const char *lit) { return in.compare(i, std::string(lit).size(), lit) == 0; };
        if (at("<br/>")) {
            i += 5;
        } else if (at("</")) {
            const size_t e = in.find('>', i);
            if (e == std::string::npos) return "unterminated close tag";
            const std::string name = in.substr(i + 2, e - i - 2);
            if (st.empty() || st.back() != name) return "mis-nested </" + name + ">";
            st.pop_back();
            i = e + 1;
        } else if (at("<b>") || at("<i>") || at("<s>") || at("<tt>")) {
            const size_t e = in.find('>', i);
            st.push_back(in.substr(i + 1, e - i - 1));
            i = e + 1;
        } else if (at("<a href=\"")) {
            const size_t e = in.find('"', i + 9);
            if (e == std::string::npos || in.compare(e, 2, "\">") != 0) return "bad <a>";
            const std::string h = in.substr(i + 9, e - i - 9);
            if (h.rfind("http://", 0) != 0 && h.rfind("https://", 0) != 0 && h.rfind("mailto:", 0) != 0) return "href not absolute: " + h;
            if (h.find_first_of("<>\"") != std::string::npos) return "raw char in href";
            for (size_t k = 0; k < h.size(); k++)
                if (h[k] == '&' && h.compare(k, 5, "&amp;") != 0 && h.compare(k, 5, "&#39;") != 0) return "raw & in href";
            st.push_back("a");
            i = e + 2;
        } else if (at("<span style='")) {
            const size_t e = in.find("'>", i);
            if (e == std::string::npos) return "bad <span>";
            const std::string style = in.substr(i + 13, e - i - 13);
            if (style != "color:#666666;background-color:#666666" && style != "color:#888888") return "bad style " + style;
            st.push_back("span");
            i = e + 2;
        } else {
            return "tag not allowed: " + in.substr(i, 12);
        }
        if (st.size() > 200) return "too deep";
    }
    if (!st.empty()) return "unclosed <" + st.back() + ">";
    return "";
}

std::string fixture(const std::string &name) {
    std::ifstream f(std::string(PHX_FIXTURES) + "/text/" + name, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

int g_checked = 0;
void invariants(const std::string &in, const char *what) {
    const std::string o = label_html(in);
    const std::string bad = validate(o);
    ++g_checked;
    if (!bad.empty()) {
        CHECK_EQ(bad, std::string(""));
        std::fprintf(stderr, "  (%s) in: %.200s\n  out: %.300s\n", what, in.c_str(), o.c_str());
    }
    const std::string p = plain(in, 50);
    CHECK(valid_utf8(p));
}

struct Case {
    const char *in;
    std::string out;  // the whole Label HTML, "" for none
};

uint64_t g_seed = 0x9E3779B97F4A7C15ull;
uint32_t rnd() {
    g_seed ^= g_seed << 13;
    g_seed ^= g_seed >> 7;
    g_seed ^= g_seed << 17;
    return uint32_t(g_seed >> 16);
}

double seconds_since(std::chrono::steady_clock::time_point t) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
}

}  // namespace

int main() {
    const std::vector<Case> cases = {
        // text, blocks, breaks
        {"", ""},
        {"<div class=\"md\"></div>", ""},
        {"<!-- SC_OFF --><div class=\"md\"><p> </p></div><!-- SC_ON -->", ""},
        {"plain text", L("plain text")},
        {"<p>hi</p>", L("hi")},
        {"<p>a &amp; b &lt;c&gt; &quot;d&quot; &#39;e&#39;</p>", L("a &amp; b &lt;c&gt; \"d\" 'e'")},
        {"<p>a</p><p>b</p>", L("a<br/><br/>b")},
        {"<div class=\"md\"><p>a</p>\n\n<p>b</p>\n</div>", L("a<br/><br/>b")},
        {"<p>a<br>b</p>", L("a<br/>b")},
        {"<p>a<br/>\nb</p>", L("a<br/>b")},
        {"<p>a<br/><br/><br/><br/>b</p>", L("a<br/><br/>b")},
        {"<br><br><p>a</p><br>", L("a")},
        {"<p>  a \n\t b   c  </p>", L("a b c")},
        {"<p>a</p>   \n   <p>b</p>", L("a<br/><br/>b")},
        // inline
        {"<p><strong>a <em>b</em></strong> <del>c</del> <s>d</s> <strike>e</strike> <b>f</b> <i>g</i></p>",
         L("<b>a <i>b</i></b> <s>c</s> <s>d</s> <s>e</s> <b>f</b> <i>g</i>")},
        {"<p>x <code>a&lt;b</code> y</p>", L("x <tt>a&lt;b</tt> y")},
        {"<p>a <b> </b>b</p>", L("a b")},
        {"<p><b>a </b>b</p>", L("<b>a</b> b")},
        {"<p>a<b> b</b></p>", L("a <b>b</b>")},
        {"<P CLASS=\"x\">UP <B>b</B></P>", L("UP <b>b</b>")},
        // tolerance
        {"<b><i>x</b>y</i>", L("<b><i>x</i></b>y")},
        {"<b>x", L("<b>x</b>")},
        {"</b>x</p></div>", L("x")},
        {"<custom-tag>kept</custom-tag> <font color=red>red</font> <u>u</u>", L("kept red u")},
        {"a<script>alert('x')</script>b<style>p{}</style>c", L("abc")},
        {"a<SCRIPT>x</p></ScRiPt >b", L("ab")},
        {"<!-- x --><p>a</p><!DOCTYPE x><?php y ?>", L("a")},
        {"<!-- never closed <p>a</p>", ""},
        {"1 < 2 and a<3 and <<b>b</b>", L("1 &lt; 2 and a&lt;3 and &lt;<b>b</b>")},
        {"a<b href=\"x", L("a")},
        {"a<b", L("a")},
        {"<a href=\"https://x.com/a>b\">t</a>", L("<a href=\"https://x.com/a%3Eb\">t</a>")},
        {"<a title='>' href=\"https://x.com/\">t</a>", L("<a href=\"https://x.com/\">t</a>")},
        {"\xff\xfe<p>a\xc3</p>", L("\xEF\xBF\xBD\xEF\xBF\xBD<br/><br/>a\xEF\xBF\xBD")},
        {"a\x01\x7f" "b \x02" "c", L("ab c")},
        // links
        {"<a href=\"/r/x\">t</a>", L("<a href=\"https://www.reddit.com/r/x\">t</a>")},
        {"<a href=\"/u/x\">t</a>", L("<a href=\"https://www.reddit.com/u/x\">t</a>")},
        {"<a href=\"//host.com/p?q=1\">t</a>", L("<a href=\"https://host.com/p?q=1\">t</a>")},
        {"<a href=\"HTTP://Host.com/p\">t</a>", L("<a href=\"http://Host.com/p\">t</a>")},
        {"<a href=\"https://x.com/?a=1&amp;b=2\">t</a>", L("<a href=\"https://x.com/?a=1&amp;b=2\">t</a>")},
        {"<a href='http://x.com/a\"b'>t</a>", L("<a href=\"http://x.com/a%22b\">t</a>")},
        {"<a href='http://x.com/it&#39;s'>t</a>", L("<a href=\"http://x.com/it&#39;s\">t</a>")},
        {"<a href=http://x.com/u>t</a>", L("<a href=\"http://x.com/u\">t</a>")},
        {"<a href=\"mailto:me@x.com\">t</a>", L("<a href=\"mailto:me@x.com\">t</a>")},
        {"<a href=\"https://x.com/a b\">t</a>", L("<a href=\"https://x.com/a%20b\">t</a>")},
        {"<a href=\"javascript:alert(1)\">t</a>", L("t")},
        {"<a href=\"  JaVa&#x0A;Script:alert(1)\">t</a>", L("t")},
        {"<a href=\"data:text/html,x\">t</a>", L("t")},
        {"<a href=\"ftp://x.com\">t</a>", L("t")},
        {"<a href=\"vbscript:x\">t</a>", L("t")},
        {"<a href=\"#frag\">t</a>", L("t")},
        {"<a href=\"relative/path\">t</a>", L("t")},
        {"<a href=\"https:evil.com\">t</a>", L("t")},
        {"<a href=\"https:///x\">t</a>", L("t")},
        {"<a href=\"\">t</a>", L("t")},
        {"<a>t</a>", L("t")},
        {"<a href=\"https://a.example/1\">o <a href=\"https://b.example/2\">i</a> t</a>",
         L("<a href=\"https://a.example/1\">o i t</a>")},
        {"<a href=\"https://x.com/\"><b>b</b> t</a>", L("<a href=\"https://x.com/\"><b>b</b> t</a>")},
        // images
        {"<img src=\"/x.png\">", L("<a href=\"https://www.reddit.com/x.png\">[image]</a>")},
        {"<p>a <img src=\"https://i.com/p.png\" alt=\"x\"/> b</p>", L("a <a href=\"https://i.com/p.png\">[image]</a> b")},
        {"<a href=\"https://e.com/\"><img src=\"https://i.com/p.png\"></a>", L("<a href=\"https://e.com/\">[image]</a>")},
        {"<img src=\"javascript:x\"><img alt=\"y\">", ""},
        // sup, spoilers
        {"<p>a<sup>b</sup>c</p>", L("a^bc")},
        {"<p>a <sup>b c</sup> d</p>", L("a ^b c d")},
        {"<p>x<sup>y<sup>z</sup></sup></p>", L("x^y^z")},
        {"<p>x<sup></sup>y</p>", L("xy")},
        {"<p>a <span class=\"md-spoiler-text\">s</span> b</p>", L("a " + VEIL + "s</span> b")},
        {"<span class=\"x md-spoiler-text y\">s</span>", L(VEIL + "s</span>")},
        {"<span class=\"md-spoiler\">s</span> <span>t</span>", L("s t")},
        {"<span class=\"md-spoiler-text\">a &amp; <b>b</b></span>", L(VEIL + "a &amp; <b>b</b></span>")},
        // blocks
        {"<p>a</p><hr><p>b</p>", L("a<br/><br/>\xE2\x80\x94\xE2\x80\x94\xE2\x80\x94<br/><br/>b")},
        {"<h1>T</h1><p>x</p><h6>U</h6>", L("<b>T</b><br/><br/>x<br/><br/><b>U</b>")},
        {"<ul><li>a</li><li>b</li></ul>", L("\xE2\x80\xA2 a<br/>\xE2\x80\xA2 b")},
        {"<p>x</p><ul><li>a</li></ul><p>y</p>", L("x<br/><br/>\xE2\x80\xA2 a<br/><br/>y")},
        {"<ol><li>a</li><li>b</li></ol>", L("1. a<br/>2. b")},
        {"<ol start=\"9\"><li>a</li><li>b</li></ol>", L("9. a<br/>10. b")},
        {"<ol start=\"x\"><li>a</li></ol><ol start=\"99999999999\"><li>b</li></ol>", L("1. a<br/><br/>1. b")},
        {"<ul><li>a<ul><li>b<ul><li>c</li></ul></li></ul></li><li>d</li></ul>",
         L("\xE2\x80\xA2 a<br/>" + N + N + N + "\xE2\x80\xA2 b<br/>" + N + N + N + N + N + N + "\xE2\x80\xA2 c<br/>\xE2\x80\xA2 d")},
        {"<ul><li><p>a</p><p>b</p></li><li><p>c</p></li></ul>",
         L("\xE2\x80\xA2 a<br/><br/>" + N + N + N + "b<br/>\xE2\x80\xA2 c")},
        {"<ul><li>a<li>b</ul>", L("\xE2\x80\xA2 a<br/>\xE2\x80\xA2 b")},
        {"<ul><li>a<br>b</li></ul>", L("\xE2\x80\xA2 a<br/>" + N + N + N + "b")},
        {"<ul><li><ul><li>x</li></ul></li></ul>", L(N + N + N + "\xE2\x80\xA2 x")},
        {"<li>stray</li>", L("\xE2\x80\xA2 stray")},
        {"<blockquote><p>q</p></blockquote>", L(B + "q")},
        {"<p>a</p><blockquote><p>q</p></blockquote><p>b</p>", L("a<br/><br/>" + B + "q<br/><br/>b")},
        {"<blockquote><p>a</p><p>b</p></blockquote>", L(B + "a<br/>" + B + "<br/>" + B + "b")},
        {"<blockquote>\n<p>a</p>\n<blockquote>\n<p>b</p>\n</blockquote>\n</blockquote>",
         L(B + "a<br/>" + B + "<br/>" + B + B + "b")},
        {"<blockquote>a<br>b</blockquote>", L(B + "a<br/>" + B + "b")},
        {"<blockquote><ul><li>x</li></ul></blockquote>", L(B + "\xE2\x80\xA2 x")},
        // code
        {"<pre><code>a\n  b\n\n\tc</code></pre>", L("<tt>a<br/>" + N + N + "b<br/>" + N + "<br/>" + N + N + N + N + "c</tt>")},
        {"<pre><code>x\n</code></pre>", L("<tt>x</tt>")},
        {"<pre>\n\nx  y   z \n</pre>", L("<tt>x" + N + N + "y" + N + N + N + "z </tt>")},
        {"<pre><code>a &lt; &amp; &gt;</code></pre>", L("<tt>a &lt; &amp; &gt;</tt>")},
        {"<pre>a\r\nb\rc</pre>", L("<tt>a<br/>b<br/>c</tt>")},
        {"<p>t</p><pre>a<br>b</pre><p>u</p>", L("t<br/><br/><tt>a<br/>b</tt><br/><br/>u")},
        {"<pre>a\n\n\n\nb</pre>", L("<tt>a<br/>" + N + "<br/>" + N + "<br/>" + N + "<br/>b</tt>")},
        {"<pre>a\n\n<p>b</p>", L("<tt>a<br/>" + N + "<br/><br/>b</tt>")},
        {"<pre>a <b>b</b> c</pre>", L("<tt>a <b>b</b> c</tt>")},
        {"<blockquote><pre>a\nb</pre></blockquote>", L(B + "<tt>a<br/>" + B + "b</tt>")},
        // tables
        {"<table><thead><tr><th>A</th><th align=\"right\">B</th></tr></thead><tbody><tr><td>1</td><td>2</td></tr></tbody></table>",
         L("<b>A</b> \xE2\x94\x82 <b>B</b><br/>1 \xE2\x94\x82 2")},
        {"<p>x</p><table><tr><td>1<td>2<tr><td>3<td></table><p>y</p>",
         L("x<br/><br/>1 \xE2\x94\x82 2<br/>3 \xE2\x94\x82<br/><br/>y")},
        {"<table><tr><td></td><td>b</td></tr></table>", L("\xE2\x94\x82 b")},
    };
    for (const Case &c : cases) {
        const std::string got = label_html(c.in);
        CHECK_EQ(got, c.out);
        invariants(c.in, "case");
    }

    // entities and escaping
    CHECK_EQ(decode_entities("a &amp; b &lt; &gt; &quot; &#39; &#x27; &nbsp;"), "a & b < > \" ' ' \xC2\xA0");
    CHECK_EQ(decode_entities("&#65;&#x42;&#X43;&#128512;&#x1F600;"), "ABC\xF0\x9F\x98\x80\xF0\x9F\x98\x80");
    CHECK_EQ(decode_entities("&unknown; &amp &#; &#x; &#xZZ; &#12a; & &;"), "&unknown; &amp &#; &#x; &#xZZ; &#12a; & &;");
    CHECK_EQ(decode_entities("&#0;&#xD800;&#x110000;&#99999999;"), "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD&#99999999;");
    CHECK_EQ(decode_entities("&amp;lt;"), "&lt;");  // decoded once, not twice
    CHECK_EQ(decode_entities("&mdash;&hellip;&rsquo;"), "\xE2\x80\x94\xE2\x80\xA6\xE2\x80\x99");
    CHECK_EQ(decode_entities(""), "");
    CHECK_EQ(escape("a & <b> \"c\" 'd'"), "a &amp; &lt;b&gt; \"c\" 'd'");
    CHECK_EQ(escape("a & <b> \"c\" 'd'", true), "a &amp; &lt;b&gt; &quot;c&quot; &#39;d&#39;");

    // plain
    CHECK_EQ(plain("", 10), "");
    CHECK_EQ(plain("<p>a &amp; b</p><p>c</p>", 100), "a & b\nc");
    CHECK_EQ(plain("<p>a<br>b<br><br>c</p>", 100), "a\nb\nc");
    CHECK_EQ(plain("<ul><li>a</li><li>b <b>c</b></li></ul><p>d</p>", 100), "a\nb c\nd");
    CHECK_EQ(plain("<blockquote><p>q</p></blockquote><p>r</p>", 100), "q\nr");
    CHECK_EQ(plain("<p>a <span class=\"md-spoiler-text\">secret <b>x</b></span> b</p>", 100), "a b");
    CHECK_EQ(plain("<p>a <a href=\"/r/x\">link</a> <img src=\"/x.png\"> b</p>", 100), "a link b");
    CHECK_EQ(plain("<p>x<sup>2</sup></p>", 100), "x2");
    CHECK_EQ(plain("<table><tr><th>A</th><th>B</th></tr><tr><td>1</td><td>2</td></tr></table>", 100), "A B\n1 2");
    CHECK_EQ(plain("<pre>a\n   b</pre>", 100), "a b");
    CHECK_EQ(plain("<p>abc</p>", 3), "abc");
    CHECK_EQ(plain("<p>abcd</p>", 3), "abc\xE2\x80\xA6");
    CHECK_EQ(plain("<p>h\xC3\xA9llo w\xC3\xB6rld</p>", 5), "h\xC3\xA9llo\xE2\x80\xA6");
    CHECK_EQ(plain("<p>hello world</p>", 6), "hello\xE2\x80\xA6");  // the cut space goes
    CHECK_EQ(plain("<p>\xF0\x9F\x98\x80\xF0\x9F\x98\x80\xF0\x9F\x98\x80</p>", 2), "\xF0\x9F\x98\x80\xF0\x9F\x98\x80\xE2\x80\xA6");
    CHECK_EQ(plain("<p>abc</p>", 0), "\xE2\x80\xA6");
    CHECK_EQ(plain("<p>a</p><p>b</p>", 2), "a\xE2\x80\xA6");

    // fixtures: exact fragments, then invariants
    const char *names[] = {"comment_quotes.html", "self_post.html", "spoilers.html",
                           "nested_lists.html",   "superscripts.html", "link_soup.html"};
    std::vector<std::string> fx;
    for (const char *n : names) {
        fx.push_back(fixture(n));
        CHECK(!fx.back().empty());
        invariants(fx.back(), n);
        CHECK(!label_html(fx.back()).empty());
    }
    auto has = [](const std::string &hay, const std::string &needle) { return hay.find(needle) != std::string::npos; };
    {
        const std::string o = label_html(fx[0]);
        CHECK(has(o, B + "I think the real problem is that nobody reads the <b>release notes</b>, and"));
        CHECK(has(o, "<a href=\"https://example.com/docs?a=1&amp;b=2\">the docs</a>?"));
        CHECK(has(o, B + B + "Have you tried"));
        CHECK(has(o, "say \"it depends\" \xE2\x80\x94 which isn't an answer. Things I tried:<br/><br/>\xE2\x80\xA2 Reading the <tt>CHANGELOG.md</tt>"));
        CHECK(has(o, "<a href=\"https://www.reddit.com/u/someone\">u/someone</a>'s DMs"));
        CHECK(has(o, "1. First<br/>2. Second<br/>" + N + N + N + "\xE2\x80\xA2 with a sub point"));
        CHECK(has(o, "Edit: thanks for the gold, kind stranger!<br/>Edit 2: typo fixed."));
    }
    {
        const std::string o = label_html(fx[1]);
        CHECK(has(o, "<html><b>Weekly build thread</b><br/><br/>Post your builds below."));
        CHECK(has(o, "<b>Part</b> \xE2\x94\x82 <b>Model</b> \xE2\x94\x82 <b>Price</b><br/>CPU \xE2\x94\x82 Ryzen 5 &lt;5600&gt; \xE2\x94\x82 $130<br/>GPU \xE2\x94\x82 Radeon &amp; friends \xE2\x94\x82 $300"));
        CHECK(has(o, "<tt>#include &lt;stdio.h&gt;<br/>" + N + "<br/>int main(void) {<br/>" + N + N + N + N + "printf(\"hello &amp; goodbye\\n\");<br/>" + N + N + N + N + "return 0;<br/>}</tt>"));
        CHECK(has(o, "<br/>}</tt><br/><br/>Inline <tt>x &lt; y</tt> works too."));
        CHECK(has(o, "\xE2\x80\x94\xE2\x80\x94\xE2\x80\x94<br/><br/><i>Last updated</i> <s>yesterday</s> today."));
        CHECK(!has(o, "SC_OFF"));
    }
    {
        const std::string o = label_html(fx[2]);
        CHECK(has(o, "Warning: " + VEIL + "Snape kills Dumbledore</span> and also " + VEIL + "the <b>ending</b> with a <a href=\"https://example.com/spoil\">link</a></span>."));
        CHECK(has(o, VEIL + "a &amp; b &lt; c</span>, but this span is not."));
        CHECK(!has(plain(fx[2], 1000), "Snape"));
        CHECK(has(plain(fx[2], 1000), "Warning: and also ."));
    }
    {
        const std::string o = label_html(fx[3]);
        CHECK(has(o, "9. nine<br/>10. ten<br/>" + N + N + N + "1. inner one<br/>" + N + N + N + "2. inner two<br/>11. eleven"));
        CHECK(has(o, N + N + N + N + N + N + "\xE2\x80\xA2 level 3 a"));
    }
    {
        const std::string o = label_html(fx[4]);
        CHECK(has(o, "E = mc^2 and H2O, but also ^this whole sentence is small and ^nested sups."));
        CHECK(has(o, "x^y^z then 10^-3."));
        CHECK(has(o, "<b>^bold small</b> <a href=\"https://www.reddit.com/r/test\">r/test</a>"));
    }
    {
        const std::string o = label_html(fx[5]);
        CHECK(has(o, "<a href=\"https://www.reddit.com/r/pics/comments/abc/title/?utm_source=x&amp;utm_medium=y\">full</a>"));
        CHECK(has(o, "<a href=\"https://i.redd.it/foo.jpg\">protocol relative</a>"));
        CHECK(has(o, "<a href=\"mailto:me@example.com\">mail</a>"));
        CHECK(has(o, "<a href=\"http://example.com/it&#39;s%20%22quoted%22\">single quotes</a>"));
        CHECK(has(o, "<a href=\"https://unquoted.example/x\">unquoted</a>"));
        CHECK(has(o, "js, js2, data,"));
        CHECK(has(o, "ftp, fragment, no href, empty."));
        CHECK(!has(o, "javascript"));
        CHECK(has(o, "<a href=\"https://preview.redd.it/abc.png?width=640&amp;s=1\">[image]</a>"));
        CHECK(has(o, "<a href=\"https://emoji.redditmedia.com/x/t5_2qh1i/smile\">[image]</a> and and"));
        CHECK(has(o, "<a href=\"https://a.example/1\">outer inner tail</a> <a href=\"https://c.example/3\"><b>bold <i>link</i></b></a>"));
        CHECK(has(o, "Unknown: red under kept 1 &lt; 2 &amp;amp; 3 &amp;bogus; &amp;#xZZ; \xEF\xBF\xBD"));
        CHECK(!has(o, "alert"));
    }

    // hostile sweep
    const auto t0 = std::chrono::steady_clock::now();
    int variants = 0;
    for (const std::string &f : fx) {
        for (size_t n = 0; n <= f.size(); n++) {  // every prefix
            invariants(f.substr(0, n), "prefix");
            variants++;
        }
        static const char junk[] = "<>&\"'/=!-;# \n\t\xff\xc3\x80";
        for (int k = 0; k < 600; k++) {  // flips and deletions
            std::string v = f;
            const int edits = 1 + int(rnd() % 4);
            for (int e = 0; e < edits && !v.empty(); e++) {
                const size_t pos = rnd() % v.size();
                switch (rnd() % 4) {
                case 0: v[pos] = char(rnd() & 0xFF); break;
                case 1: v[pos] = junk[rnd() % (sizeof junk - 1)]; break;
                case 2: v.erase(pos, 1 + rnd() % 6); break;
                default: v.insert(pos, 1, junk[rnd() % (sizeof junk - 1)]); break;
                }
            }
            invariants(v, "flip");
            variants++;
        }
        for (int k = 0; k < 40; k++) {  // pieces shuffled together
            std::string v;
            for (int j = 0; j < 8; j++) {
                const size_t a = rnd() % f.size(), len = rnd() % 200;
                v += f.substr(a, len);
            }
            invariants(v, "mix");
            variants++;
        }
    }
    CHECK(variants > 3000);
    CHECK(seconds_since(t0) < 60.0);

    struct Big {
        const char *what;
        std::string text;
    };
    const std::string mb = std::string(1, 'x');
    const std::vector<Big> bigs = {
        {"10000 blockquotes", rep("<blockquote>", 10000) + "deep" + rep("</blockquote>", 10000)},
        {"10000 blockquotes unclosed", rep("<blockquote><p>", 10000) + "deep"},
        {"10000 lists", rep("<ul><li>", 10000) + "deep"},
        {"10000 bold", rep("<b>", 10000) + "deep" + rep("</b>", 10000)},
        {"10000 links", rep("<a href=\"https://x.com/\">", 10000) + "deep"},
        {"10000 spans", rep("<span class=\"md-spoiler-text\">", 10000) + "deep"},
        {"10000 tables", rep("<table><tr><td>", 10000) + "deep"},
        {"10000 sup", rep("<sup>", 10000) + "deep"},
        {"2 MB text", rep("lorem ipsum dolor sit amet, consectetur &amp; elit. ", 40000)},
        {"2 MB one word", std::string(2 << 20, 'x')},
        {"2 MB tags", "<div class=\"md\">" + rep("<p><strong>a</strong> <em>b</em> <a href=\"/r/x\">c</a></p>\n", 30000) + "</div>"},
        {"2 MB quote amplification", rep("<blockquote>", 40) + rep("<p>x</p>", 250000)},
        {"2 MB pre", "<pre>" + rep("line   with spaces\n\n", 100000) + "</pre>"},
        {"2 MB lt", std::string(2 << 20, '<')},
        {"2 MB amp", std::string(2 << 20, '&')},
        {"2 MB open tags", rep("<a ", 700000)},
        {"2 MB comment", "<!--" + std::string(2 << 20, '-')},
        {"2 MB attrs", "<a " + rep("x='y' ", 300000) + ">t</a>"},
        {"2 MB br", rep("<br>", 500000) + "x"},
    };
    for (const Big &b : bigs) {
        const auto t = std::chrono::steady_clock::now();
        const std::string o = label_html(b.text);
        const std::string bad = validate(o);
        if (!bad.empty()) std::fprintf(stderr, "big case '%s': %s\n", b.what, bad.c_str());
        CHECK_EQ(bad, std::string(""));
        CHECK(o.size() <= (4u << 20) + 4096);
        const std::string p = plain(b.text, 200);
        CHECK(valid_utf8(p));
        CHECK(p.size() <= 200 * 4 + 4);
        const double s = seconds_since(t);
        if (s > 5.0) std::fprintf(stderr, "big case '%s' took %.1f s\n", b.what, s);
        CHECK(s < 5.0);
    }
    {  // the deep one flattens: the text is still there
        const std::string o = label_html(rep("<blockquote>", 10000) + "deep" + rep("</blockquote>", 10000));
        CHECK(o.find("deep") != std::string::npos);
        CHECK(!validate(o).size());
    }
    {  // the 2 MB text is not cut
        const std::string o = label_html(rep("lorem ipsum dolor sit amet, consectetur &amp; elit. ", 40000));
        CHECK(o.size() > 2000000);
        CHECK_EQ(plain(std::string(2 << 20, 'x'), 5), "xxxxx\xE2\x80\xA6");
        CHECK_EQ(plain(rep("ab ", 100000), 10), "ab ab ab a\xE2\x80\xA6");
    }

    std::printf("%d outputs validated\n", g_checked);
    return check_done();
}
