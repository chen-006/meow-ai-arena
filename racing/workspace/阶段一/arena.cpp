// 对战器（Windows）。起选手程序、管计时、换座位、出统计和回放。裁判在 race.hpp。
// 编译：g++ -std=c++17 -O2 -static arena.cpp -o arena.exe
#define _WIN32_WINNT 0x0601
#define NOMINMAX
#include <windows.h>
#include <x86intrin.h>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include "race.hpp"
using namespace race; using std::string; using std::vector;

static double nowMs() { static LARGE_INTEGER f{}; if (!f.QuadPart) QueryPerformanceFrequency(&f); LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart * 1000. / f.QuadPart; }
static double gTsc = 1;   // 每毫秒多少个时钟周期
static void calibrate() { const double a = nowMs(); const unsigned long long c = __rdtsc(); while (nowMs() - a < 40) {} gTsc = double(__rdtsc() - c) / (nowMs() - a); }
static HANDLE gJob; static std::mutex gSpawn;

struct Cmd { Order o{}; int msg[4]{}; string say; };

struct Bot {   // 一个选手进程
    PROCESS_INFORMATION pi{}; HANDLE job = 0, in = 0, out = 0; std::thread rd; std::mutex m; std::condition_variable cv; std::deque<std::pair<double, string>> q; bool eof = false;
    string fail; double t0 = 0, c0 = 0, sum = 0, worst = 0, first = 0; int turns = 0, late = 0; vector<float> ms;
    void start(const string& exe, long long core, const string& errFile) {
        std::lock_guard<std::mutex> g(gSpawn);   // 句柄继承：一次只起一个
        SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE}; HANDLE ir, iw, orr, ow, er;
        CreatePipe(&ir, &iw, &sa, 1 << 16); CreatePipe(&orr, &ow, &sa, 1 << 16);
        SetHandleInformation(iw, HANDLE_FLAG_INHERIT, 0); SetHandleInformation(orr, HANDLE_FLAG_INHERIT, 0);
        er = CreateFileA(errFile.empty() ? "NUL" : errFile.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, errFile.empty() ? OPEN_EXISTING : CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        STARTUPINFOA si{}; si.cb = sizeof si; si.dwFlags = STARTF_USESTDHANDLES; si.hStdInput = ir; si.hStdOutput = ow; si.hStdError = er;
        string c = "\"" + exe + "\""; vector<char> buf(c.begin(), c.end()); buf.push_back(0);
        const BOOL ok = CreateProcessA(nullptr, buf.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr, &si, &pi);
        CloseHandle(ir); CloseHandle(ow); CloseHandle(er); in = iw; out = orr;
        if (!ok) { fail = "起不来"; eof = true; return; }
        AssignProcessToJobObject(gJob, pi.hProcess);
        job = CreateJobObjectA(nullptr, nullptr); JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{};   // 每个程序：内存 768 MB，不能起子进程
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_ACTIVE_PROCESS | JOB_OBJECT_LIMIT_PROCESS_MEMORY | JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE; li.BasicLimitInformation.ActiveProcessLimit = 1; li.ProcessMemoryLimit = SIZE_T(768) << 20;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li); AssignProcessToJobObject(job, pi.hProcess);
        if (core >= 0) SetProcessAffinityMask(pi.hProcess, 1ull << core); ResumeThread(pi.hThread);
        rd = std::thread([this] {
            string cur; char b[4096]; DWORD n;
            while (ReadFile(out, b, sizeof b, &n, nullptr) && n) {
                const double t = nowMs(); std::lock_guard<std::mutex> g(m);
                for (DWORD i = 0; i < n; i++) if (b[i] == '\n') { if (!cur.empty() && cur.back() == '\r') cur.pop_back(); if (cur.find_first_not_of(" \t") != string::npos) q.push_back({t, cur}); cur.clear(); } else if (cur.size() < 4096) cur += b[i];
                cv.notify_all();
            }
            std::lock_guard<std::mutex> g(m); eof = true; cv.notify_all();
        });
    }
    bool extra() { std::lock_guard<std::mutex> g(m); return !q.empty(); }   // 上一回合的指令收完以后，还剩没读的行
    double cpu() const { ULONG64 c = 0; QueryProcessCycleTime(pi.hProcess, &c); return double(c) / gTsc; }   // 用掉的 CPU 毫秒
    void send(const string& s) { if (fail.empty()) { DWORD n; if (!WriteFile(in, s.data(), DWORD(s.size()), &n, nullptr)) fail = "程序已退出"; } }
    // 读 k 行指令。limit 是本回合限时，grace 是宽限。墙上时间超了再看 CPU 时间：程序自己没算超、只是被系统耽误的不算犯规，最多等 4 秒（首回合 15 秒）
    bool orders(int k, double limit, double grace, bool duet, Cmd* r) {
        if (!fail.empty()) return false;
        double last = t0; std::unique_lock<std::mutex> g(m);
        for (int i = 0; i < k; i++) {
            while (q.empty() && !eof) { double w = t0 + limit + grace - nowMs(); if (w <= 0) { if (cpu() - c0 > limit + grace || nowMs() - t0 > (limit > 500 ? 15000 : 4000)) break; w = 2; } cv.wait_for(g, std::chrono::microseconds(int(w * 1000) + 200)); }
            if (q.empty()) { char s[64]; snprintf(s, 64, "超时（>%.0f 毫秒）", limit + grace); fail = eof ? "程序退出" : s; return false; }
            last = q.front().first; const string l = q.front().second; q.pop_front(); const char* p = l.c_str(); char *e, w[32];
            auto bad = [&] { string s = l.substr(0, 40); for (char& c : s) if (c == '"' || c == '\\' || (unsigned char)c < 32 || (unsigned char)c > 126) c = '?'; fail = "输出不合法：" + s; return false; };
            double x = strtod(p, &e); if (e == p) return bad(); p = e; double y = strtod(p, &e); if (e == p) return bad(); p = e; int used = 0;
            if (sscanf(p, "%31s%n", w, &used) != 1) return bad(); p += used; int pw; for (char* c = w; *c; c++) *c = char(toupper(*c));
            if (!strcmp(w, "SHIELD")) pw = SHIELD; else if (!strcmp(w, "BOOST")) pw = BOOST; else { pw = int(strtol(w, &e, 10)); if (e == w || *e || pw < 0 || pw > 200) return bad(); }
            if (!(std::fabs(x) < 1e9 && std::fabs(y) < 1e9)) return bad();
            r[i].o = {int(x), int(y), pw};
            if (duet) for (int j = 0; j < 4; j++) { long v = strtol(p, &e, 10); if (e == p) break; p = e; r[i].msg[j] = int(std::max(-1000000000L, std::min(1000000000L, v))); }
            while (*p == ' ') p++; if (*p == '#') p++; while (*p == ' ') p++; r[i].say = string(p).substr(0, 90);
        }
        const double d = last - t0; if (!turns++) first = d; else { sum += d; worst = std::max(worst, d); ms.push_back(float(d)); }
        const double used = d > limit ? std::min(d, cpu() - c0) : d; if (used > limit) ++late;
        if (used > limit + grace) { char s[64]; snprintf(s, 64, "超时（%.0f 毫秒）", used); fail = s; return false; }
        return true;
    }
    void stop() {
        if (in) { CloseHandle(in); in = 0; }
        if (pi.hProcess) { TerminateProcess(pi.hProcess, 0); WaitForSingleObject(pi.hProcess, 3000); CloseHandle(pi.hProcess); CloseHandle(pi.hThread); pi = {}; }
        if (job) { CloseHandle(job); job = 0; }
        if (rd.joinable()) rd.join(); if (out) { CloseHandle(out); out = 0; }
    }
    ~Bot() { stop(); }
};

