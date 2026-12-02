/*
 * =====================================================================
 *  MENSTRUAL CYCLE TRACKING SYSTEM  (C + C++ console application)
 * =====================================================================
 *  Language mix:
 *    - C++  : classes, STL (vector, string, sort), streams, lambdas
 *    - C    : FILE* binary I/O (fopen/fread/fwrite), snprintf, sscanf,
 *             struct records, <ctime>, <cstring>
 *
 *  Build:   g++ -std=c++11 -O2 -Wall -o cycle_tracker cycle_tracker.cpp
 *  Run:     ./cycle_tracker          (Windows: cycle_tracker.exe)
 *
 *  Default administrator account (created on first run):
 *      username: admin      password: Admin@123
 *
 *  FEATURES
 *   Authentication & security
 *     - Registration with validation, salted + iterated 64-bit hash
 *     - Login, masked password entry, 3-strike 5-minute account lockout
 *     - Forgot-password via security question, change password
 *     - Role based access (USER / ADMIN), audit log (audit.log)
 *   Cycle tracking
 *     - Log period (start date, length, flow, symptoms, mood, notes)
 *     - View / edit / delete history, overlap + duplicate validation
 *     - Statistics (avg/min/max cycle, std-dev, regularity, avg period)
 *     - Predictions: next period, ovulation, fertile window, cycle phase
 *     - Monthly calendar view with markers
 *     - Symptom frequency analysis and health insights/alerts
 *     - Export full report to a text file
 *   Administration
 *     - List users, system stats, reset password, unlock, delete user,
 *       view audit log
 *
 *  NOTE: Educational project. Predictions are estimates, not medical
 *  advice. The hash scheme is for learning; real systems should use
 *  bcrypt/argon2.
 * =====================================================================
 */

#include <iostream>
#include <fstream>
#include <sstream>
#include <vector>
#include <string>
#include <algorithm>
#include <random>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <iomanip>

#ifdef _WIN32
  #include <conio.h>
#else
  #include <termios.h>
  #include <unistd.h>
#endif

using namespace std;
typedef unsigned long long ull;

/* ------------------------------ constants ------------------------------ */
static const char* USERS_FILE = "users.dat";
static const char* AUDIT_FILE = "audit.log";
static const int   ROLE_USER = 0, ROLE_ADMIN = 1;
static const int   MAX_FAILED = 3;
static const int   LOCK_SECONDS = 300;

static const char* SYMPTOMS[] = {
    "Cramps", "Headache", "Bloating", "Fatigue", "Mood swings",
    "Acne", "Back pain", "Nausea", "Breast tenderness", "Cravings"};
static const int NSYM = 10;

static const char* MOODS[] = {"", "Very low", "Low", "Neutral", "Good", "Great"};
static const char* FLOWS[] = {"", "Light", "Medium", "Heavy"};

static const char* SEC_QUESTIONS[] = {
    "What was the name of your first pet?",
    "What is your mother's maiden name?",
    "What city were you born in?",
    "What was your primary school's name?"};

/* ------------------------------ data records (C-style structs) ------------------------------ */
struct Date { int y, m, d; };

struct User {
    char username[32];
    char fullName[50];
    ull  salt;
    ull  passHash;
    ull  secHash;
    char secQuestion[80];
    int  role;
    int  age;
    int  defaultCycle;
    int  failed;
    time_t lockedUntil;
    time_t created;
};

struct CycleRecord {
    int  id;
    Date start;
    int  periodLen;      /* 0 = still ongoing */
    int  flow;           /* 1..3 */
    unsigned symptoms;   /* bit mask */
    int  mood;           /* 1..5 */
    char notes[100];
};

/* ------------------------------ date utilities ------------------------------ */
static bool isLeap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
static int daysInMonth(int y, int m) {
    static const int dm[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return (m == 2 && isLeap(y)) ? 29 : dm[m - 1];
}
static bool validDate(const Date& d) {
    return d.y >= 1900 && d.y <= 2100 && d.m >= 1 && d.m <= 12 &&
           d.d >= 1 && d.d <= daysInMonth(d.y, d.m);
}
/* days since 1970-01-01 (Howard Hinnant's civil algorithm) */
static long toDays(const Date& dt) {
    int y = dt.y, m = dt.m, d = dt.d;
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long)doe - 719468;
}
static Date fromDays(long z) {
    z += 719468;
    long era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long y = (long)yoe + era * 400;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    unsigned d = doy - (153 * mp + 2) / 5 + 1;
    unsigned m = mp < 10 ? mp + 3 : mp - 9;
    Date r = {(int)(y + (m <= 2)), (int)m, (int)d};
    return r;
}
static Date today() {
    time_t t = time(0);
    tm* lt = localtime(&t);
    Date d = {lt->tm_year + 1900, lt->tm_mon + 1, lt->tm_mday};
    return d;
}
static string dateStr(const Date& d) {
    char buf[48];
    snprintf(buf, sizeof buf, "%04d-%02d-%02d", d.y, d.m, d.d);
    return buf;
}
static string dayStr(long days) { return dateStr(fromDays(days)); }
static int weekday(long days) { return (int)(((days % 7) + 7 + 4) % 7); } /* 0 = Sunday */

