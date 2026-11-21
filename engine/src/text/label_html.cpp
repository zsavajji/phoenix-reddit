#include "text/label_html.h"

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

namespace phx::text {
namespace {

constexpr size_t kMaxDepth = 32;        // open elements tracked; deeper ones are flattened
constexpr size_t kMaxOut = 4u << 20;    // output cap in bytes
constexpr size_t kMaxHref = 4096;
constexpr int kMaxBars = 6;             // quote bars / list indents drawn
const char *const kNbsp = "\xC2\xA0";
const char *const kVeil = "<span style='color:#666666;background-color:#666666'>";
const char *const kBar = "<span style='color:#888888'>\xE2\x96\x8E </span>";  // grey "▎ "

bool is_ws(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }
bool is_alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
char lower(char c) { return (c >= 'A' && c <= 'Z') ? char(c + 32) : c; }

void append_utf8(std::string &o, uint32_t cp) {
    if (cp < 0x80) {
        o += char(cp);
    } else if (cp < 0x800) {
        o += char(0xC0 | (cp >> 6));
        o += char(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        o += char(0xE0 | (cp >> 12));
        o += char(0x80 | ((cp >> 6) & 0x3F));
        o += char(0x80 | (cp & 0x3F));
    } else {
        o += char(0xF0 | (cp >> 18));
        o += char(0x80 | ((cp >> 12) & 0x3F));
        o += char(0x80 | ((cp >> 6) & 0x3F));
        o += char(0x80 | (cp & 0x3F));
    }
}

// Length (1..4) of the valid UTF-8 sequence at s[i], 0 if there is none.
size_t utf8_len(std::string_view s, size_t i) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    auto cont = [&](size_t k) { return i + k < s.size() && (static_cast<unsigned char>(s[i + k]) & 0xC0) == 0x80; };
    if (c < 0x80) return 1;
    if (c >= 0xC2 && c <= 0xDF) return cont(1) ? 2 : 0;
    if (c >= 0xE0 && c <= 0xEF) {
        if (!cont(1) || !cont(2)) return 0;
        const unsigned char d = static_cast<unsigned char>(s[i + 1]);
        if (c == 0xE0 && d < 0xA0) return 0;   // overlong
        if (c == 0xED && d >= 0xA0) return 0;  // surrogates
        return 3;
    }
    if (c >= 0xF0 && c <= 0xF4) {
        if (!cont(1) || !cont(2) || !cont(3)) return 0;
        const unsigned char d = static_cast<unsigned char>(s[i + 1]);
        if (c == 0xF0 && d < 0x90) return 0;
        if (c == 0xF4 && d >= 0x90) return 0;
        return 4;
    }
    return 0;
}

// Text for output: invalid UTF-8 -> U+FFFD, control characters dropped, optionally escaped.
std::string clean(std::string_view s, bool esc) {
    std::string o;
    o.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        const char c = s[i];
        if (static_cast<unsigned char>(c) >= 0x80) {
            const size_t n = utf8_len(s, i);
            if (n == 0) {
                o += "\xEF\xBF\xBD";
                i++;
            } else {
                o.append(s.substr(i, n));
                i += n;
            }
            continue;
        }
        i++;
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F) {
            if (is_ws(c)) o += ' ';
            continue;
        }
        if (esc && c == '&') o += "&amp;";
        else if (esc && c == '<') o += "&lt;";
        else if (esc && c == '>') o += "&gt;";
        else o += c;
    }
    return o;
}

struct Ent {
    const char *name;
    uint32_t cp;
};
const Ent kEnts[] = {{"amp", '&'},      {"lt", '<'},       {"gt", '>'},       {"quot", '"'},    {"apos", '\''},
                     {"nbsp", 0xA0},    {"ndash", 0x2013}, {"mdash", 0x2014}, {"hellip", 0x2026}, {"lsquo", 0x2018},
                     {"rsquo", 0x2019}, {"ldquo", 0x201C}, {"rdquo", 0x201D}, {"copy", 0xA9},   {"reg", 0xAE},
                     {"trade", 0x2122}, {"bull", 0x2022},  {"middot", 0xB7},  {"deg", 0xB0},    {"times", 0xD7}};