struct Side { string name; vector<string> exe; bool lone = false; };             // 一方：一个或两个程序
struct Opt { string mode, maps, out, replay, err; int games = 0, jobs = 1, jitter = 30, laps = 3; unsigned seed = 1; double first = 1000, limit = 75, grace = 25; bool shift = true, mirror = false, quiet = false; vector<int> cores; };
struct Track { string name; vector<V> cp; };
struct Plan { int set, tr; Track track; vector<int> seat; };   // seat[k]：第 k 个座位（队）坐的是哪一方
struct Out { Plan plan; vector<double> score; vector<int> rank, passed; vector<string> fault; vector<Bot*> dummy; string why; int turns = 0; long long cap = 0;
    vector<vector<float>> ms; vector<double> firstMs; vector<int> late; vector<int> finish; vector<double> time; };

static string esc(const string& s) {   // 转义，并丢掉不完整的 UTF-8
    string r; for (size_t i = 0; i < s.size();) { unsigned char c = s[i]; int n = c < 128 ? 1 : c >> 5 == 6 ? 2 : c >> 4 == 14 ? 3 : c >> 3 == 30 ? 4 : 0; bool ok = n && i + n <= s.size(); for (int k = 1; ok && k < n; k++) ok = ((unsigned char)s[i + k] >> 6) == 2;
        if (!ok) { ++i; continue; } if (c == '"' || c == '\\') r += '\\'; if (c >= 32) r.append(s, i, n); i += n; } return r; }