/* ------------------------------ console helpers ------------------------------ */
static void clearScreen() {
#ifdef _WIN32
    if (system("cls")) {}
#else
    if (system("clear")) {}
#endif
}
static string trim(const string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}
static string toLower(string s) {
    for (size_t i = 0; i < s.size(); i++) s[i] = (char)tolower((unsigned char)s[i]);
    return s;
}
static string readLine(const string& prompt) {
    cout << prompt << flush;
    string s;
    if (!getline(cin, s)) { cout << "\nInput closed. Goodbye.\n"; exit(0); }
    return trim(s);
}
static int readInt(const string& prompt, int lo, int hi) {
    while (true) {
        string s = readLine(prompt);
        char* end = 0;
        long v = strtol(s.c_str(), &end, 10);
        if (!s.empty() && *end == '\0' && v >= lo && v <= hi) return (int)v;
        cout << "  Enter a number between " << lo << " and " << hi << ".\n";
    }
}
static void waitEnter() { readLine("\nPress Enter to continue..."); }
static void setStr(char* dst, size_t n, const string& s) { snprintf(dst, n, "%s", s.c_str()); }

static string readPassword(const string& prompt) {
    cout << prompt << flush;
    string p;
#ifdef _WIN32
    int c;
    while ((c = _getch()) != '\r' && c != '\n') {
        if (c == 8) { if (!p.empty()) { p.erase(p.size() - 1); cout << "\b \b"; } }
        else { p += (char)c; cout << '*'; }
    }
    cout << "\n";
#else
    termios oldt, newt;
    tcgetattr(STDIN_FILENO, &oldt);
    newt = oldt;
    newt.c_lflag &= ~ECHO;
    tcsetattr(STDIN_FILENO, TCSANOW, &newt);
    if (!getline(cin, p)) exit(0);
    tcsetattr(STDIN_FILENO, TCSANOW, &oldt);
    cout << "\n";
#endif
    return p;
}

static bool readDate(const string& prompt, Date& out, bool defaultToday) {
    while (true) {
        string s = readLine(prompt + (defaultToday ? " [Enter = today]: " : " (YYYY-MM-DD): "));
        if (s.empty() && defaultToday) { out = today(); return true; }
        Date d;
        char extra;
        if (sscanf(s.c_str(), "%d-%d-%d%c", &d.y, &d.m, &d.d, &extra) == 3 && validDate(d)) {
            out = d;
            return true;
        }
        cout << "  Invalid date. Use YYYY-MM-DD (example 2026-03-14).\n";
    }
}

/* ------------------------------ audit log ------------------------------ */
static void logEvent(const string& event) {
    FILE* f = fopen(AUDIT_FILE, "a");
    if (!f) return;
    time_t t = time(0);
    char ts[32];
    strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", localtime(&t));
    fprintf(f, "[%s] %s\n", ts, event.c_str());
    fclose(f);
}

/* ===================================================================== */
/*  AUTHENTICATION                                                        */
/* ===================================================================== */
class AuthSystem {
public:
    vector<User> users;

    static ull hashSecret(const string& s, ull salt) {
        ull h = 1469598103934665603ULL;               /* FNV-1a, iterated */
        for (int round = 0; round < 2000; round++) {
            for (int i = 0; i < 8; i++) { h ^= (salt >> (i * 8)) & 0xFF; h *= 1099511628211ULL; }
            for (size_t i = 0; i < s.size(); i++) { h ^= (unsigned char)s[i]; h *= 1099511628211ULL; }
        }
        return h;
    }
    static ull newSalt() {
        static mt19937_64 rng((ull)random_device()() ^ (ull)time(0));
        return rng();
    }

    void load() {
        users.clear();
        FILE* f = fopen(USERS_FILE, "rb");
        if (!f) return;
        User u;
        while (fread(&u, sizeof(User), 1, f) == 1) users.push_back(u);
        fclose(f);
    }
    void save() {
        FILE* f = fopen(USERS_FILE, "wb");
        if (!f) { cout << "  ERROR: cannot write " << USERS_FILE << "\n"; return; }
        for (size_t i = 0; i < users.size(); i++) fwrite(&users[i], sizeof(User), 1, f);
        fclose(f);
    }
    int find(const string& name) const {
        for (size_t i = 0; i < users.size(); i++)
            if (name == users[i].username) return (int)i;
        return -1;
    }
    void setPassword(User& u, const string& pw) {
        u.salt = newSalt();
        u.passHash = hashSecret(pw, u.salt);
    }
    bool checkPassword(const User& u, const string& pw) const {
        return hashSecret(pw, u.salt) == u.passHash;
    }

    static bool strongPassword(const string& p, string& why) {
        bool dig = false, alpha = false;
        for (size_t i = 0; i < p.size(); i++) {
            if (isdigit((unsigned char)p[i])) dig = true;
            if (isalpha((unsigned char)p[i])) alpha = true;
        }
        if (p.size() < 6) { why = "at least 6 characters"; return false; }
        if (!dig || !alpha) { why = "must contain letters and digits"; return false; }
        return true;
    }
    static bool validUsername(const string& u) {
        if (u.size() < 3 || u.size() > 20) return false;
        for (size_t i = 0; i < u.size(); i++)
            if (!isalnum((unsigned char)u[i]) && u[i] != '_') return false;
        return true;
    }

