// The four commands through the real dispatcher: replies, errors, and the thumb event.
#include <cstdlib>
#include <fstream>

#include "check.h"
#include "harness.h"

using namespace media_test;
using phx::Cache;

namespace {
bool has(const std::string &s, const std::string &needle) { return s.find(needle) != std::string::npos; }
}  // namespace

int main() {
    char tmpl[] = "/tmp/phx_cmds_XXXXXX";
    const std::string root = mkdtemp(tmpl);
    const std::string jpeg = std::string("\xFF\xD8\xFF\xE0", 4) + "0123456789abcdef";
    Server srv([&](Server &, const Req &r) { r.path == "/a.jpg" ? reply(r, 200, jpeg) : reply(r, 404, ""); });
    {
        Engine e(root);
        // thumbs: bad requests
        CHECK(has(e.ask("1", R"({"@":"1","cmd":"thumbs"})"), "\"code\":\"bad_request\""));
        CHECK(has(e.ask("2", R"({"@":"2","cmd":"thumbs","urls":"x"})"), "\"code\":\"bad_request\""));
        CHECK(has(e.ask("3", R"({"@":"3","cmd":"thumbs","urls":[1]})"), "\"code\":\"bad_request\""));
        std::string many = "[";
        for (int i = 0; i < 201; i++) many += std::string(i ? "," : "") + "\"http://127.0.0.1:1/" + std::to_string(i) + ".jpg\"";
        CHECK(has(e.ask("4", R"({"@":"4","cmd":"thumbs","urls":)" + many + "]}"), "\"code\":\"bad_request\""));
        std::string ok200 = "[";
        for (int i = 0; i < 200; i++) ok200 += std::string(i ? "," : "") + "\"ftp://x/" + std::to_string(i) + "\"";
        CHECK_EQ(e.ask("5", R"({"@":"5","cmd":"thumbs","urls":)" + ok200 + "]}"), R"({"@":"5","ok":true,"result":{"files":{}}})");

        // thumbs: fetched in the background, then in the cache with its path
        const std::string url = srv.url("/a.jpg"), bad = srv.url("/zzz.jpg");
        const size_t m = e.mark();
        CHECK_EQ(e.ask("6", R"({"@":"6","cmd":"thumbs","urls":[")" + url + R"(",")" + bad + R"("],"front":true})"),
                 R"({"@":"6","ok":true,"result":{"files":{}}})");
        const std::string file = root + "/cache/" + Cache::hash(url) + ".jpg";
        CHECK(has(e.wait_line({"\"ev\":\"thumb\"", "\"url\":\"" + url + "\"", "\"file\":\"" + file + "\"", "\"error\":\"\""}, m), "thumb"));
        CHECK(has(e.wait_line({"\"ev\":\"thumb\"", "\"url\":\"" + bad + "\"", "\"file\":\"\"", "\"error\":\"not_found\""}, m), "thumb"));
        CHECK_EQ(e.ask("7", R"({"@":"7","cmd":"thumbs","urls":[")" + url + R"("]})"),
                 R"({"@":"7","ok":true,"result":{"files":{")" + url + R"(":")" + file + R"("}}})");

        // cache
        const std::string c = e.ask("8", R"({"@":"8","cmd":"cache"})");
        CHECK(has(c, "\"cap_mb\":256"));
        CHECK(has(c, "\"bytes\":" + std::to_string(jpeg.size())));
        CHECK(has(e.ask("9", R"({"@":"9","cmd":"cache","cap_mb":512})"), "\"cap_mb\":512"));
        CHECK(has(e.ask("10", R"({"@":"10","cmd":"cache","cap_mb":300})"), "\"code\":\"bad_request\""));
        CHECK(has(e.ask("11", R"({"@":"11","cmd":"cache","clear":true})"), R"("result":{"bytes":0,"cap_mb":512})"));
        CHECK(!std::ifstream(file).good());

        // media
        CHECK(has(e.ask("12", R"({"@":"12","cmd":"media"})"), "\"code\":\"bad_request\""));
        CHECK(has(e.ask("13", R"({"@":"13","cmd":"media","url":"https://www.youtube.com/watch?v=x"})"), "\"code\":\"unsupported\""));
        CHECK(has(e.ask("14", R"({"@":"14","cmd":"media","url":"https://v.redd.it/x","max_height":"tall"})"), "\"code\":\"bad_request\""));
        CHECK_EQ(e.ask("15", R"({"@":"15","cmd":"media_cancel","url":"https://v.redd.it/nothing"})"), R"({"@":"15","ok":true,"result":{}})");
        CHECK(has(e.ask("16", R"({"@":"16","cmd":"media_cancel"})"), "\"code\":\"bad_request\""));
        // a plain mp4 from the loopback server: pending, then ready, then ready at once
        const std::string mp4 = std::string("\0\0\0\x18" "ftypisom\0\0\2\0", 16) + "body";
        Server vs([&](Server &, const Req &r) { reply(r, 200, mp4); });
        const std::string vu = vs.url("/clip.mp4");
        const size_t m2 = e.mark();
        CHECK_EQ(e.ask("17", R"({"@":"17","cmd":"media","url":")" + vu + R"("})"), R"({"@":"17","ok":true,"result":{"state":"pending"}})");
        const std::string vf = root + "/cache/" + Cache::hash(vu + "|480") + ".mp4";
        CHECK(has(e.wait_line({"\"ev\":\"media\"", "\"state\":\"ready\"", "\"file\":\"" + vf + "\"", "\"w\":0", "\"h\":0", "\"audio\":true"}, m2), "ready"));
        CHECK(has(e.ask("18", R"({"@":"18","cmd":"media","url":")" + vu + R"("})"),
                  R"("result":{"state":"ready","file":")" + vf + R"(","w":0,"h":0,"duration_s":0,"audio":true})"));
    }   // ~Engine: the owner is dropped after run() returns
    std::system(("rm -rf " + root).c_str());
    return check_done();
}