static Out play(const Plan& pl, const vector<Side>& sides, const Opt& op, const vector<int>& cores, int id) {
    const bool lap = op.mode == "lap", solo = lap || op.mode == "ffa", team = op.mode == "team"; Out R; R.plan = pl; const int K = int(pl.seat.size()); vector<int> tm;
    for (int k = 0; k < K; k++) for (int j = 0; j < (team ? 2 : 1); j++) tm.push_back(k);
    const int P = int(tm.size()); Race r; r.record = !op.replay.empty(); const vector<V> st = Race::arc(pl.track.cp, P); r.init(pl.track.cp, op.laps, tm, solo, solo ? &st : nullptr);
    struct Ctl { Bot b; int side; vector<int> pods; bool duet, lone = false; }; vector<std::unique_ptr<Ctl>> C;   // 每个进程管哪几辆车
    for (int k = 0; k < K; k++) { const Side& s = sides[pl.seat[k]]; const bool two = team && s.exe.size() == 2;
        for (size_t j = 0; j < s.exe.size(); j++) { auto c = std::make_unique<Ctl>(); c->side = k; c->duet = two && !s.lone; const bool lone = two && s.lone; if (team && !two) c->pods = {2 * k, 2 * k + 1}; else c->pods = {team ? 2 * k + int(j) : k}; c->lone = lone;
            char ef[64]; snprintf(ef, 64, "_%04d_%s_%d.txt", id, solo ? "s" : "t", k * 2 + int(j)); c->b.start(s.exe[j], cores.empty() ? -1 : cores[C.size() % cores.size()], op.err.empty() ? "" : op.err + "\\" + s.name + ef); C.push_back(std::move(c)); } }
    { std::ostringstream s; s << op.laps << "\n" << pl.track.cp.size() << "\n"; for (V c : pl.track.cp) s << int(c.x) << " " << int(c.y) << "\n";
      for (auto& c : C) c->b.send(s.str() + (c->duet ? std::to_string(c->pods[0] % 2) + "\n" : team && !c->lone ? "" : std::to_string(P) + "\n")); }
    int msg[MAXP][4]{}; std::ostringstream log; bool firstTurn = true; int res = 2; vector<int> faultTeam(K, 0); R.fault.assign(K, "");
    while (solo ? (lap ? !r.q[0].state && r.turn < 500 : !r.over()) : res == 2) {
        vector<string> row(P); std::ostringstream ob;
        for (int i = 0; i < P; i++) { const Pod& p = r.q[i]; char b[128]; const int nx = (p.passed + 1) % r.n;
            if (p.state) snprintf(b, 128, "-100000 -100000 0 0 0 -1\n"); else snprintf(b, 128, "%d %d %d %d %d %d\n", int(p.p.x), int(p.p.y), int(p.v.x), int(p.v.y), r.degrees(i), nx); row[i] = b;
            if (r.record) ob << (i ? "," : "") << int(p.p.x) << "," << int(p.p.y) << "," << int(p.v.x) << "," << int(p.v.y) << "," << r.degrees(i) << "," << (p.state ? -1 : nx); }
        auto alive = [&](Ctl& c) { return !r.q[c.pods[0]].state; };
        for (auto& c : C) if (alive(*c)) { string s; const int me = c->pods[0];
            if (!team) for (int j = 0; j < P; j++) s += row[(me + j) % P];
            else { const int a = c->pods[0], base = 2 * c->side, op0 = 2 * (1 - c->side); s = row[a] + row[base + 1 - a % 2] + row[op0] + row[op0 + 1]; if (c->duet) { const int* q = msg[base + 1 - a % 2]; s += std::to_string(q[0]) + " " + std::to_string(q[1]) + " " + std::to_string(q[2]) + " " + std::to_string(q[3]) + "\n"; } }
            if (c->b.extra()) c->b.fail = "一回合写了多行"; c->b.t0 = nowMs(); c->b.c0 = r.turn ? c->b.cpu() : 0; c->b.send(s); }
        Cmd cmd[MAXP]; Order o[MAXP]{}; int nm[MAXP][4]{};
        auto blame = [&](int k, const string& w) { faultTeam[k] = 1; if (R.fault[k].empty()) R.fault[k] = w; };
        for (auto& c : C) if (alive(*c)) { Cmd t[2]; if (!c->b.orders(int(c->pods.size()), r.turn ? op.limit : op.first, op.grace, c->duet, t)) { blame(c->side, c->b.fail); continue; }
            for (size_t j = 0; j < c->pods.size(); j++) { const int i = c->pods[j]; cmd[i] = t[j]; o[i] = t[j].o; memcpy(nm[i], t[j].msg, sizeof nm[i]); if (len2(V{double(o[i].x), double(o[i].y)} - r.q[i].p) == 0) blame(c->side, "目标点和车重合"); } }
        bool stop = false;
        for (int k = 0; k < K; k++) if (faultTeam[k]) { if (solo) { if (!r.q[k].state) r.leave(k, RETIRED); } else stop = true; }
        if (stop) { res = faultTeam[0] && faultTeam[1] ? 0 : faultTeam[0] ? -1 : 1; break; }
        if (solo && (lap ? r.q[0].state != 0 : r.over())) break;
        r.step(o); memcpy(msg, nm, sizeof msg); if (!solo) res = r.result();
        if (r.record) { log << (firstTurn ? "" : ",\n") << "[[" << ob.str() << "],["; firstTurn = false; for (int i = 0; i < P; i++) log << (i ? "," : "") << o[i].x << "," << o[i].y << "," << o[i].power;
            log << "],{"; string sep; char b[128];
            if (!r.hits.empty()) { log << "\"hit\":["; for (size_t i = 0; i < r.hits.size(); i++) { auto& h = r.hits[i]; snprintf(b, 128, "%s[%.5f,%d,%d,%.1f,%.1f,%.1f]", i ? "," : "", h.t, h.a, h.b, h.at.x, h.at.y, h.impulse); log << b; } log << "]"; sep = ","; }
            if (!r.passes.empty()) { log << sep << "\"pass\":["; for (size_t i = 0; i < r.passes.size(); i++) { auto& h = r.passes[i]; snprintf(b, 128, "%s[%.5f,%d,%d]", i ? "," : "", h.t, h.pod, h.passed); log << b; } log << "]"; sep = ","; }
            bool duet = false, say = false; for (auto& c : C) duet |= c->duet; for (int i = 0; i < P; i++) say |= !cmd[i].say.empty();
            if (duet) { log << sep << "\"msg\":["; for (int i = 0; i < P; i++) log << (i ? ",[" : "[") << nm[i][0] << "," << nm[i][1] << "," << nm[i][2] << "," << nm[i][3] << "]"; log << "]"; sep = ","; }
            if (say) { log << sep << "\"say\":["; for (int i = 0; i < P; i++) log << (i ? "," : "") << "\"" << esc(cmd[i].say) << "\""; log << "]"; }
            log << "}]"; }
        for (auto& c : C) if (!alive(*c)) c->b.stop();
    }
    R.turns = r.turn; R.cap = r.capHits; R.finish.assign(K, 0); R.passed.assign(K, 0); R.time.assign(K, -1);
    for (int i = 0; i < P; i++) { R.passed[tm[i]] = std::max(R.passed[tm[i]], r.q[i].passed); if (r.q[i].passed >= r.need) { R.finish[tm[i]] = 1; if (R.time[tm[i]] < 0 || r.q[i].done < R.time[tm[i]]) R.time[tm[i]] = r.q[i].done; } }
    if (solo) { R.rank = r.ranks(); for (int k = 0; k < K; k++) { double s = 0; for (int j = 0; j < K; j++) if (j != k) s += R.rank[k] < R.rank[j] ? 1 : R.rank[k] == R.rank[j] ? .5 : 0; R.score.push_back(K > 1 ? s / (K - 1) : 1); } R.why = lap ? (R.finish[0] ? "冲线" : R.fault[0].empty() ? r.turn >= 500 ? "满 500 回合" : "100 回合没过点" : "犯规") : r.turn >= 500 ? "满 500 回合" : "只剩一辆在跑"; }
    else { R.rank = {res >= 0 ? 1 : 2, res <= 0 ? 1 : 2}; R.score = {(1 + res) / 2., (1 - res) / 2.}; bool f = false; for (int k = 0; k < K; k++) f |= faultTeam[k];
        R.why = f ? "犯规" : R.finish[0] || R.finish[1] ? "冲线" : r.expired(0) || r.expired(1) ? "100 回合没过点" : "满 500 回合"; }
    R.ms.resize(K); R.firstMs.assign(K, 0); R.late.assign(K, 0);
    for (auto& c : C) { c->b.stop(); R.ms[c->side].insert(R.ms[c->side].end(), c->b.ms.begin(), c->b.ms.end()); R.firstMs[c->side] = std::max(R.firstMs[c->side], c->b.first); R.late[c->side] += c->b.late; }
    if (r.record) { std::ostringstream h; h << "{\"mode\":\"" << op.mode << "\",\"map\":\"" << pl.track.name << "\",\"laps\":" << op.laps << ",\"track\":["; for (size_t i = 0; i < pl.track.cp.size(); i++) h << (i ? ",[" : "[") << int(pl.track.cp[i].x) << "," << int(pl.track.cp[i].y) << "]";
        h << "],\"seats\":["; for (int k = 0; k < K; k++) h << (k ? "," : "") << "\"" << esc(sides[pl.seat[k]].name) << "\""; h << "],\"team\":["; for (int i = 0; i < P; i++) h << (i ? "," : "") << tm[i];
        h << "],\"rank\":["; for (int k = 0; k < K; k++) h << (k ? "," : "") << R.rank[k]; h << "],\"passed\":["; for (int i = 0; i < P; i++) h << (i ? "," : "") << r.q[i].passed;
        h << "],\"finish_time\":["; for (int i = 0; i < P; i++) { char b[32]; snprintf(b, 32, "%.4f", r.q[i].done < 1e8 ? r.q[i].done : -1.); h << (i ? "," : "") << b; }
        h << "],\"left\":["; for (int i = 0; i < P; i++) h << (i ? "," : "") << (r.q[i].state ? r.q[i].left : -1);
        h << "],\"fault\":["; for (int k = 0; k < K; k++) h << (k ? "," : "") << "\"" << esc(R.fault[k]) << "\""; h << "],\"why\":\"" << R.why << "\",\n\"turns\":[\n" << log.str() << "\n]}\n";
        char fn[64]; snprintf(fn, 64, "%04d_", id); string nm = fn; for (int k = 0; k < K; k++) nm += (k ? "_" : "") + sides[pl.seat[k]].name; std::ofstream(op.replay + "\\" + nm + ".json", std::ios::binary) << h.str(); }
    return R;
}

