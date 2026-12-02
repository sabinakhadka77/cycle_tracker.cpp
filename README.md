# Menstrual Cycle Tracking System

A console-based menstrual cycle tracker written in **C++ with C-style file handling**. It lets users register, log their periods, view statistics, and get predictions for their next period, ovulation and fertile window. An admin role manages accounts.

> **Disclaimer:** Educational project. Predictions are estimates only and are not medical advice or a method of contraception.

## Features

**Authentication and security**
- Registration with username and password validation
- Salted, iterated 64-bit password hashing
- Masked password entry
- Account lockout for 5 minutes after 3 failed logins
- Password recovery through a security question, and password change
- Role-based access (User / Admin)
- Audit log of logins, failures, lockouts and admin actions

**Cycle tracking**
- Log period start date, length, flow, symptoms, mood and notes
- View, edit and delete entries, with duplicate, overlap and future-date checks
- Statistics: average, shortest and longest cycle, standard deviation, regularity, average period length
- Predictions: next period, ovulation, fertile window, current cycle day and phase
- Monthly calendar view
- Symptom frequency analysis and health insights
- Export a full report to a text file

**Admin panel**
- List users, system statistics, reset passwords, unlock accounts, delete users, view audit log

## Tech and concepts

| Area | Used |
|------|------|
| C++ | Classes, STL (`vector`, `string`, `sort`), lambdas, streams |
| C | `FILE*` binary I/O (`fopen`/`fread`/`fwrite`), structs, `snprintf`, `sscanf`, `<ctime>` |
| Algorithms | Days-since-epoch date arithmetic, mean and standard deviation, hashing |
| Storage | Binary files: `users.dat`, `cycles_<username>.dat`, plus `audit.log` |

## Build and run

Requires a C++11 compiler (g++, clang or MSVC).

```bash
g++ -std=c++11 -O2 -Wall -o cycle_tracker cycle_tracker.cpp
./cycle_tracker        # Windows: cycle_tracker.exe
```

**Default admin account (first run):** `admin` / `Admin@123`. Change it after first use.

## Project structure

```
cycle_tracker.cpp   Complete source (AuthSystem, CycleTracker, menus)
README.md
.gitignore
```

## Sample screens

```
=== STATISTICS ===
  Entries logged        : 3
  Completed cycles      : 2
  Average cycle length  : 29.0 days
  Variation (std dev)   : 0.0 days  -> Regular

=== CALENDAR ===
  Su   Mo   Tu   We   Th   Fr   Sa
   4    5    6f   7f   8f   9f  10f
  11O  12f  13   14   15   16   17
  P=period  p=predicted  O=ovulation  f=fertile  *=today
```

## Limitations and future work

- The hash scheme is for learning; production systems should use bcrypt or argon2
- Predictions use a simple average of recent cycles
- Possible extensions: GUI, SQLite storage, reminders, data encryption

## Author

Your Name | Roll No. | Course / Semester | Institution