    string askNewPassword() {
        while (true) {
            string p1 = readPassword("  Password: ");
            string why;
            if (!strongPassword(p1, why)) { cout << "  Weak password: " << why << ".\n"; continue; }
            string p2 = readPassword("  Confirm password: ");
            if (p1 != p2) { cout << "  Passwords do not match.\n"; continue; }
            return p1;
        }
    }

    void init() {
        load();
        if (users.empty()) {
            User a;
            memset(&a, 0, sizeof a);
            setStr(a.username, sizeof a.username, "admin");
            setStr(a.fullName, sizeof a.fullName, "System Administrator");
            setPassword(a, "Admin@123");
            setStr(a.secQuestion, sizeof a.secQuestion, SEC_QUESTIONS[0]);
            a.secHash = hashSecret("admin", a.salt);
            a.role = ROLE_ADMIN;
            a.age = 30;
            a.defaultCycle = 28;
            a.created = time(0);
            users.push_back(a);
            save();
            logEvent("SYSTEM first run: default admin created");
        }
    }

    void registerUser() {
        clearScreen();
        cout << "=== REGISTER NEW ACCOUNT ===\n";
        User u;
        memset(&u, 0, sizeof u);
        string name = readLine("  Full name: ");
        if (name.empty()) { cout << "  Name required.\n"; waitEnter(); return; }
        string un;
        while (true) {
            un = toLower(readLine("  Username (3-20 letters/digits/_): "));
            if (!validUsername(un)) { cout << "  Invalid username.\n"; continue; }
            if (find(un) >= 0) { cout << "  Username already taken.\n"; continue; }
            break;
        }
        setStr(u.username, sizeof u.username, un);
        setStr(u.fullName, sizeof u.fullName, name);
        setPassword(u, askNewPassword());
        cout << "  Security question (for password recovery):\n";
        for (int i = 0; i < 4; i++) cout << "    " << i + 1 << ". " << SEC_QUESTIONS[i] << "\n";
        int q = readInt("  Choose 1-4: ", 1, 4);
        setStr(u.secQuestion, sizeof u.secQuestion, SEC_QUESTIONS[q - 1]);
        string ans;
        while (ans.empty()) ans = toLower(readLine("  Answer: "));
        u.secHash = hashSecret(ans, u.salt);
        u.age = readInt("  Age (10-60): ", 10, 60);
        u.defaultCycle = readInt("  Typical cycle length in days (21-45) [28 if unsure]: ", 21, 45);
        u.role = ROLE_USER;
        u.created = time(0);
        users.push_back(u);
        save();
        logEvent("REGISTER " + un);
        cout << "\n  Account created. You can now log in.\n";
        waitEnter();
    }

    /* returns index of the logged-in user or -1 */
    int login() {
        clearScreen();
        cout << "=== LOGIN ===\n";
        string un = toLower(readLine("  Username: "));
        int i = find(un);
        string pw = readPassword("  Password: ");
        if (i < 0) {
            cout << "  Invalid username or password.\n";
            logEvent("LOGIN_FAIL unknown user '" + un + "'");
            waitEnter();
            return -1;
        }
        User& u = users[i];
        time_t now = time(0);
        if (u.lockedUntil > now) {
            cout << "  Account locked. Try again in " << (long)((u.lockedUntil - now + 59) / 60) << " minute(s).\n";
            waitEnter();
            return -1;
        }
        if (checkPassword(u, pw)) {
            u.failed = 0;
            u.lockedUntil = 0;
            save();
            logEvent("LOGIN_OK " + un);
            return i;
        }
        u.failed++;
        logEvent("LOGIN_FAIL bad password for " + un);
        if (u.failed >= MAX_FAILED) {
            u.lockedUntil = now + LOCK_SECONDS;
            u.failed = 0;
            logEvent("LOCKED " + un);
            cout << "  Too many failed attempts. Account locked for 5 minutes.\n";
        } else {
            cout << "  Invalid username or password. (" << MAX_FAILED - u.failed << " attempt(s) left)\n";
        }
        save();
        waitEnter();
        return -1;
    }

    void forgotPassword() {
        clearScreen();
        cout << "=== PASSWORD RECOVERY ===\n";
        string un = toLower(readLine("  Username: "));
        int i = find(un);
        if (i < 0) { cout << "  Account not found.\n"; waitEnter(); return; }
        User& u = users[i];
        cout << "  Security question: " << u.secQuestion << "\n";
        string ans = toLower(readLine("  Answer: "));
        if (hashSecret(ans, u.salt) != u.secHash) {
            cout << "  Incorrect answer.\n";
            logEvent("RECOVERY_FAIL " + un);
            waitEnter();
            return;
        }
        ull oldSalt = u.salt;
        (void)oldSalt;
        string np = askNewPassword();
        string keepAns = ans;
        setPassword(u, np);                       /* new salt */
        u.secHash = hashSecret(keepAns, u.salt);  /* re-hash answer with new salt */
        u.failed = 0;
        u.lockedUntil = 0;
        save();
        logEvent("RECOVERY_OK " + un);
        cout << "  Password updated.\n";
        waitEnter();
    }