static vector<string> splitS(const string& s, char c) { vector<string> r; string t; std::istringstream i(s); while (std::getline(i, t, c)) r.push_back(t); return r; }
static const char* HELP =
"用法：\n"
"  arena duel 甲.exe 乙.exe [选项]              单车 1v1（官方规则，每方一辆车）\n"
"  arena ffa  甲.exe 乙.exe 丙.exe 丁.exe [选项]  多人赛，2～8 个程序各开一辆车，各自为战\n"
"  arena team 甲方 乙方 [选项]                  双车对抗。一方写成 a.exe（一个程序开两辆车）或 a.exe+b.exe（两个程序各开一辆）\n"
"  arena lap  甲.exe [选项]                     场上只有自己一辆车，测跑完三圈要多少回合（正式比赛没有这一项）\n"
"      写成 stage1:a.exe+b.exe 就是拿两份第一阶段的单车程序各开一辆：它们收到的是单车格式（4 辆车），互相不通气\n"
"程序可以写成 名字=路径，统计和回放里就用这个名字。\n"
"选项：\n"
"  --maps 文件      每行一张图：名字 x0 y0 x1 y1 …（# 开头的行忽略）。默认 duel、team 用 maps\\duel.txt，ffa 用 maps\\ffa.txt\n"
"  --games N        局数。duel、team 每张图换边各打一局；ffa 每张图轮换座位，一轮是人数那么多局。默认两轮\n"
"  --seed S         换一批抖动、起点和座次\n"
"  --jobs J         同时打几局。每局每个程序占一个核，别开得比空闲的核多，否则会超时、成绩失真\n"
"  --replay 目录    存回放（json）\n"
"  --stderr 目录    把各程序的 stderr 存下来，方便调试\n"
"  --out 文件       每局一行 json 追加进去\n"
"  --jitter D       圈点随机抖动 ±D，默认 30（官方值）；  --noshift  不随机换起点；  --mirror  左右镜像的图也打\n"
"  --limit 75 --first 1000 --grace 25   限时（毫秒）；超过限时只记一次，超过限时加宽限才算犯规。\n"
"                   墙上时间超了会再看 CPU 时间，只是被别的进程耽误的不算\n"
"  --cores 0,2,4    绑核，每个程序一个\n";