// ---- links ----------------------------------------------------------------------------------

// An absolute http(s)/mailto address, percent-encoded where unsafe in an attribute; "" if the
// address is not one of those (javascript:, data:, relative, empty, huge).
std::string safe_href(std::string_view raw) {
    std::string u;
    for (char c : raw)
        if (c != '\t' && c != '\n' && c != '\r') u += c;
    size_t b = 0, e = u.size();
    while (b < e && static_cast<unsigned char>(u[b]) <= 0x20) b++;
    while (e > b && static_cast<unsigned char>(u[e - 1]) <= 0x20) e--;
    u = u.substr(b, e - b);
    if (u.empty() || u.size() > kMaxHref) return "";
    std::string abs;
    if (u.compare(0, 2, "//") == 0) {
        abs = "https:" + u;
    } else if (u[0] == '/') {
        abs = "https://www.reddit.com" + u;
    } else {
        size_t k = 0;
        while (k < u.size() && (is_alpha(u[k]) || (k > 0 && ((u[k] >= '0' && u[k] <= '9') || u[k] == '+' || u[k] == '-' || u[k] == '.')))) k++;
        if (k == 0 || k >= u.size() || u[k] != ':') return "";
        std::string scheme;
        for (size_t j = 0; j < k; j++) scheme += lower(u[j]);
        const std::string rest = u.substr(k + 1);
        if (scheme == "http" || scheme == "https") {
            if (rest.size() < 3 || rest.compare(0, 2, "//") != 0 || rest[2] == '/') return "";
        } else if (scheme == "mailto") {
            if (rest.empty()) return "";
        } else {
            return "";
        }
        abs = scheme + ":" + rest;
    }
    std::string o;
    static const char *hex = "0123456789ABCDEF";
    for (char ch : abs) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c <= 0x20 || c >= 0x7F || c == '"' || c == '<' || c == '>') {
            o += '%';
            o += hex[c >> 4];
            o += hex[c & 15];
        } else {
            o += ch;
        }
    }
    return o;
}

// ---- tags -----------------------------------------------------------------------------------

enum class T { Unknown, Div, P, Br, Hr, Img, A, B, I, S, Tt, Code, Pre, Quote, Ul, Ol, Li, H, Table, Tr, Td, Th, Sup, Span };

T lookup(std::string_view n) {
    static const struct {
        const char *n;
        T t;
    } tab[] = {{"div", T::Div},  {"p", T::P},        {"br", T::Br},      {"hr", T::Hr},     {"img", T::Img},
               {"a", T::A},      {"strong", T::B},   {"b", T::B},        {"em", T::I},      {"i", T::I},
               {"del", T::S},    {"s", T::S},        {"strike", T::S},   {"code", T::Code}, {"tt", T::Code},
               {"pre", T::Pre},  {"blockquote", T::Quote}, {"ul", T::Ul}, {"ol", T::Ol},    {"li", T::Li},
               {"h1", T::H},     {"h2", T::H},       {"h3", T::H},       {"h4", T::H},      {"h5", T::H},
               {"h6", T::H},     {"table", T::Table}, {"tr", T::Tr},     {"td", T::Td},     {"th", T::Th},
               {"sup", T::Sup},  {"span", T::Span}};
    for (const auto &e : tab)
        if (n == e.n) return e.t;
    return T::Unknown;
}

struct Attrs {
    std::string href, src, cls, start;
};

struct Entry {
    Entry(T t, const char *o = "", const char *c = "") : tag(t), open(o), close(c) {}
    T tag;
    bool emitted = false;
    std::string open, close;
    int counter = 0;
};

class Renderer {
public:
    Renderer(bool plain, size_t limit) : plain_(plain), limit_(limit) { stack_.reserve(kMaxDepth); }
    std::string out;
    bool stopped = false;

    void finish() {
        while (!stack_.empty()) pop_one();
    }