    void changePassword(int idx) {
        User& u = users[idx];
        string old = readPassword("  Current password: ");
        if (!checkPassword(u, old)) { cout << "  Incorrect password.\n"; return; }
        string np = askNewPassword();
        string ans;  /* security answer hash depends on salt, so ask again */
        cout << "  To finish, re-enter your security answer (" << u.secQuestion << ")\n";
        ans = toLower(readLine("  Answer: "));
        if (hashSecret(ans, u.salt) != u.secHash) { cout << "  Incorrect answer. Password not changed.\n"; return; }
        setPassword(u, np);
        u.secHash = hashSecret(ans, u.salt);
        save();
        logEvent(string("PASSWORD_CHANGED ") + u.username);
        cout << "  Password changed.\n";
    }
};

/* ===================================================================== */
/*  CYCLE TRACKER                                                         */
/* ===================================================================== */
struct Stats {
    int cycles;
    double avg, sd;
    int mn, mx;
    double avgPeriod;
};

class CycleTracker {
    string owner;
    int defCycle;
    vector<CycleRecord> recs;

    string fileName() const { return "cycles_" + owner + ".dat"; }
    void sortRecs() {
        sort(recs.begin(), recs.end(), [](const CycleRecord& a, const CycleRecord& b) {
            return toDays(a.start) < toDays(b.start);
        });
    }
    int nextId() const {
        int m = 0;
        for (size_t i = 0; i < recs.size(); i++) m = max(m, recs[i].id);
        return m + 1;
    }
    int findById(int id) const {
        for (size_t i = 0; i < recs.size(); i++) if (recs[i].id == id) return (int)i;
        return -1;
    }
    static string symptomList(unsigned mask) {
        string s;
        for (int i = 0; i < NSYM; i++)
            if (mask & (1u << i)) { if (!s.empty()) s += ", "; s += SYMPTOMS[i]; }
        return s.empty() ? "-" : s;
    }
    unsigned askSymptoms() {
        cout << "  Symptoms (comma separated numbers, 0 = none):\n";
        for (int i = 0; i < NSYM; i++) cout << "    " << setw(2) << i + 1 << ". " << SYMPTOMS[i] << "\n";
        while (true) {
            string s = readLine("  > ");
            for (size_t i = 0; i < s.size(); i++) if (s[i] == ',') s[i] = ' ';
            istringstream in(s);
            int v;
            unsigned mask = 0;
            bool ok = true, any = false;
            while (in >> v) {
                any = true;
                if (v == 0) { mask = 0; continue; }
                if (v < 1 || v > NSYM) { ok = false; break; }
                mask |= 1u << (v - 1);
            }
            if (ok && any && in.eof()) return mask;
            cout << "  Invalid. Example: 1,3,4\n";
        }
    }

public:
    CycleTracker(const string& user, int defaultCycle) : owner(user), defCycle(defaultCycle) { load(); }

    void load() {
        recs.clear();
        FILE* f = fopen(fileName().c_str(), "rb");
        if (!f) return;
        CycleRecord r;
        while (fread(&r, sizeof r, 1, f) == 1) recs.push_back(r);
        fclose(f);
        sortRecs();
    }
    void save() {
        sortRecs();
        FILE* f = fopen(fileName().c_str(), "wb");
        if (!f) { cout << "  ERROR saving data.\n"; return; }
        for (size_t i = 0; i < recs.size(); i++) fwrite(&recs[i], sizeof(CycleRecord), 1, f);
        fclose(f);
    }
    void setDefaultCycle(int d) { defCycle = d; }
    size_t count() const { return recs.size(); }

    /* ---------- add / edit / delete ---------- */
    bool overlaps(const CycleRecord& cand, int ignoreId) const {
        long cs = toDays(cand.start);
        long ce = cs + (cand.periodLen > 0 ? cand.periodLen : 1);
        for (size_t i = 0; i < recs.size(); i++) {
            if (recs[i].id == ignoreId) continue;
            long rs = toDays(recs[i].start);
            long re = rs + (recs[i].periodLen > 0 ? recs[i].periodLen : 1);
            if (cs < re && rs < ce) return true;
        }
        return false;
    }

    void addCycle() {
        clearScreen();
        cout << "=== LOG NEW PERIOD ===\n";
        CycleRecord r;
        memset(&r, 0, sizeof r);
        readDate("  Period start date", r.start, true);
        if (toDays(r.start) > toDays(today())) { cout << "  Start date cannot be in the future.\n"; waitEnter(); return; }
        r.periodLen = readInt("  Period length in days (0 = still ongoing, max 15): ", 0, 15);
        if (overlaps(r, -1)) { cout << "  This overlaps/duplicates an existing period entry.\n"; waitEnter(); return; }
        cout << "  Flow: 1=Light 2=Medium 3=Heavy\n";
        r.flow = readInt("  Flow intensity: ", 1, 3);
        r.symptoms = askSymptoms();
        cout << "  Mood: 1=Very low 2=Low 3=Neutral 4=Good 5=Great\n";
        r.mood = readInt("  Mood: ", 1, 5);
        setStr(r.notes, sizeof r.notes, readLine("  Notes (optional): "));
        r.id = nextId();
        recs.push_back(r);
        save();
        cout << "\n  Entry #" << r.id << " saved.\n";
        waitEnter();
    }