int main(int argc, char** argv) {
    SetConsoleOutputCP(65001); calibrate(); setvbuf(stdout, nullptr, _IOFBF, 1 << 16);
    gJob = CreateJobObjectA(nullptr, nullptr); JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{}; li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE; SetInformationJobObject(gJob, JobObjectExtendedLimitInformation, &li, sizeof li);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);   // 选手程序崩溃时不弹窗
    if (argc < 4) { fputs(HELP, stdout); return 1; }
    Opt op; op.mode = argv[1]; vector<Side> sides; const string exeDir = [&] { char b[MAX_PATH]; GetModuleFileNameA(nullptr, b, MAX_PATH); string s = b; return s.substr(0, s.find_last_of("\\/")); }();
    if (op.mode != "duel" && op.mode != "ffa" && op.mode != "team" && op.mode != "lap") { fputs(HELP, stdout); return 1; }
    if (op.mode == "ffa") op.shift = false; int seen = 0;
    for (int i = 2; i < argc; i++) { const string a = argv[i]; auto val = [&]() -> string { if (++i >= argc) { printf("%s 后面缺值\n", a.c_str()); fflush(stdout); exit(1); } return argv[i]; };
        if (a == "--maps") op.maps = val(); else if (a == "--games") op.games = stoi(val()); else if (a == "--seed") op.seed = unsigned(stoul(val())); else if (a == "--jobs") op.jobs = stoi(val()); else if (a == "--replay") op.replay = val(); else if (a == "--stderr") op.err = val(); else if (a == "--out") op.out = val();
        else if (a == "--jitter") op.jitter = stoi(val()); else if (a == "--noshift") op.shift = false; else if (a == "--shift") op.shift = true; else if (a == "--mirror") op.mirror = true; else if (a == "--limit") op.limit = stod(val()); else if (a == "--first") op.first = stod(val()); else if (a == "--grace") op.grace = stod(val()); else if (a == "--quiet") op.quiet = true;
        else if (a == "--cores") for (auto& c : splitS(val(), ',')) op.cores.push_back(stoi(c)); else if (a.substr(0, 2) == "--") { printf("不认识的选项 %s\n", a.c_str()); return 1; }
        else { Side s; string v = a; const size_t e = a.find('='); if (e != string::npos) { s.name = a.substr(0, e); v = a.substr(e + 1); }
            if (v.substr(0, 7) == "stage1:") s.lone = true, v = v.substr(7); s.exe = splitS(v, '+'); for (string& x : s.exe) { char full[MAX_PATH]; if (GetFileAttributesA(x.c_str()) == INVALID_FILE_ATTRIBUTES && GetFileAttributesA((x + ".exe").c_str()) != INVALID_FILE_ATTRIBUTES) x += ".exe"; if (GetFileAttributesA(x.c_str()) == INVALID_FILE_ATTRIBUTES) { printf("找不到程序：%s\n", x.c_str()); return 1; } GetFullPathNameA(x.c_str(), MAX_PATH, full, nullptr); x = full; }
            if (s.name.empty()) for (string& x : s.exe) { string f = x.substr(x.find_last_of("\\/") + 1); f = f.substr(0, f.find_last_of('.')); s.name += (s.name.empty() ? "" : "+") + f; }
            for (auto& t : sides) if (t.name == s.name) s.name += "'"; sides.push_back(s); } }
    const int K = int(sides.size()); (void)seen; if (op.mode == "lap" ? K != 1 : op.mode == "ffa" ? K < 2 || K > MAXP : K != 2) { printf("程序个数不对：%d\n", K); return 1; }
    for (auto& s : sides) if (s.exe.size() > (op.mode == "team" ? 2u : 1u)) { printf("%s 程序太多\n", s.name.c_str()); return 1; }
    if (op.maps.empty()) op.maps = exeDir + (op.mode == "ffa" ? "\\maps\\ffa.txt" : "\\maps\\duel.txt");
    vector<Track> M; { std::ifstream f(op.maps); string l; while (std::getline(f, l)) { std::istringstream s(l); Track t; if (!(s >> t.name) || t.name[0] == '#') continue; V c; while (s >> c.x >> c.y) t.cp.push_back(c); if (t.cp.size() >= 2 && t.cp.size() <= 8) M.push_back(t); } }
    if (M.empty()) { printf("没读到地图：%s\n", op.maps.c_str()); return 1; }
    if (!op.games) op.games = op.mode == "lap" ? int(M.size()) * 4 : 2 * K; if (!op.replay.empty()) CreateDirectoryA(op.replay.c_str(), nullptr); if (!op.err.empty()) CreateDirectoryA(op.err.c_str(), nullptr);
    vector<Plan> plans; { std::mt19937 g(op.seed); vector<int> ord(M.size()); std::iota(ord.begin(), ord.end(), 0); std::shuffle(ord.begin(), ord.end(), g); auto rnd = [&](int n) { return int(g() % unsigned(n)); }; Track cur;
        for (int s = 0; int(plans.size()) < op.games; s++) { Plan p; p.set = s; const int b = op.mirror ? s / 2 : s; p.tr = ord[b % M.size()];
            if (!op.mirror || s % 2 == 0) { cur = M[p.tr]; for (V& c : cur.cp) { c.x += rnd(2 * op.jitter + 1) - op.jitter; c.y += rnd(2 * op.jitter + 1) - op.jitter; } if (op.shift) std::rotate(cur.cp.begin(), cur.cp.begin() + rnd(int(cur.cp.size())), cur.cp.end()); }
            else { for (V& c : cur.cp) c.x = 16000 - c.x; cur.name += "_镜像"; }
            p.track = cur; p.seat.resize(K); std::iota(p.seat.begin(), p.seat.end(), 0); if (op.mode == "ffa") std::shuffle(p.seat.begin(), p.seat.end(), g);
            for (int k = 0; k < K && int(plans.size()) < op.games; k++) { plans.push_back(p); std::rotate(p.seat.begin(), p.seat.begin() + 1, p.seat.end()); } } }
    int per = 0; for (auto& s : sides) per += int(s.exe.size()); if (!op.cores.empty()) op.jobs = std::max(1, std::min(op.jobs, int(op.cores.size()) / per));
    vector<Out> R(plans.size()); std::atomic<int> next{0}; std::mutex mu; std::ofstream of; if (!op.out.empty()) of.open(op.out, std::ios::app | std::ios::binary); const double T = nowMs(); vector<std::thread> W;
    for (int w = 0; w < op.jobs; w++) W.emplace_back([&, w] { vector<int> c; if (!op.cores.empty()) for (int i = 0; i < per; i++) c.push_back(op.cores[(w * per + i) % op.cores.size()]);
        for (int i; (i = next++) < int(plans.size());) { R[i] = play(plans[i], sides, op, c, i); const Out& r = R[i]; std::lock_guard<std::mutex> g(mu); std::ostringstream s;
            s << "{\"mode\":\"" << op.mode << "\",\"seed\":" << op.seed << ",\"game\":" << i << ",\"set\":" << r.plan.set << ",\"map\":\"" << esc(r.plan.track.name) << "\",\"seats\":["; for (int k = 0; k < K; k++) s << (k ? "," : "") << "\"" << esc(sides[r.plan.seat[k]].name) << "\"";
            s << "],\"rank\":["; for (int k = 0; k < K; k++) s << (k ? "," : "") << r.rank[k]; s << "],\"score\":["; for (int k = 0; k < K; k++) s << (k ? "," : "") << r.score[k]; s << "],\"passed\":["; for (int k = 0; k < K; k++) s << (k ? "," : "") << r.passed[k]; s << "],\"finish\":["; for (int k = 0; k < K; k++) s << (k ? "," : "") << r.finish[k];
            s << "],\"time\":["; for (int k = 0; k < K; k++) s << (k ? "," : "") << int(r.time[k] * 1000 + .5 * (r.time[k] > 0)) / 1000.; s << "],\"late\":["; for (int k = 0; k < K; k++) s << (k ? "," : "") << r.late[k]; s << "],\"fault\":["; for (int k = 0; k < K; k++) s << (k ? "," : "") << "\"" << esc(r.fault[k]) << "\""; s << "],\"turns\":" << r.turns << ",\"cap\":" << r.cap << ",\"why\":\"" << r.why << "\"}\n";
            if (of) { of << s.str(); of.flush(); }
            if (!op.quiet) { printf("第 %d 局 %s：", i, r.plan.track.name.c_str()); if (op.mode == "ffa") { vector<int> o(K); std::iota(o.begin(), o.end(), 0); std::stable_sort(o.begin(), o.end(), [&](int a, int b) { return r.rank[a] < r.rank[b]; }); for (int k : o) printf("%d.%s(%d点%s) ", r.rank[k], sides[r.plan.seat[k]].name.c_str(), r.passed[k], r.finish[k] ? "冲线" : r.fault[k].empty() ? "" : "犯规"); }
                else if (op.mode == "lap") { if (r.finish[0]) printf("%.3f 回合跑完", r.time[0]); else printf("没跑完，过点 %d，%s", r.passed[0], r.why.c_str()); } else printf("内侧 %s %s 外侧 %s（过点 %d 比 %d，%s）", sides[r.plan.seat[0]].name.c_str(), r.score[0] > .7 ? "胜" : r.score[0] < .3 ? "负" : "平", sides[r.plan.seat[1]].name.c_str(), r.passed[0], r.passed[1], r.why.c_str()); printf("  %d 回合  种子 %u\n", r.turns, op.seed);
                for (int k = 0; k < K; k++) if (!r.fault[k].empty()) printf("    犯规：%s %s\n", sides[r.plan.seat[k]].name.c_str(), r.fault[k].c_str()); fflush(stdout); } } });
    for (auto& t : W) t.join();
    printf("\n%d 局，用时 %.0f 秒\n", int(R.size()), (nowMs() - T) / 1000);
    for (int s = 0; s < K; s++) { double sc = 0, sum = 0, worst = 0, fm = 0; int w = 0, d = 0, l = 0, late = 0, bad = 0, fin = 0, rk[MAXP + 1]{}; double ra = 0; vector<float> ms; double seat[2]{}; int sn[2]{};
        for (auto& r : R) for (int k = 0; k < K; k++) if (r.plan.seat[k] == s) { sc += r.score[k]; w += r.score[k] > .99; d += r.score[k] == .5; l += r.score[k] < .01; ++rk[r.rank[k]]; ra += r.rank[k]; late += r.late[k]; bad += !r.fault[k].empty(); fin += r.finish[k]; fm = std::max(fm, r.firstMs[k]); ms.insert(ms.end(), r.ms[k].begin(), r.ms[k].end()); if (k < 2) { seat[k] += r.score[k]; ++sn[k]; } }
        for (float x : ms) { sum += x; worst = std::max(worst, double(x)); } std::sort(ms.begin(), ms.end()); const int G = int(R.size());
        if (op.mode == "lap") { double t = 0; int c = 0; for (auto& r : R) if (r.finish[0]) t += r.time[0], ++c; printf("  %-16s 跑完 %d/%d 局，平均 %.3f 回合", sides[s].name.c_str(), c, G, c ? t / c : 0.); }
        else if (op.mode == "ffa") { printf("  %-16s 平均名次 %.2f，得分率 %.1f%%，冲线 %d/%d，名次分布", sides[s].name.c_str(), ra / G, 100 * sc / G, fin, G); for (int k = 1; k <= K; k++) printf(" %d", rk[k]); }
        else { printf("  %-16s %d 胜 %d 平 %d 负，得分率 %.1f%%", sides[s].name.c_str(), w, d, l, 100 * sc / G); if (sn[0] && sn[1]) printf("（内侧 %.0f%%，外侧 %.0f%%）", 100 * seat[0] / sn[0], 100 * seat[1] / sn[1]); }
        { std::map<int, std::pair<double, int>> g; for (auto& r : R) for (int k = 0; k < K; k++) if (r.plan.seat[k] == s) { g[r.plan.set].first += r.score[k]; ++g[r.plan.set].second; }   // 同一张图换座位的几局算一组
          double m = 0, v = 0; for (auto& x : g) m += x.second.first / x.second.second; m /= g.size(); for (auto& x : g) v += std::pow(x.second.first / x.second.second - m, 2); if (op.mode != "lap" && g.size() > 1) printf("，误差 ±%.1f%%", 196 * std::sqrt(v / (g.size() - 1) / g.size())); }
        printf("；每回合中位 %.1f 毫秒，最慢 %.1f，首回合最慢 %.0f；超过限时 %d 回合，犯规 %d 局\n", ms.empty() ? 0. : ms[ms.size() / 2], worst, fm, late, bad);
        std::map<string, std::pair<double, int>> g; for (auto& r : R) for (int k = 0; k < K; k++) if (r.plan.seat[k] == s && (op.mode != "lap" || r.finish[0])) { auto& x = g[r.plan.track.name]; x.first += op.mode == "lap" ? r.time[k] : 100 * r.score[k]; ++x.second; }
        if (g.size() > 1) { printf("    分图："); for (auto& x : g) printf(op.mode == "lap" ? "%s %.1f 回合（%d 局）  " : "%s %.0f%%（%d 局）  ", x.first.c_str(), x.second.first / x.second.second, x.second.second); printf("\n"); } }
    return 0;
}
