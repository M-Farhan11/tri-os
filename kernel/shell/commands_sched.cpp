// CPU scheduling simulator for teaching. It only computes and prints a
// schedule; the real kernel scheduler (kernel/task) is not touched.
#include "asmlib.h"
#include "console.h"
#include "parse.h"
#include "shell.h"

namespace {
// --- Simulation (no printing) ----------------------------------------------------
constexpr int MAX_PROCS = 8;
constexpr int MAX_ARRIVAL = 99;
constexpr int MAX_BURST = 99;
constexpr int MAX_PRIORITY = 9;
constexpr int MAX_QUANTUM = 20;
constexpr int DEFAULT_QUANTUM = 2;
constexpr int IDLE = -1;
// Worst case is Round Robin with q=1: one slice per time unit of work (8 x 99),
// plus at most one idle gap before each process arrives.
constexpr int MAX_SLICES = MAX_PROCS * MAX_BURST + MAX_PROCS;  // 800

struct Proc {
    int arrival, burst, priority;
};

struct Slice {
    int proc;  // index into the process list, or IDLE
    int start, end;
};

struct Schedule {
    char title[64];  // heading above the chart
    char label[32];  // short name for the summary
    Slice slices[MAX_SLICES];
    int count;
    int completion[MAX_PROCS];
};

// Joins a slice to the previous one if the same process simply kept running.
void add_slice(Schedule& s, int proc, int start, int end) {
    if (s.count > 0) {
        Slice& last = s.slices[s.count - 1];
        if (last.proc == proc && last.end == start) {
            last.end = end;
            return;
        }
    }
    if (s.count < MAX_SLICES) s.slices[s.count++] = {proc, start, end};
}

void start_schedule(Schedule& s, const char* title, const char* label) {
    s = {};
    shell_copy(s.title, sizeof(s.title), title);
    shell_copy(s.label, sizeof(s.label), label);
}

// True if process a should run before b (both have arrived).
using Before = bool (*)(const Proc* p, int a, int b);

bool fcfs_before(const Proc* p, int a, int b) {
    if (p[a].arrival != p[b].arrival) return p[a].arrival < p[b].arrival;
    return a < b;
}

bool sjf_before(const Proc* p, int a, int b) {
    if (p[a].burst != p[b].burst) return p[a].burst < p[b].burst;
    return fcfs_before(p, a, b);  // ties: earlier arrival, then lower number
}

bool priority_before(const Proc* p, int a, int b) {
    if (p[a].priority != p[b].priority) return p[a].priority < p[b].priority;  // 1 is the highest
    return fcfs_before(p, a, b);
}

// Whenever the CPU is free, run the best arrived process to the end.
void simulate_nonpreemptive(const Proc* p, int n, Before before, Schedule& s) {
    bool done[MAX_PROCS] = {};
    int time = 0;
    for (int finished = 0; finished < n;) {
        int pick = -1;
        for (int i = 0; i < n; i++) {
            if (!done[i] && p[i].arrival <= time && (pick < 0 || before(p, i, pick))) pick = i;
        }
        if (pick < 0) {  // nothing has arrived: the CPU idles until the next arrival
            int next = -1;
            for (int i = 0; i < n; i++) {
                if (!done[i] && (next < 0 || p[i].arrival < next)) next = p[i].arrival;
            }
            add_slice(s, IDLE, time, next);
            time = next;
            continue;
        }
        add_slice(s, pick, time, time + p[pick].burst);
        time += p[pick].burst;
        s.completion[pick] = time;
        done[pick] = true;
        finished++;
    }
}

void simulate_fcfs(const Proc* p, int n, Schedule& s) {
    start_schedule(s, "FCFS (First Come, First Served)", "FCFS");
    simulate_nonpreemptive(p, n, fcfs_before, s);
}

void simulate_sjf(const Proc* p, int n, Schedule& s) {
    start_schedule(s, "SJF (Shortest Job First, non-preemptive)", "SJF");
    simulate_nonpreemptive(p, n, sjf_before, s);
}

void simulate_priority(const Proc* p, int n, Schedule& s) {
    start_schedule(s, "Priority (non-preemptive, 1 = highest)", "Priority (non-preemptive)");
    simulate_nonpreemptive(p, n, priority_before, s);
}

// What a preemptive algorithm minimises: remaining time (SRTF) or priority number.
using Key = int (*)(const Proc* p, const int* remaining, int i);

int remaining_key(const Proc*, const int* remaining, int i) { return remaining[i]; }
int priority_key(const Proc* p, const int*, int i) { return p[i].priority; }

// Steps one time unit at a time. The best ready process (lowest key, then
// earlier arrival, then lower number) takes over from the running one only
// if its key is strictly lower, so an equal newcomer never preempts.
void simulate_preemptive(const Proc* p, int n, Key key, Schedule& s) {
    int remaining[MAX_PROCS];
    for (int i = 0; i < n; i++) remaining[i] = p[i].burst;
    int time = 0, running = -1;
    for (int finished = 0; finished < n;) {
        int best = -1;
        for (int i = 0; i < n; i++) {
            if (remaining[i] == 0 || p[i].arrival > time) continue;
            if (best < 0) {
                best = i;
                continue;
            }
            int ki = key(p, remaining, i), kb = key(p, remaining, best);
            if (ki < kb || (ki == kb && fcfs_before(p, i, best))) best = i;
        }
        if (best < 0) {  // nothing has arrived: idle until the next arrival
            int next = -1;
            for (int i = 0; i < n; i++) {
                if (remaining[i] > 0 && (next < 0 || p[i].arrival < next)) next = p[i].arrival;
            }
            add_slice(s, IDLE, time, next);
            time = next;
            continue;
        }
        if (running < 0 || key(p, remaining, best) < key(p, remaining, running)) running = best;
        add_slice(s, running, time, time + 1);  // merged with the previous unit if it is the same process
        time++;
        if (--remaining[running] == 0) {
            s.completion[running] = time;
            finished++;
            running = -1;
        }
    }
}

void simulate_srtf(const Proc* p, int n, Schedule& s) {
    start_schedule(s, "SRTF (Shortest Remaining Time First, preemptive)", "SRTF");
    simulate_preemptive(p, n, remaining_key, s);
}

void simulate_priority_preemptive(const Proc* p, int n, Schedule& s) {
    start_schedule(s, "Priority (preemptive, 1 = highest)", "Priority (preemptive)");
    simulate_preemptive(p, n, priority_key, s);
}

// Round Robin. Queue rule: processes that arrive while a slice runs (up to and
// including its end) join the ready queue BEFORE the process it preempted.
void simulate_rr(const Proc* p, int n, int quantum, Schedule& s) {
    char title[24] = "Round Robin (q=";  // + "N)"
    int len = static_cast<int>(strlen(title));
    if (quantum >= 10) title[len++] = static_cast<char>('0' + quantum / 10);
    title[len++] = static_cast<char>('0' + quantum % 10);
    title[len++] = ')';
    title[len] = '\0';
    start_schedule(s, title, title);

    int remaining[MAX_PROCS];
    bool admitted[MAX_PROCS] = {};
    int queue[MAX_PROCS];  // ring; each process is in it at most once
    int head = 0, size = 0;
    auto push = [&](int i) { queue[(head + size++) % MAX_PROCS] = i; };
    // Adds every process that has arrived by `time`, earliest first.
    auto admit = [&](int time) {
        for (;;) {
            int pick = -1;
            for (int i = 0; i < n; i++) {
                if (!admitted[i] && p[i].arrival <= time && (pick < 0 || fcfs_before(p, i, pick))) pick = i;
            }
            if (pick < 0) return;
            admitted[pick] = true;
            push(pick);
        }
    };

    for (int i = 0; i < n; i++) remaining[i] = p[i].burst;
    int time = 0;
    admit(time);
    for (int finished = 0; finished < n;) {
        if (size == 0) {  // nothing ready: idle until the next arrival
            int next = -1;
            for (int i = 0; i < n; i++) {
                if (!admitted[i] && (next < 0 || p[i].arrival < next)) next = p[i].arrival;
            }
            add_slice(s, IDLE, time, next);
            time = next;
            admit(time);
            continue;
        }
        int i = queue[head];
        head = (head + 1) % MAX_PROCS;
        size--;
        int run = remaining[i] < quantum ? remaining[i] : quantum;
        add_slice(s, i, time, time + run);
        time += run;
        remaining[i] -= run;
        admit(time);  // newcomers first...
        if (remaining[i] > 0) {
            push(i);  // ...then the preempted process
        } else {
            s.completion[i] = time;
            finished++;
        }
    }
}

// sum / n in hundredths, rounded, in integer math: 45 / 4 -> 1125 ("11.25").
int hundredths(int sum, int n) { return (sum * 100 + n / 2) / n; }

void averages(const Proc* p, int n, const Schedule& s, int& waiting, int& turnaround) {
    int total_waiting = 0, total_turnaround = 0;
    for (int i = 0; i < n; i++) {
        total_turnaround += s.completion[i] - p[i].arrival;
        total_waiting += s.completion[i] - p[i].arrival - p[i].burst;
    }
    waiting = hundredths(total_waiting, n);
    turnaround = hundredths(total_turnaround, n);
}

// --- Printing ----------------------------------------------------------------------
constexpr int CHART_COLS = 78;  // wrap the Gantt chart to fit the 80-column screen
constexpr int CELL_MAX = 14;    // long bursts are drawn shorter so the chart stays readable

void print_table(const Proc* p, int n) {
    kprintf("Process  Arrival  Burst  Priority\n");
    for (int i = 0; i < n; i++) {
        kprintf("P%-7d %-8d %-6d %d\n", i + 1, p[i].arrival, p[i].burst, p[i].priority);
    }
}

// Writes text into line at column col (the line is pre-filled with spaces).
void put_text(char* line, int col, const char* text) {
    for (; *text && col < CHART_COLS + 4; text++) line[col++] = *text;
}

void put_number(char* line, int col, int value) {
    char digits[12];
    int n = 0;
    do digits[n++] = static_cast<char>('0' + value % 10); while ((value /= 10) > 0);
    char text[12];
    for (int i = 0; i < n; i++) text[i] = digits[n - 1 - i];
    text[n] = '\0';
    put_text(line, col, text);
}

// Bars on one line, the time at each bar on the line below. Each cell is one
// slice, about as wide as its length.
void print_gantt(const Schedule& s) {
    char bars[CHART_COLS + 8], marks[CHART_COLS + 8];
    int i = 0;
    while (i < s.count) {
        memset(bars, ' ', sizeof(bars));
        memset(marks, ' ', sizeof(marks));
        int col = 0;
        bars[0] = '|';
        put_number(marks, 0, s.slices[i].start);
        for (; i < s.count; i++) {
            const Slice& sl = s.slices[i];
            char label[8] = "idle";
            if (sl.proc != IDLE) {
                label[0] = 'P';
                label[1] = static_cast<char>('1' + sl.proc);
                label[2] = '\0';
            }
            int width = sl.end - sl.start + 2;
            int min_width = static_cast<int>(strlen(label)) + 2;
            if (width > CELL_MAX) width = CELL_MAX;
            if (width < min_width) width = min_width;
            if (col > 0 && col + width + 1 > CHART_COLS) break;  // next row
            put_text(bars, col + 2, label);
            col += width + 1;
            bars[col] = '|';
            put_number(marks, col, sl.end);
        }
        bars[col + 1] = '\0';
        int end = CHART_COLS + 7;
        marks[end] = '\0';
        while (end > 0 && marks[end - 1] == ' ') marks[--end] = '\0';
        kprintf("%s\n%s\n", bars, marks);
    }
}

// 1125 -> "11.25"
void format_hundredths(char* out, int value) {
    int p = 0;
    char digits[12];
    int n = 0;
    int whole = value / 100;
    do digits[n++] = static_cast<char>('0' + whole % 10); while ((whole /= 10) > 0);
    while (n > 0) out[p++] = digits[--n];
    out[p++] = '.';
    out[p++] = static_cast<char>('0' + value / 10 % 10);
    out[p++] = static_cast<char>('0' + value % 10);
    out[p] = '\0';
}

void print_schedule(const Proc* p, int n, const Schedule& s) {
    kprintf("\n%s\n", s.title);
    print_gantt(s);
    kprintf("Process  Completion  Turnaround  Waiting\n");
    for (int i = 0; i < n; i++) {
        int turnaround = s.completion[i] - p[i].arrival;
        kprintf("P%-7d %-11d %-11d %d\n", i + 1, s.completion[i], turnaround, turnaround - p[i].burst);
    }
    int waiting, turnaround;
    averages(p, n, s, waiting, turnaround);
    char w[16], t[16];
    format_hundredths(w, waiting);
    format_hundredths(t, turnaround);
    kprintf("Average waiting: %s   Average turnaround: %s\n", w, t);
}

struct Result {
    char label[32];
    int waiting, turnaround;  // hundredths
};

void print_summary(const Result* r, int count) {
    kprintf("\n%-26s %-12s %s\n", "Algorithm", "Avg waiting", "Avg turnaround");
    int best = r[0].waiting;
    for (int i = 0; i < count; i++) {
        char w[16], t[16];
        format_hundredths(w, r[i].waiting);
        format_hundredths(t, r[i].turnaround);
        kprintf("%-26s %-12s %s\n", r[i].label, w, t);
        if (r[i].waiting < best) best = r[i].waiting;
    }
    // Same n for every algorithm, so equal hundredths means an exact tie.
    char b[16];
    format_hundredths(b, best);
    kprintf("Best average waiting time (%s):", b);
    int col = 29 + static_cast<int>(strlen(b));
    bool first = true;
    for (int i = 0; i < count; i++) {
        if (r[i].waiting != best) continue;
        int len = static_cast<int>(strlen(r[i].label));
        if (!first) kprintf(",");
        if (col + 2 + len > CHART_COLS) {  // many ties: continue on an indented line
            kprintf("\n   ");
            col = 3;
        }
        kprintf(" %s", r[i].label);
        col += 2 + len;
        first = false;
    }
    kprintf("\n");
}

// --- Command -----------------------------------------------------------------------
const Proc DEMO[] = {{0, 5, 2}, {1, 3, 1}, {2, 8, 3}, {3, 6, 2}};
Schedule schedule;  // too big for the shell stack (about 10 KB)

bool in_range(const char* text, int low, int high, int& value) {
    uint32_t v;
    if (!parse_u32(text, v) || v < static_cast<uint32_t>(low) || v > static_cast<uint32_t>(high)) return false;
    value = static_cast<int>(v);
    return true;
}

// "arrival:burst:priority", e.g. "0:5:2".
bool parse_proc(const char* text, Proc& proc) {
    char part[3][8];
    int k = 0, len = 0;
    for (; *text; text++) {
        if (*text == ':') {
            if (k == 2) return false;
            part[k++][len] = '\0';
            len = 0;
        } else {
            if (len == 7) return false;
            part[k][len++] = *text;
        }
    }
    part[k][len] = '\0';
    return k == 2 && in_range(part[0], 0, MAX_ARRIVAL, proc.arrival) &&
           in_range(part[1], 1, MAX_BURST, proc.burst) && in_range(part[2], 1, MAX_PRIORITY, proc.priority);
}

// Reads the arguments: "demo" or 1-8 processes, plus an optional q=N anywhere.
bool parse_args(const Args& args, Proc* procs, int& n, int& quantum) {
    n = 0;
    quantum = 0;
    bool demo = false;
    for (int a = 1; a < args.count; a++) {
        const char* arg = args.values[a];
        if (arg[0] == 'q' && arg[1] == '=') {
            if (quantum || !in_range(arg + 2, 1, MAX_QUANTUM, quantum)) return false;
        } else if (strcmp(arg, "demo") == 0) {
            demo = true;
        } else if (n == MAX_PROCS || !parse_proc(arg, procs[n++])) {
            return false;
        }
    }
    if (!quantum) quantum = DEFAULT_QUANTUM;
    if (demo) {
        if (n > 0) return false;
        n = sizeof(DEMO) / sizeof(DEMO[0]);
        for (int i = 0; i < n; i++) procs[i] = DEMO[i];
    }
    return n > 0;
}

void cmd_sched(const Args& args) {
    Proc procs[MAX_PROCS];
    int n, quantum;
    if (!parse_args(args, procs, n, quantum)) {
        kprintf("Usage: sched demo [q=N] | sched <arrival:burst:priority> ... [q=N] "
                "(1-8 processes; arrival 0-99, burst 1-99, priority 1-9, quantum 1-20)\n");
        return;
    }

    print_table(procs, n);
    constexpr int ALGORITHMS = 6;
    Result results[ALGORITHMS];
    for (int k = 0; k < ALGORITHMS; k++) {
        switch (k) {
            case 0: simulate_fcfs(procs, n, schedule); break;
            case 1: simulate_sjf(procs, n, schedule); break;
            case 2: simulate_srtf(procs, n, schedule); break;
            case 3: simulate_rr(procs, n, quantum, schedule); break;
            case 4: simulate_priority(procs, n, schedule); break;
            default: simulate_priority_preemptive(procs, n, schedule); break;
        }
        print_schedule(procs, n, schedule);
        shell_copy(results[k].label, sizeof(results[k].label), schedule.label);
        averages(procs, n, schedule, results[k].waiting, results[k].turnaround);
    }
    print_summary(results, ALGORITHMS);
}

const Command commands[] = {
    {"sched", "sched demo [q=N] | sched <arrival:burst:priority> ... [q=N]",
     "Simulate CPU scheduling (FCFS, SJF, SRTF, RR, Priority) with Gantt charts", 1, cmd_sched},
};
}  // namespace

const CommandGroup sched_commands = {"Scheduling", commands, sizeof(commands) / sizeof(commands[0])};