    void printHistory(ostream& os) const {
        if (recs.empty()) { os << "  No entries yet.\n"; return; }
        os << left << setw(5) << "ID" << setw(12) << "Start" << setw(8) << "Days"
           << setw(8) << "Flow" << setw(11) << "Mood" << setw(8) << "Cycle" << "Symptoms\n";
        os << string(78, '-') << "\n";
        for (size_t i = 0; i < recs.size(); i++) {
            const CycleRecord& r = recs[i];
            string cyc = "-";
            if (i + 1 < recs.size()) cyc = to_string(toDays(recs[i + 1].start) - toDays(r.start));
            os << left << setw(5) << r.id << setw(12) << dateStr(r.start)
               << setw(8) << (r.periodLen ? to_string(r.periodLen) : string("ongoing"))
               << setw(8) << FLOWS[r.flow] << setw(11) << MOODS[r.mood]
               << setw(8) << cyc << symptomList(r.symptoms) << "\n";
            if (r.notes[0]) os << "     note: " << r.notes << "\n";
        }
    }
    void viewHistory() {
        clearScreen();
        cout << "=== CYCLE HISTORY ===\n";
        printHistory(cout);
        waitEnter();
    }

    void editCycle() {
        clearScreen();
        cout << "=== EDIT ENTRY ===\n";
        printHistory(cout);
        if (recs.empty()) { waitEnter(); return; }
        int id = readInt("\n  Entry ID to edit (0 = cancel): ", 0, 1000000);
        if (id == 0) return;
        int ix = findById(id);
        if (ix < 0) { cout << "  Not found.\n"; waitEnter(); return; }
        CycleRecord r = recs[ix];
        cout << "  1.Start date 2.Period length 3.Flow 4.Symptoms 5.Mood 6.Notes\n";
        int c = readInt("  Field to change: ", 1, 6);
        switch (c) {
            case 1: readDate("  New start date", r.start, false);
                    if (toDays(r.start) > toDays(today())) { cout << "  Cannot be in the future.\n"; waitEnter(); return; }
                    break;
            case 2: r.periodLen = readInt("  Length (0 = ongoing, max 15): ", 0, 15); break;
            case 3: r.flow = readInt("  Flow 1-3: ", 1, 3); break;
            case 4: r.symptoms = askSymptoms(); break;
            case 5: r.mood = readInt("  Mood 1-5: ", 1, 5); break;
            case 6: setStr(r.notes, sizeof r.notes, readLine("  Notes: ")); break;
        }
        if (overlaps(r, r.id)) { cout << "  Change rejected: overlaps another entry.\n"; waitEnter(); return; }
        recs[ix] = r;
        save();
        cout << "  Updated.\n";
        waitEnter();
    }

    void deleteCycle() {
        clearScreen();
        cout << "=== DELETE ENTRY ===\n";
        printHistory(cout);
        if (recs.empty()) { waitEnter(); return; }
        int id = readInt("\n  Entry ID to delete (0 = cancel): ", 0, 1000000);
        if (id == 0) return;
        int ix = findById(id);
        if (ix < 0) { cout << "  Not found.\n"; waitEnter(); return; }
        if (toLower(readLine("  Type YES to confirm: ")) != "yes") { cout << "  Cancelled.\n"; waitEnter(); return; }
        recs.erase(recs.begin() + ix);
        save();
        cout << "  Deleted.\n";
        waitEnter();
    }

    /* ---------- statistics & prediction ---------- */
    vector<int> cycleLengths() const {
        vector<int> L;
        for (size_t i = 1; i < recs.size(); i++)
            L.push_back((int)(toDays(recs[i].start) - toDays(recs[i - 1].start)));
        return L;
    }
    Stats computeStats() const {
        Stats s;
        memset(&s, 0, sizeof s);
        vector<int> L = cycleLengths();
        s.cycles = (int)L.size();
        if (!L.empty()) {
            double sum = 0;
            s.mn = s.mx = L[0];
            for (size_t i = 0; i < L.size(); i++) { sum += L[i]; s.mn = min(s.mn, L[i]); s.mx = max(s.mx, L[i]); }
            s.avg = sum / L.size();
            double var = 0;
            for (size_t i = 0; i < L.size(); i++) var += (L[i] - s.avg) * (L[i] - s.avg);
            s.sd = sqrt(var / L.size());
        }
        int n = 0;
        double ps = 0;
        for (size_t i = 0; i < recs.size(); i++) if (recs[i].periodLen > 0) { ps += recs[i].periodLen; n++; }
        s.avgPeriod = n ? ps / n : 0;
        return s;
    }
    int predictedCycle() const {          /* weighted toward the last 6 cycles */
        vector<int> L = cycleLengths();
        if (L.empty()) return defCycle;
        size_t from = L.size() > 6 ? L.size() - 6 : 0;
        double sum = 0;
        for (size_t i = from; i < L.size(); i++) sum += L[i];
        return (int)floor(sum / (L.size() - from) + 0.5);
    }
    int predictedPeriodLen() const {
        Stats s = computeStats();
        return s.avgPeriod > 0 ? (int)floor(s.avgPeriod + 0.5) : 5;
    }

