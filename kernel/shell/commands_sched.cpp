// CPU scheduling simulator for teaching. It only computes and prints a
// schedule; the real kernel scheduler (kernel/task) is not touched.
#include "asmlib.h"
#include "console.h"
#include "parse.h"
#include "shell.h"

namespace {
// --- Simulation (no printing) ----------------------------------------------------
constexpr int MAX_PROCS = 8;
constexpr int IDLE = -1;
// Non-preemptive: each process runs once, with at most one idle gap before it.
// Preemptive algorithms will need more room.
constexpr int MAX_SLICES = 2 * MAX_PROCS;

struct Proc {
    int arrival, burst, priority;
};

struct Slice {
    int proc;  // index into the process list, or IDLE
    int start, end;
};

struct Schedule {
    const char* name;
    Slice slices[MAX_SLICES];
    int count;
    int completion[MAX_PROCS];
};

void add_slice(Schedule& s, int proc, int start, int end) {
    if (s.count < MAX_SLICES) s.slices[s.count++] = {proc, start, end};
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
    s = {};
    s.name = "FCFS (First Come, First Served)";
    simulate_nonpreemptive(p, n, fcfs_before, s);
}

void simulate_sjf(const Proc* p, int n, Schedule& s) {
    s = {};
    s.name = "SJF (Shortest Job First, non-preemptive)";
    simulate_nonpreemptive(p, n, sjf_before, s);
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

// value / n with two decimals, rounded, in integer math: 45 / 4 -> "11.25".
void print_average(const char* label, int sum, int n) {
    int hundredths = (sum * 100 + n / 2) / n;
    kprintf("%s%d.%02d", label, hundredths / 100, hundredths % 100);
}

void print_schedule(const Proc* p, int n, const Schedule& s) {
    kprintf("\n%s\n", s.name);
    print_gantt(s);
    kprintf("Process  Completion  Turnaround  Waiting\n");
    int total_turnaround = 0, total_waiting = 0;
    for (int i = 0; i < n; i++) {
        int turnaround = s.completion[i] - p[i].arrival;
        int waiting = turnaround - p[i].burst;
        total_turnaround += turnaround;
        total_waiting += waiting;
        kprintf("P%-7d %-11d %-11d %d\n", i + 1, s.completion[i], turnaround, waiting);
    }
    print_average("Average waiting: ", total_waiting, n);
    print_average("   Average turnaround: ", total_turnaround, n);
    kprintf("\n");
}

// --- Command -----------------------------------------------------------------------
const Proc DEMO[] = {{0, 5, 2}, {1, 3, 1}, {2, 8, 3}, {3, 6, 2}};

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
    return k == 2 && in_range(part[0], 0, 99, proc.arrival) && in_range(part[1], 1, 99, proc.burst) &&
           in_range(part[2], 1, 9, proc.priority);
}

void cmd_sched(const Args& args) {
    Proc procs[MAX_PROCS];
    int n = 0;
    if (args.count == 2 && strcmp(args.values[1], "demo") == 0) {
        n = sizeof(DEMO) / sizeof(DEMO[0]);
        for (int i = 0; i < n; i++) procs[i] = DEMO[i];
    } else {
        n = args.count - 1;
        bool ok = n >= 1 && n <= MAX_PROCS;
        for (int i = 0; ok && i < n; i++) ok = parse_proc(args.values[i + 1], procs[i]);
        if (!ok) {
            kprintf("Usage: sched demo | sched <arrival:burst:priority> ... "
                    "(1-8 processes; arrival 0-99, burst 1-99, priority 1-9)\n");
            return;
        }
    }

    print_table(procs, n);
    Schedule s;
    simulate_fcfs(procs, n, s);
    print_schedule(procs, n, s);
    simulate_sjf(procs, n, s);
    print_schedule(procs, n, s);
}

const Command commands[] = {
    {"sched", "sched demo | sched <arrival:burst:priority> ...",
     "Simulate CPU scheduling (FCFS, SJF) with a Gantt chart", 1, cmd_sched},
};
}  // namespace

const CommandGroup sched_commands = {"Scheduling", commands, sizeof(commands) / sizeof(commands[0])};