    void text(std::string_view s) {
        if (in_pre_ > 0 && !plain_) return pre_text(s);
        size_t i = 0;
        while (i < s.size() && !stopped) {
            if (is_ws(s[i])) {
                if (any_ && !(plain_ && in_veil_ > 0)) pending_space_ = true;
                i++;
                continue;
            }
            size_t j = i;
            while (j < s.size() && !is_ws(s[j])) j++;
            if (!(plain_ && in_veil_ > 0)) {
                const std::string piece = clean(s.substr(i, j - i), !plain_);
                if (!piece.empty() && begin_content()) append(piece);
            }
            i = j;
        }
    }

    void start(T t, const Attrs &a) {
        switch (t) {
        case T::Unknown:
        case T::Tt: return;
        case T::Br:
            if (in_pre_ > 0 && !plain_) pre_nl_++;
            else pending_br_ = std::min(pending_br_ + 1, max_br());
            pending_space_ = false;
            return;
        case T::Hr:
            close_p();
            block_break(2);
            if (!plain_) text("\xE2\x80\x94\xE2\x80\x94\xE2\x80\x94");
            block_break(2);
            return;
        case T::Img: image(a); return;
        case T::P:
            if (top_is(T::P)) pop_one();
            // a paragraph in a list item: a blank line only after something in the same item
            block_break(top_is(T::Li) && stack_.back().counter == epoch_ ? 1 : 2);
            push({T::P});
            return;
        case T::Div:
            block_break(1);
            push({T::Div});
            return;
        case T::Quote:
            close_p();
            block_break(2);
            push({T::Quote});
            return;
        case T::Ul:
        case T::Ol: {
            close_p();
            block_break(list_depth_ > 0 ? 1 : 2);
            Entry e{t};
            if (t == T::Ol) {
                long v = 1;
                if (!a.start.empty() && a.start.size() < 8) {
                    long n = 0;
                    bool ok = true;
                    for (char c : a.start) {
                        if (c < '0' || c > '9') ok = false;
                        else n = n * 10 + (c - '0');
                    }
                    if (ok) v = n;
                }
                e.counter = int(v);
            }
            push(std::move(e));
            return;
        }
        case T::Li: {
            const int k = find_before(T::Li, T::Ul, T::Ol);
            if (k >= 0) pop_to(size_t(k));
            std::string m = "\xE2\x80\xA2 ";
            for (size_t i = stack_.size(); i-- > 0;) {
                if (stack_[i].tag == T::Ul) break;
                if (stack_[i].tag == T::Ol) {
                    m = std::to_string(stack_[i].counter++) + ". ";
                    break;
                }
            }
            marker_ = m;
            block_break(1);
            Entry li{T::Li};
            li.counter = epoch_;
            push(std::move(li));
            return;
        }
        case T::H:
            close_p();
            block_break(2);
            push(inl(T::H, "<b>", "</b>"));
            return;
        case T::Pre:
            close_p();
            block_break(2);
            if (!plain_ && in_pre_ == 0) {
                pre_nl_ = 0;
                pre_first_ = true;
                pre_col0_ = true;
                pre_prev_sp_ = false;
                push(inl(T::Pre, "<tt>", "</tt>"));
            } else {
                push({T::Pre});
            }
            return;
        case T::Table:
            close_p();
            block_break(2);
            push({T::Table});
            return;
        case T::Tr: {
            const int k = find_before(T::Tr, T::Table, T::Table);
            if (k >= 0) pop_to(size_t(k));
            block_break(1);
            cells_ = 0;
            push({T::Tr});
            return;
        }
        case T::Td:
        case T::Th: {
            const int k = find_before(T::Td, T::Tr, T::Table);
            const int k2 = find_before(T::Th, T::Tr, T::Table);
            const int kk = std::max(k, k2);
            if (kk >= 0) pop_to(size_t(kk));
            if (cells_++ > 0) text(plain_ ? " " : " \xE2\x94\x82 ");
            push(t == T::Th ? inl(T::Th, "<b>", "</b>") : Entry{T::Td});
            return;
        }
        case T::B: push(inl(T::B, "<b>", "</b>")); return;
        case T::I: push(inl(T::I, "<i>", "</i>")); return;
        case T::S: push(inl(T::S, "<s>", "</s>")); return;
        case T::Code:
            push(in_pre_ > 0 ? Entry{T::Code} : inl(T::Code, "<tt>", "</tt>"));
            return;
        case T::Sup:
            if (push({T::Sup}) && !plain_) caret_ = true;
            return;
        case T::Span: {
            // class="md-spoiler-text" among the classes
            bool veil = false;
            for (size_t i = 0; i < a.cls.size();) {
                while (i < a.cls.size() && is_ws(a.cls[i])) i++;
                size_t j = i;
                while (j < a.cls.size() && !is_ws(a.cls[j])) j++;
                if (a.cls.compare(i, j - i, "md-spoiler-text") == 0 && j - i == 15) veil = true;
                i = j;
            }
            if (veil) push(plain_ ? Entry{T::Span} : Entry(T::Span, kVeil, "</span>"));
            return;
        }
        case T::A: {
            Entry e{T::A};
            if (!plain_ && in_a_ == 0) {
                const std::string h = safe_href(a.href);
                if (!h.empty()) {
                    e.open = "<a href=\"" + escape(h, true) + "\">";
                    e.close = "</a>";
                }
            }
            push(std::move(e));
            return;
        }
        }
    }