    void printStats(ostream& os) const {
        Stats s = computeStats();
        os << "  Entries logged        : " << recs.size() << "\n";
        if (s.cycles == 0) { os << "  Need at least 2 entries to compute cycle statistics.\n"; return; }
        os << fixed << setprecision(1);
        os << "  Completed cycles      : " << s.cycles << "\n";
        os << "  Average cycle length  : " << s.avg << " days\n";
        os << "  Shortest / longest    : " << s.mn << " / " << s.mx << " days\n";
        os << "  Variation (std dev)   : " << s.sd << " days  -> "
           << (s.sd <= 2 ? "Regular" : s.sd <= 4 ? "Slightly irregular" : "Irregular") << "\n";
        if (s.avgPeriod > 0) os << "  Average period length : " << s.avgPeriod << " days\n";
        os.unsetf(ios::floatfield);
    }

    void printPrediction(ostream& os) const {
        if (recs.empty()) { os << "  No data yet. Log a period to get predictions.\n"; return; }
        long last = toDays(recs.back().start);
        int cl = predictedCycle(), pl = predictedPeriodLen();
        long next = last + cl, ov = next - 14, now = toDays(today());
        long cd = now - last + 1;
        os << "  Last period started   : " << dayStr(last) << "  (cycle day " << cd << ")\n";
        os << "  Predicted cycle length: " << cl << " days\n";
        long dn = next - now;
        os << "  Next period expected  : " << dayStr(next) << "  ("
           << (dn > 0 ? "in " + to_string(dn) + " day(s)" : dn == 0 ? string("today")
                                                                    : to_string(-dn) + " day(s) late") << ")\n";
        os << "  Expected period length: " << pl << " days (" << dayStr(next) << " to " << dayStr(next + pl - 1) << ")\n";
        os << "  Estimated ovulation   : " << dayStr(ov) << "\n";
        os << "  Fertile window        : " << dayStr(ov - 5) << " to " << dayStr(ov + 1) << "\n";
        string phase;
        int plen = recs.back().periodLen ? recs.back().periodLen : pl;
        long ovDay = cl - 14;
        if (cd > cl) phase = "Period may be late";
        else if (cd <= plen) phase = "Menstrual";
        else if (cd < ovDay - 1) phase = "Follicular";
        else if (cd <= ovDay + 1) phase = "Ovulation window";
        else phase = "Luteal";
        os << "  Current phase         : " << phase << "\n";
        os << "  (Estimates only; not for contraception or diagnosis.)\n";
    }
    void viewPrediction() {
        clearScreen();
        cout << "=== PREDICTIONS ===\n";
        printPrediction(cout);
        waitEnter();
    }
    void viewStats() {
        clearScreen();
        cout << "=== STATISTICS ===\n";
        printStats(cout);
        waitEnter();
    }

    /* ---------- calendar ---------- */
    void calendar() {
        clearScreen();
        Date t = today();
        cout << "=== CALENDAR ===\n";
        int y = readInt("  Year [2000-2100]: ", 2000, 2100);
        int m = readInt("  Month [1-12]: ", 1, 12);
        const char* names[] = {"", "January", "February", "March", "April", "May", "June", "July",
                               "August", "September", "October", "November", "December"};
        int cl = predictedCycle(), pl = predictedPeriodLen();
        long last = recs.empty() ? 0 : toDays(recs.back().start);
        cout << "\n        " << names[m] << " " << y << "\n";
        cout << "  Su   Mo   Tu   We   Th   Fr   Sa\n";
        Date first = {y, m, 1};
        long f = toDays(first);
        cout << "  ";
        for (int i = 0; i < weekday(f); i++) cout << "     ";
        for (int d = 1; d <= daysInMonth(y, m); d++) {
            long day = f + d - 1;
            char mark = ' ';
            if (!recs.empty()) {
                for (size_t i = 0; i < recs.size(); i++) {
                    long s = toDays(recs[i].start);
                    int len = recs[i].periodLen ? recs[i].periodLen : pl;
                    if (day >= s && day < s + len) mark = 'P';
                }
                for (int k = 1; k <= 3 && mark == ' '; k++) {
                    long ns = last + (long)cl * k;
                    if (day >= ns && day < ns + pl) mark = 'p';
                    else if (day == ns - 14) mark = 'O';
                    else if (day >= ns - 19 && day <= ns - 13) mark = 'f';
                }
            }
            if (t.y == y && t.m == m && t.d == d) mark = '*';
            printf("%2d%c  ", d, mark);
            if (weekday(day) == 6) cout << "\n  ";
        }
        cout << "\n\n  P=period  p=predicted period  O=ovulation  f=fertile  *=today\n";
        waitEnter();
    }