    void end(T t) {
        if (t == T::Unknown || t == T::Br || t == T::Hr || t == T::Img) return;
        for (size_t i = stack_.size(); i-- > 0;) {
            if (stack_[i].tag == t) {
                pop_to(i);
                return;
            }
        }
    }

private:
    static Entry inl(T t, const char *o, const char *c) { return Entry(t, o, c); }
    int max_br() const { return plain_ ? 1 : 2; }
    bool top_is(T t) const { return !stack_.empty() && stack_.back().tag == t; }
    void close_p() {
        if (top_is(T::P)) pop_one();
    }
    void block_break(int n) { pending_br_ = std::max(pending_br_, std::min(n, max_br())); }

    // Index of the nearest entry with tag t above any b1/b2 entry, or -1.
    int find_before(T t, T b1, T b2) const {
        for (size_t i = stack_.size(); i-- > 0;) {
            if (stack_[i].tag == t) return int(i);
            if (stack_[i].tag == b1 || stack_[i].tag == b2) return -1;
        }
        return -1;
    }

    bool push(Entry e) {
        if (stack_.size() >= kMaxDepth) return false;
        if (plain_) {
            e.open.clear();
            e.close.clear();
        }
        switch (e.tag) {
        case T::Quote: quote_depth_++; break;
        case T::Ul:
        case T::Ol: list_depth_++; break;
        case T::Pre: in_pre_++; break;
        case T::A:
            if (!e.open.empty()) in_a_++;
            break;
        case T::Span: in_veil_++; break;
        default: break;
        }
        stack_.push_back(std::move(e));
        return true;
    }

    void pop_one() {
        Entry e = std::move(stack_.back());
        stack_.pop_back();
        if (e.emitted && !e.close.empty()) out += e.close;
        switch (e.tag) {
        case T::P: block_break(top_is(T::Li) ? 1 : 2); break;
        case T::Div:
        case T::Li:
        case T::Tr: block_break(1); break;
        case T::Quote:
            quote_depth_--;
            block_break(2);
            break;
        case T::Ul:
        case T::Ol:
            list_depth_--;
            block_break(list_depth_ > 0 ? 1 : 2);
            break;
        case T::H:
        case T::Table: block_break(2); break;
        case T::Pre:
            in_pre_--;
            pre_nl_ = 0;
            block_break(2);
            break;
        case T::Sup: caret_ = false; break;
        case T::A:
            if (!e.open.empty()) in_a_--;
            break;
        case T::Span: in_veil_--; break;
        default: break;
        }
    }

    void pop_to(size_t i) {  // pops entry i and everything above it
        while (stack_.size() > i) pop_one();
    }

    // Quote bars for a line at `depth`; an empty line between two blocks keeps only the bars both share.
    static std::string bars_n(int depth) {
        std::string o;
        for (int q = 0; q < std::min(depth, kMaxBars); q++) o += kBar;
        return o;
    }
    std::string bars() const { return bars_n(std::min(line_depth_, quote_depth_)); }

    void line_prefix() {
        if (plain_) return;
        line_depth_ = quote_depth_;
        out += bars_n(quote_depth_);
        for (int l = 1; l < std::min(list_depth_, kMaxBars); l++) out += std::string(kNbsp) + kNbsp + kNbsp;
        if (!marker_.empty()) out += marker_;
        else if (list_depth_ > 0) out += std::string(kNbsp) + kNbsp + kNbsp;
        marker_.clear();
    }

    void append(const std::string &piece) {
        if (out.size() + piece.size() <= limit_) {
            out += piece;
            return;
        }
        stopped = true;  // the cap holds for a big run, too
        if (plain_ && out.size() < limit_) out.append(piece, 0, limit_ - out.size());  // plain() cuts at a code point
    }

    // Everything that must come before the next visible character: line breaks, line prefix,
    // a pending space, the open tags, a pending "^".
    bool begin_content() {
        if (stopped) return false;
        if (out.size() > limit_) {
            stopped = true;
            return false;
        }
        if (pending_br_ > 0 && any_) {
            if (plain_) {
                out += '\n';
            } else {
                int have = 0;  // <br/> already at the end of out (code lines): never more than two in a row
                while (have < 2 && out.size() >= size_t(5 * (have + 1)) && out.compare(out.size() - 5 * (have + 1), 5, "<br/>") == 0) have++;
                const int n = std::min(pending_br_, 2 - have);
                for (int k = 0; k < n; k++) {
                    out += "<br/>";
                    if (k + 1 < n) out += bars();
                }
            }
            at_line_start_ = true;
        }
        pending_br_ = 0;
        if (at_line_start_) {
            line_prefix();
            at_line_start_ = false;
        } else if (pending_space_) {
            out += ' ';
        }
        pending_space_ = false;
        for (Entry &e : stack_) {
            if (e.emitted) continue;
            e.emitted = true;
            out += e.open;
        }
        if (caret_) {
            out += '^';
            caret_ = false;
        }
        any_ = true;
        epoch_++;
        return true;
    }

    void pre_text(std::string_view s) {
        for (size_t i = 0; i < s.size() && !stopped; i++) {
            char c = s[i];
            if (c == '\r') {
                if (i + 1 < s.size() && s[i + 1] == '\n') continue;
                c = '\n';
            }
            if (c == '\n') {
                pre_nl_++;
                pre_col0_ = true;
                pre_prev_sp_ = false;
                continue;
            }
            std::string piece;
            if (c == ' ') {
                const bool nb = pre_col0_ || pre_prev_sp_ || (i + 1 < s.size() && s[i + 1] == ' ');
                piece = nb ? kNbsp : " ";
                pre_prev_sp_ = true;
            } else if (c == '\t') {
                piece = std::string(kNbsp) + kNbsp + kNbsp + kNbsp;
                pre_prev_sp_ = true;
            } else {
                size_t j = i;
                while (j < s.size() && s[j] != ' ' && s[j] != '\t' && s[j] != '\r' && s[j] != '\n') j++;
                piece = clean(s.substr(i, j - i), true);
                i = j - 1;
                pre_prev_sp_ = false;
                if (piece.empty()) continue;
            }
            if (pre_nl_ > 0 && !pre_first_ && !stopped) {
                out += "<br/>";
                for (int k = 1; k < pre_nl_; k++) out += bars() + kNbsp + "<br/>";
                at_line_start_ = true;
            }
            pre_nl_ = 0;
            if (!begin_content()) return;
            append(piece);
            pre_col0_ = false;
            pre_first_ = false;
        }
    }