    /* ---------- symptoms & insights ---------- */
    void symptomAnalysis() {
        clearScreen();
        cout << "=== SYMPTOM ANALYSIS ===\n";
        if (recs.empty()) { cout << "  No data.\n"; waitEnter(); return; }
        int cnt[NSYM] = {0};
        for (size_t i = 0; i < recs.size(); i++)
            for (int b = 0; b < NSYM; b++) if (recs[i].symptoms & (1u << b)) cnt[b]++;
        vector<pair<int, int> > order;
        for (int b = 0; b < NSYM; b++) order.push_back(make_pair(cnt[b], b));
        sort(order.begin(), order.end(), [](const pair<int,int>& a, const pair<int,int>& b) { return a.first > b.first; });
        for (size_t i = 0; i < order.size(); i++) {
            if (order[i].first == 0) continue;
            int pct = order[i].first * 100 / (int)recs.size();
            cout << "  " << left << setw(20) << SYMPTOMS[order[i].second] << right << setw(3) << order[i].first
                 << " (" << setw(3) << pct << "%) " << string(pct / 5, '#') << "\n";
        }
        double mood = 0;
        for (size_t i = 0; i < recs.size(); i++) mood += recs[i].mood;
        cout << fixed << setprecision(1) << "\n  Average mood during periods: " << mood / recs.size() << " / 5\n";
        waitEnter();
    }

    void insights() {
        clearScreen();
        cout << "=== HEALTH INSIGHTS ===\n";
        Stats s = computeStats();
        bool any = false;
        if (s.cycles >= 2) {
            if (s.avg < 21) { cout << "  ! Your average cycle is shorter than the typical 21-35 days.\n"; any = true; }
            if (s.avg > 35) { cout << "  ! Your average cycle is longer than the typical 21-35 days.\n"; any = true; }
            if (s.sd > 7)   { cout << "  ! Your cycle length varies a lot (std dev > 7 days).\n"; any = true; }
        }
        if (s.avgPeriod > 7) { cout << "  ! Periods lasting more than 7 days on average.\n"; any = true; }
        if (recs.size() >= 3) {
            int heavy = 0;
            for (size_t i = recs.size() - 3; i < recs.size(); i++) if (recs[i].flow == 3) heavy++;
            if (heavy == 3) { cout << "  ! Heavy flow in your last 3 periods.\n"; any = true; }
        }
        if (!recs.empty()) {
            long late = toDays(today()) - (toDays(recs.back().start) + predictedCycle());
            if (late > 7) { cout << "  ! Your period is " << late << " days late.\n"; any = true; }
        }
        if (!any) cout << "  No concerns detected from your logged data.\n";
        cout << "\n  If any of the above applies, or you have severe pain, consider talking\n"
                "  to a healthcare professional. This tool does not give medical advice.\n";
        waitEnter();
    }

    void exportReport(const User& u) {
        string fn = "report_" + owner + ".txt";
        ofstream out(fn.c_str());
        if (!out) { cout << "  Cannot create " << fn << "\n"; return; }
        out << "MENSTRUAL CYCLE REPORT\n======================\n";
        out << "Name : " << u.fullName << "\nAge  : " << u.age << "\nDate : " << dateStr(today()) << "\n\n";
        out << "STATISTICS\n";      printStats(out);
        out << "\nPREDICTIONS\n";   printPrediction(out);
        out << "\nHISTORY\n";       printHistory(out);
        out.close();
        logEvent("EXPORT " + owner);
        cout << "  Report saved to " << fn << "\n";
    }
};

/* ===================================================================== */
/*  MENUS                                                                 */
/* ===================================================================== */
static void profileMenu(AuthSystem& auth, int idx, CycleTracker& tr) {
    while (true) {
        clearScreen();
        User& u = auth.users[idx];
        cout << "=== PROFILE & SETTINGS ===\n";
        cout << "  Name: " << u.fullName << "\n  Username: " << u.username << "\n  Age: " << u.age
             << "\n  Default cycle length: " << u.defaultCycle << " days\n\n";
        cout << "  1. Change password\n  2. Update default cycle length\n  3. Update age\n  0. Back\n";
        int c = readInt("  Choice: ", 0, 3);
        if (c == 0) return;
        if (c == 1) { auth.changePassword(idx); waitEnter(); }
        if (c == 2) { u.defaultCycle = readInt("  New default (21-45): ", 21, 45); tr.setDefaultCycle(u.defaultCycle); auth.save(); }
        if (c == 3) { u.age = readInt("  Age (10-60): ", 10, 60); auth.save(); }
    }
}

static void userMenu(AuthSystem& auth, int idx) {
    CycleTracker tr(auth.users[idx].username, auth.users[idx].defaultCycle);
    while (true) {
        clearScreen();
        const User& u = auth.users[idx];
        cout << "=== WELCOME, " << u.fullName << " ===\n";
        if (tr.count()) { cout << "\n"; tr.printPrediction(cout); }
        cout << "\n  1. Log new period\n  2. View history\n  3. Edit entry\n  4. Delete entry\n"
                "  5. Statistics\n  6. Predictions\n  7. Calendar\n  8. Symptom analysis\n"
                "  9. Health insights\n 10. Export report\n 11. Profile & settings\n  0. Logout\n";
        int c = readInt("  Choice: ", 0, 11);
        switch (c) {
            case 1: tr.addCycle(); break;
            case 2: tr.viewHistory(); break;
            case 3: tr.editCycle(); break;
            case 4: tr.deleteCycle(); break;
            case 5: tr.viewStats(); break;
            case 6: tr.viewPrediction(); break;
            case 7: tr.calendar(); break;
            case 8: tr.symptomAnalysis(); break;
            case 9: tr.insights(); break;
            case 10: tr.exportReport(u); waitEnter(); break;
            case 11: profileMenu(auth, idx, tr); break;
            case 0: logEvent(string("LOGOUT ") + u.username); return;
        }
    }
}