    void image(const Attrs &a) {
        if (plain_) return;
        if (in_a_ > 0) {
            text("[image]");
            return;
        }
        const std::string src = safe_href(a.src);
        if (src.empty()) return;
        Entry e{T::A};
        e.open = "<a href=\"" + escape(src, true) + "\">";
        e.close = "</a>";
        if (!push(std::move(e))) return;
        text("[image]");
        pop_one();
    }

    bool plain_;
    size_t limit_;
    std::vector<Entry> stack_;
    bool any_ = false, at_line_start_ = true, pending_space_ = false, caret_ = false;
    int epoch_ = 0, line_depth_ = 0, pending_br_ = 0, quote_depth_ = 0, list_depth_ = 0, in_pre_ = 0, in_a_ = 0, in_veil_ = 0, cells_ = 0, pre_nl_ = 0;
    bool pre_first_ = true, pre_col0_ = true, pre_prev_sp_ = false;
    std::string marker_;
};

// ---- the tokenizer, driving the renderer --------------------------------------------------------

bool starts_with_ci(std::string_view s, size_t i, std::string_view lit) {
    if (i + lit.size() > s.size()) return false;
    for (size_t k = 0; k < lit.size(); k++)
        if (lower(s[i + k]) != lit[k]) return false;
    return true;
}

void run(Renderer &r, std::string_view s) {
    const size_t n = s.size();
    size_t i = 0;
    while (i < n && !r.stopped) {
        if (s[i] != '<') {
            size_t j = s.find('<', i);
            if (j == std::string_view::npos) j = n;
            r.text(decode_entities(s.substr(i, j - i)));
            i = j;
            continue;
        }
        if (i + 1 < n && (s[i + 1] == '!' || s[i + 1] == '?')) {
            if (s.compare(i, 4, "<!--") == 0) {
                const size_t e = s.find("-->", i + 4);
                i = e == std::string_view::npos ? n : e + 3;
            } else {
                const size_t e = s.find('>', i);
                i = e == std::string_view::npos ? n : e + 1;
            }
            continue;
        }
        const bool is_end = i + 1 < n && s[i + 1] == '/';
        size_t q = i + 1 + (is_end ? 1 : 0);
        if (q >= n || !is_alpha(s[q])) {  // a literal "<"
            r.text("<");
            i++;
            continue;
        }
        const size_t n0 = q;
        while (q < n && !is_ws(s[q]) && s[q] != '/' && s[q] != '>') q++;
        std::string name;
        if (q - n0 <= 12)
            for (size_t k = n0; k < q; k++) name += lower(s[k]);
        Attrs a;
        bool closed = false;
        while (q < n) {
            while (q < n && (is_ws(s[q]) || s[q] == '/')) q++;
            if (q >= n) break;
            if (s[q] == '>') {
                q++;
                closed = true;
                break;
            }
            const size_t a0 = q;
            while (q < n && !is_ws(s[q]) && s[q] != '=' && s[q] != '>' && s[q] != '/') q++;
            if (q == a0) q++;  // a stray "=": make progress
            std::string an;
            if (q - a0 <= 8)
                for (size_t k = a0; k < q; k++) an += lower(s[k]);
            while (q < n && is_ws(s[q])) q++;
            std::string_view val;
            if (q < n && s[q] == '=') {
                q++;
                while (q < n && is_ws(s[q])) q++;
                if (q < n && (s[q] == '"' || s[q] == '\'')) {
                    const size_t e = s.find(s[q], q + 1);
                    if (e == std::string_view::npos) {
                        q = n;
                        break;
                    }
                    val = s.substr(q + 1, e - q - 1);
                    q = e + 1;
                } else {
                    const size_t v0 = q;
                    while (q < n && !is_ws(s[q]) && s[q] != '>') q++;
                    val = s.substr(v0, q - v0);
                }
            }
            if (an == "href") a.href = decode_entities(val);
            else if (an == "src") a.src = decode_entities(val);
            else if (an == "class") a.cls = decode_entities(val);
            else if (an == "start") a.start = decode_entities(val);
        }
        if (!closed) break;  // a tag cut off by the end of the text: dropped
        i = q;
        if (is_end) {
            r.end(lookup(name));
            continue;
        }
        if (name == "script" || name == "style") {  // raw text: skipped whole
            size_t p = i;
            while ((p = s.find("</", p)) != std::string_view::npos && !starts_with_ci(s, p + 2, name)) p += 2;
            if (p == std::string_view::npos) {
                i = n;
            } else {
                const size_t e = s.find('>', p);
                i = e == std::string_view::npos ? n : e + 1;
            }
            continue;
        }
        r.start(lookup(name), a);
    }
    r.finish();
}

}  // namespace