static void listUsers(AuthSystem& auth) {
    cout << left << setw(4) << "#" << setw(16) << "Username" << setw(24) << "Name" << setw(7) << "Role"
         << setw(6) << "Age" << "Status\n" << string(70, '-') << "\n";
    time_t now = time(0);
    for (size_t i = 0; i < auth.users.size(); i++) {
        const User& u = auth.users[i];
        cout << left << setw(4) << i + 1 << setw(16) << u.username << setw(24) << u.fullName
             << setw(7) << (u.role == ROLE_ADMIN ? "ADMIN" : "USER") << setw(6) << u.age
             << (u.lockedUntil > now ? "LOCKED" : "active") << "\n";
    }
}

static void adminMenu(AuthSystem& auth, int self) {
    while (true) {
        clearScreen();
        cout << "=== ADMIN PANEL (" << auth.users[self].username << ") ===\n"
                "  1. List users\n  2. System statistics\n  3. Reset a user's password\n"
                "  4. Unlock a user\n  5. Delete a user\n  6. View audit log (last 20)\n  0. Logout\n";
        int c = readInt("  Choice: ", 0, 6);
        if (c == 0) { logEvent("LOGOUT admin"); return; }
        if (c == 1) { listUsers(auth); waitEnter(); }
        else if (c == 2) {
            int normal = 0, entries = 0;
            for (size_t i = 0; i < auth.users.size(); i++) {
                if (auth.users[i].role == ROLE_USER) {
                    normal++;
                    CycleTracker t(auth.users[i].username, auth.users[i].defaultCycle);
                    entries += (int)t.count();
                }
            }
            cout << "  Total accounts : " << auth.users.size() << "\n  Regular users  : " << normal
                 << "\n  Cycle entries  : " << entries << "\n";
            waitEnter();
        } else if (c >= 3 && c <= 5) {
            listUsers(auth);
            int n = readInt("  User # (0 = cancel): ", 0, (int)auth.users.size());
            if (n == 0) continue;
            User& u = auth.users[n - 1];
            if (c == 3) {
                string temp = "Temp" + to_string(1000 + rand() % 9000);
                ull oldHashAnswerSalt = u.salt; (void)oldHashAnswerSalt;
                auth.setPassword(u, temp);
                u.secHash = 0;   /* answer must be reset by the user via a fresh account flow */
                auth.save();
                logEvent(string("ADMIN reset password for ") + u.username);
                cout << "  Temporary password for " << u.username << ": " << temp << "\n"
                        "  (Security-question recovery is disabled for this account until re-registered.)\n";
            } else if (c == 4) {
                u.lockedUntil = 0; u.failed = 0; auth.save();
                logEvent(string("ADMIN unlocked ") + u.username);
                cout << "  Unlocked.\n";
            } else {
                if (n - 1 == self) { cout << "  You cannot delete your own account.\n"; }
                else if (toLower(readLine("  Type YES to permanently delete " + string(u.username) + ": ")) == "yes") {
                    string un = u.username;
                    remove(("cycles_" + un + ".dat").c_str());
                    auth.users.erase(auth.users.begin() + (n - 1));
                    if (n - 1 < self) self--;
                    auth.save();
                    logEvent("ADMIN deleted " + un);
                    cout << "  Deleted.\n";
                }
            }
            waitEnter();
        } else if (c == 6) {
            ifstream in(AUDIT_FILE);
            vector<string> lines;
            string l;
            while (getline(in, l)) lines.push_back(l);
            size_t from = lines.size() > 20 ? lines.size() - 20 : 0;
            for (size_t i = from; i < lines.size(); i++) cout << "  " << lines[i] << "\n";
            if (lines.empty()) cout << "  (empty)\n";
            waitEnter();
        }
    }
}

int main() {
    srand((unsigned)time(0));
    AuthSystem auth;
    auth.init();
    while (true) {
        clearScreen();
        cout << "==========================================\n"
                "   MENSTRUAL CYCLE TRACKING SYSTEM\n"
                "==========================================\n"
                "  1. Login\n  2. Register\n  3. Forgot password\n  0. Exit\n";
        int c = readInt("  Choice: ", 0, 3);
        if (c == 0) { cout << "  Take care. Goodbye!\n"; return 0; }
        if (c == 2) auth.registerUser();
        else if (c == 3) auth.forgotPassword();
        else {
            int i = auth.login();
            if (i >= 0) {
                if (auth.users[i].role == ROLE_ADMIN) adminMenu(auth, i);
                else userMenu(auth, i);
            }
        }
    }
}