std::string decode_entities(std::string_view t) {
    std::string o;
    o.reserve(t.size());
    for (size_t i = 0; i < t.size();) {
        if (t[i] != '&') {
            size_t j = t.find('&', i);
            if (j == std::string_view::npos) j = t.size();
            o.append(t.substr(i, j - i));
            i = j;
            continue;
        }
        const size_t lim = std::min(t.size(), i + 12);
        size_t semi = i + 1;
        while (semi < lim && t[semi] != ';') semi++;
        bool ok = false;
        uint32_t cp = 0;
        if (semi < lim) {
            const std::string_view name = t.substr(i + 1, semi - i - 1);
            if (name.size() >= 2 && name[0] == '#') {
                const bool hex = name[1] == 'x' || name[1] == 'X';
                const std::string_view digits = name.substr(hex ? 2 : 1);
                if (!digits.empty() && digits.size() <= (hex ? 6u : 7u)) {
                    ok = true;
                    for (char c : digits) {
                        int d = -1;
                        if (c >= '0' && c <= '9') d = c - '0';
                        else if (hex && c >= 'a' && c <= 'f') d = c - 'a' + 10;
                        else if (hex && c >= 'A' && c <= 'F') d = c - 'A' + 10;
                        if (d < 0) {
                            ok = false;
                            break;
                        }
                        cp = cp * (hex ? 16 : 10) + uint32_t(d);
                    }
                    if (ok && (cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))) cp = 0xFFFD;
                }
            } else {
                for (const Ent &e : kEnts)
                    if (name == e.name) {
                        cp = e.cp;
                        ok = true;
                        break;
                    }
            }
        }
        if (ok) {
            append_utf8(o, cp);
            i = semi + 1;
        } else {
            o += '&';
            i++;
        }
    }
    return o;
}

std::string escape(std::string_view s, bool attribute) {
    std::string o;
    o.reserve(s.size());
    for (char c : s) {
        switch (c) {
        case '&': o += "&amp;"; break;
        case '<': o += "&lt;"; break;
        case '>': o += "&gt;"; break;
        case '"':
            if (attribute) o += "&quot;";
            else o += c;
            break;
        case '\'':
            if (attribute) o += "&#39;";
            else o += c;
            break;
        default: o += c;
        }
    }
    return o;
}

std::string label_html(std::string_view reddit_html) {
    Renderer r(false, kMaxOut);
    run(r, reddit_html);
    if (r.out.empty()) return "";
    return "<html>" + r.out + "</html>";
}

std::string plain(std::string_view reddit_html, size_t max_chars) {
    const size_t cap = std::min<size_t>(max_chars, kMaxOut);
    Renderer r(true, cap * 4 + 16);
    run(r, reddit_html);
    std::string &o = r.out;
    size_t cps = 0, cut = std::string::npos;
    for (size_t i = 0; i < o.size(); i++) {
        if ((static_cast<unsigned char>(o[i]) & 0xC0) == 0x80) continue;
        if (cps == max_chars) {
            cut = i;
            break;
        }
        cps++;
    }
    if (cut == std::string::npos) return o;
    o.resize(cut);
    while (!o.empty() && (o.back() == ' ' || o.back() == '\n')) o.pop_back();
    return o + "\xE2\x80\xA6";
}

}  // namespace phx::text
