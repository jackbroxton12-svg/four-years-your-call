/* =====================================================================
 *  FOUR YEARS, YOUR CALL
 *  A text adventure about real college decisions.
 *
 *  STM32 (Cortex-M) PORT. Written in C (this file: story, map, puzzles,
 *  menus) plus ARM Thumb assembly (asm_utils_arm.s: screen output, stat
 *  math, puzzle checks, RNG). Text goes to the debugger console through
 *  semihosting. Call game_main() from your project's main().
 *
 *  Based on the "Four Years, Your Call" flowchart, trimmed so a first-time
 *  player can finish in about 3-5 minutes.
 * ===================================================================== */
#include "port.h"      /* STM32 port: tiny C library, semihosting console */

/* ---------- routines written in assembly (see asm_utils.s) ---------- */
/* (declared in port.h: asm_puts, asm_clamp, asm_in_range, asm_sum_array,
 *  asm_apply_delta, asm_rand_range) */

/* ---------- game data ---------- */
enum { GPA, MONEY, ENERGY, SOCIAL };
enum { ROOM_DORM, ROOM_ADV, ROOM_CAFE, ROOM_CAREER, ROOM_STUDIO, ROOM_HALL, NROOMS };

typedef struct {
    int      stat[4];          /* GPA (x100), Money, Energy, Social            */
    int      hard;             /* 0 = Easy, 1 = Hard                           */
    char     name[32];
    int      cls;              /* chosen character                             */
    int      have[NROOMS];     /* key items collected (one per room)           */
    int      side_done[NROOMS];/* optional side activity used?                 */
    int      choice[NROOMS];   /* which option was picked in each scene        */
    int      loc;              /* where the player is standing                 */
    int      year;             /* 1..4, 5 = graduation day                     */
    int      plan;             /* 1 job, 2 grad school, 3 gap year             */
    unsigned rng;              /* random generator state (never 0)             */
} Game;

static Game G;
static int g_next = -1;      /* the room marked ! on the map */

static const char *ITEM_NAME[NROOMS] = {
    "Planner", "Course Catalog", "Work Schedule", "Resume", "Portfolio", "Diploma"
};
static const char *ROOM_NAME[NROOMS] = {
    "Dorm Room", "Advisor's Office", "Campus Cafe", "Career Center",
    "Capstone Studio", "Commencement Hall"
};
static const char ROOM_KEY[NROOMS] = { 'D', 'A', 'C', 'K', 'S', 'H' };

static const char *CLASS_NAME[3] = { "Scholar", "Social Butterfly", "Hustler" };
static const char *CLASS_DESC[3] = {
    "Bookworm.        GPA +0.30, Social -10",
    "Life of the party. Social +25, GPA -0.10",
    "Side-gig pro.    Money +$300, Energy -10"
};
static const int CLASS_BONUS[3][4] = { {30, 0, 0, -10}, {-10, 0, 0, 25}, {0, 300, -10, 0} };

static const char *MAJOR_NAME[3]  = { "STEM", "Business", "Arts & Humanities" };
static const char *JUNIOR_NAME[3] = { "internship", "semester abroad", "research lab" };

/* ---------- output and input helpers ---------- */

/* Every character the game prints goes through asm_puts (assembly). */
static void say(const char *s) { asm_puts(s); }

static void sayf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    port_vprintf(fmt, ap);          /* prints 63 characters at a time */
    va_end(ap);
}

static void read_line(char *buf, size_t n)
{
    size_t len = 0;
    for (;;) {                                   /* one key at a time from the debugger */
        int c = port_readc();
        if (c < 0) {                             /* console closed */
            say("\n\n  (input closed) Thanks for playing!\n");
            exit(0);
        }
        if (c == '\n') {
#if PORT_ECHO
            port_echo('\n');
#endif
            break;
        }
        if (c == '\r') continue;
        if (c == 8 || c == 127) {                /* backspace */
            if (len > 0) {
                len--;
#if PORT_ECHO
                asm_puts("\b \b");
#endif
            }
            continue;
        }
#if PORT_ECHO
        port_echo(c);
#endif
        if (len + 1 < n) buf[len++] = (char)c;
    }
    buf[len] = '\0';
}

/* Ask until the first letter typed is one of the characters in `valid`. */
static char ask_key(const char *prompt, const char *valid)
{
    char line[64];
    for (;;) {
        say(prompt);
        read_line(line, sizeof line);
        const char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p) {
            char c = (char)toupper((unsigned char)*p);
            if (strchr(valid, c)) return c;
        }
        sayf("  Please type one of: %s\n", valid);
    }
}

/* Ask for a whole number. Returns 1 and fills *out, or 0 if it was not one. */
static int ask_int(const char *prompt, int *out)
{
    char line[64], *end;
    say(prompt);
    read_line(line, sizeof line);
    long v = strtol(line, &end, 10);
    if (end == line) { say("  Please type a number.\n"); return 0; }
    *out = (int)v;
    return 1;
}

static void pause_enter(void)
{
    char b[64];
    say("\n  [Press Enter to continue]");
    read_line(b, sizeof b);
}

/* ---------- ASCII art ---------- */

static const char ART_TITLE[] =
"                _\n"
"               | |\n"
"             __|_|__\n"
"            /_______\\\n"
"        ___/_________\\___\n"
"       /_________________\\\n"
"       |  |  |  |  |  |  |\n"
"       |  |  |  |  |  |  |\n"
"       |__|__|__|__|__|__|\n"
"    ==========================\n"
"\n"
"  ==================================================\n"
"        F O U R   Y E A R S ,   Y O U R   C A L L\n"
"      a text adventure about real college choices\n"
"  ==================================================\n";

static const char *PORTRAIT[3][7] = {
    {   "  ,-------.",   " /  _____  \\",  "|  (O) (O)  |", "|    ___    |",
        " \\  \\___/  /", "  '--|=|--'",   "  [ BOOKS ]" },
    {   "  ,-------.",   " /  ~~~~~  \\",  "|  (^) (^)  |", "|   \\___/   |",
        " \\   ---   /",  "  '-- * --'",   "  [ PARTY ]" },
    {   "  ,-------.",   " /  $$$$$  \\",  "|  (-) (-)  |", "|    ___    |",
        " \\   \\_/   /",  "  '--|$|--'",   "  [ HUSTLE]" }
};

static const char *ROOM_ART[NROOMS] = {
/* dorm */
"        _______________\n"
"       |  ___________  |\n"
"       | |  z  Z  z  | |\n"
"       | |___________| |\n"
"       |_|___________|_|\n",
/* advisor */
"          ______________\n"
"         /_____________/|\n"
"        |   CATALOG    ||\n"
"        |_____________|/\n",
/* cafe */
"              ( (\n"
"               ) )\n"
"           .---------.\n"
"           |  CAFE   |]\n"
"            \\       /\n"
"             '-----'\n",
/* career */
"              _____\n"
"          ___|_____|___\n"
"         |    RESUME   |\n"
"         |_____[==]____|\n",
/* studio */
"          _______________\n"
"         |  ___________  |\n"
"         | | CAPSTONE  | |\n"
"         | |___________| |\n"
"         |_______________|\n"
"            /_________\\\n",
/* hall */
"             _________\n"
"         ___/_________\\___\n"
"        /_________________\\\n"
"              |  ||  |\n"
"              |__||__|    *\n"
};

static const char ART_TROPHY[] =
"            ___________\n"
"       ___ |           | ___\n"
"      /   \\|    #1     |/   \\\n"
"      \\   /|           |\\   /\n"
"       \\_/ \\           / \\_/\n"
"            \\_________/\n"
"               |   |\n"
"              _|___|_\n"
"             |_______|\n";

static const char ART_GAMEOVER[] =
"            _______________\n"
"           |  ___________  |\n"
"           | |           | |\n"
"           | |   . _ .   | |\n"
"           | |___________| |\n"
"           |_______________|\n"
"                 |   |\n";

/* ---------- stats, bars, map ---------- */

static void show_stats(void)
{
    sayf("  GPA %d.%02d  |  Money $%d  |  Energy %d  |  Social %d\n",
         G.stat[GPA] / 100, G.stat[GPA] % 100, G.stat[MONEY], G.stat[ENERGY], G.stat[SOCIAL]);
}

/* Change the four stats. The assembly routine clamps them and, on Hard,
 * makes every loss 1.5x bigger. Then we print what really changed. */
static void apply(int g, int m, int e, int s)
{
    static const char *nm[4] = { "GPA", "Money", "Energy", "Social" };
    int d[4] = { g, m, e, s }, before[4], n, any = 0;
    char line[128];

    memcpy(before, G.stat, sizeof before);
    asm_apply_delta(G.stat, d, G.hard);

    n = snprintf(line, sizeof line, "  >> ");
    for (int i = 0; i < 4; i++) {
        int diff = G.stat[i] - before[i];
        if (!diff) continue;
        any = 1;
        if (i == GPA)
            n += snprintf(line + n, sizeof line - (size_t)n, "GPA %c%d.%02d   ",
                          diff < 0 ? '-' : '+', abs(diff) / 100, abs(diff) % 100);
        else if (i == MONEY)
            n += snprintf(line + n, sizeof line - (size_t)n, "Money %c$%d   ",
                          diff < 0 ? '-' : '+', abs(diff));
        else
            n += snprintf(line + n, sizeof line - (size_t)n, "%s %+d   ", nm[i], diff);
    }
    if (!any) snprintf(line + n, sizeof line - (size_t)n, "(stats already at their limit)");
    strncat(line, "\n", sizeof line - strlen(line) - 1);
    say(line);
}

static void make_bar(char *out, int v, int max)
{
    int filled = asm_clamp(v * 10 / max, 0, 10);
    out[0] = '[';
    for (int i = 0; i < 10; i++) out[1 + i] = (i < filled) ? '#' : '.';
    out[11] = ']';
    out[12] = '\0';
}

static void show_info(void)
{
    char b1[16], b2[16], b3[16];
    make_bar(b1, G.stat[GPA], 400);
    make_bar(b2, G.stat[ENERGY], 100);
    make_bar(b3, G.stat[SOCIAL], 100);
    sayf("\n  ---- %s the %s  (%s mode) ----\n", G.name, CLASS_NAME[G.cls], G.hard ? "HARD" : "EASY");
    sayf("   GPA     %d.%02d  %s\n", G.stat[GPA] / 100, G.stat[GPA] % 100, b1);
    sayf("   Money   $%d\n", G.stat[MONEY]);
    sayf("   Energy  %3d   %s\n", G.stat[ENERGY], b2);
    sayf("   Social  %3d   %s\n", G.stat[SOCIAL], b3);
    say("   Key items: ");
    int any = 0;
    for (int i = 0; i < NROOMS; i++)
        if (G.have[i]) { sayf("%s%s", any ? ", " : "", ITEM_NAME[i]); any = 1; }
    if (!any) say("(none yet)");
    say("\n");
}

/* The campus map: @ = you, ! = next stop, * = key item still to find. */
static void show_map(int next)
{
    static const char *label[NROOMS] = {
        " [D] Dorm Room", " [A] Advisor", " [C] Cafe",
        " [K] Career Ctr", " [S] Studio", " [H] Grad Hall"
    };
    char mk[NROOMS][16];

    for (int i = 0; i < NROOMS; i++)
        snprintf(mk[i], sizeof mk[i], "  %c  %c  %c  %c   ",
                 G.loc == i ? '@' : ' ',
                 next == i ? '!' : ' ',
                 G.have[i] ? ' ' : '*',
                 (i == ROOM_HALL && G.year < 5) ? 'X' : ' ');

    say("\n            ~~~~~~~~~~  C A M P U S   M A P  ~~~~~~~~~~\n\n");
    for (int row = 0; row < 2; row++) {
        int a = row * 3;
        say("   +---------------+     +---------------+     +---------------+\n");
        sayf("   |%-15s|     |%-15s|     |%-15s|\n", label[a], label[a + 1], label[a + 2]);
        sayf("   |%s|-----|%s|-----|%s|\n", mk[a], mk[a + 1], mk[a + 2]);
        say("   +---------------+     +---------------+     +---------------+\n");
        if (row == 0)
            say("           |                     |                     |\n"
                "           +---------------------+---------------------+\n"
                "           |                     |                     |\n");
    }
    say("\n   @ = you are here      ! = your next stop\n"
        "   * = key item not found yet      X = locked\n   Key items: ");
    for (int i = 0; i < NROOMS; i++)
        sayf("[%c] %s  ", G.have[i] ? 'x' : ' ', ITEM_NAME[i]);
    say("\n");
}

/* ---------- puzzles (each returns 1 if solved, 0 if failed) ---------- */

static int tries(void) { return G.hard ? 2 : 3; }

/* PUZZLE 1: roommate quiet-hours agreement (logic) */
static int puzzle_quiet(void)
{
    int left = tries();
    say("\n  --- PUZZLE: Roommate agreement ---\n");
    if (!G.hard) {
        say("  Which quiet-hours deal protects Sam's studying AND Sam's sleep?\n"
            "   1) 11 PM to 7 AM\n"
            "   2) 9 PM to 7 AM\n"
            "   3) 9 PM to 11 PM\n");
        while (left > 0) {
            char c = ask_key("  Your pick (1-3): ", "123");
            if (c == '2') { say("  Sam: \"Perfect! That covers everything.\"\n"); return 1; }
            left--;
            say(c == '1' ? "  Sam: \"But I study from 9 to 11 PM!\"\n"
                         : "  Sam: \"But then I can't sleep until the morning!\"\n");
            if (left) sayf("  (%d tries left)\n", left);
        }
        return 0;
    }
    say("  Type quiet hours as START then END using 24-hour numbers.\n"
        "  Example: \"22 6\" means 10 PM to 6 AM.  Use the clues you collected!\n");
    while (left > 0) {
        char line[128];
        int s, e;
        say("  Start End > ");
        read_line(line, sizeof line);
        if (scan2(line, &s, &e) != 2 || s < 0 || s > 23 || e < 0 || e > 23) {
            say("  Please type two numbers like: 22 6\n");
            continue;
        }
        int len = (e - s + 24) % 24;
        if (s >= 12 && s <= 21 && e >= 7 && e <= 12 && len <= 10) {
            say("  Sam: \"Deal. Study time, sleep AND friends. Nice work!\"\n");
            return 1;
        }
        left--;
        say("  Sam: \"Hmm... that breaks study time, sleep, or the 10-hour limit.\"\n");
        if (left) sayf("  (%d try left)\n", left);
    }
    return 0;
}

/* PUZZLE 2: build a schedule (credits total, checked in assembly) */
static int puzzle_schedule(void)
{
    static const char *name[6] = { "Calculus I", "English Comp", "Biology Lab",
                                   "Psych 101", "Art History", "Intro Seminar" };
    static const int cr[6] = { 4, 3, 4, 3, 3, 1 };
    int left = tries();

    say("\n  --- PUZZLE: Build your schedule ---\n"
        "  Type the course numbers you want, separated by spaces (example: 1 3 5).\n");
    for (int i = 0; i < 6; i++) sayf("   %d) %-14s %d credits\n", i + 1, name[i], cr[i]);
    say(G.hard ? "  Goal: follow the clues you collected.\n"
               : "  Goal: full-time means 12 to 18 credits in total.\n");

    while (left > 0) {
        char line[128];
        int sel[6] = { 0 }, credits[6], n = 0;
        say("  Courses > ");
        read_line(line, sizeof line);
        for (char *t = strtok(line, " ,;"); t; t = strtok(NULL, " ,;")) {
            int k = atoi(t);
            if (k >= 1 && k <= 6 && !sel[k - 1]) { sel[k - 1] = 1; credits[n++] = cr[k - 1]; }
        }
        if (n == 0) { say("  Type at least one course number.\n"); continue; }

        int total = asm_sum_array(credits, n);                 /* assembly adds them */
        sayf("  Your schedule adds up to %d credits.\n", total);
        int ok = G.hard ? (asm_in_range(total, 15, 15) && sel[1])
                        : asm_in_range(total, 12, 18);
        if (ok) { say("  Dr. Rivera stamps the form: \"Approved!\"\n"); return 1; }
        left--;
        if (G.hard) say(total != 15 ? "  Rivera: \"I asked for exactly 15 credits.\"\n"
                                    : "  Rivera: \"English Comp is required for freshmen.\"\n");
        else say("  Rivera: \"Full-time is 12 to 18 credits. Try again.\"\n");
        if (left) sayf("  (%d tries left)\n", left);
    }
    return 0;
}

/* PUZZLE 3: shift conflict (word problem with random numbers) */
static int puzzle_shifts(void)
{
    int free_h, study, rest = 0, cost, answer, guess, left = tries();

    if (!G.hard) {
        free_h = 16 + 4 * asm_rand_range(&G.rng, 3);           /* 16, 20 or 24 */
        study = 8; cost = 4;
        answer = (free_h - study) / cost;
    } else {
        free_h = 20 + asm_rand_range(&G.rng, 5);               /* 20 .. 24 */
        study = 9 + asm_rand_range(&G.rng, 3);                 /* 9 .. 11  */
        rest = 2; cost = 5;
        answer = (free_h - study - rest) / cost;
    }
    say("\n  --- PUZZLE: Shift conflict ---\n");
    if (!G.hard)
        sayf("  This week you have %d free hours. Studying for Friday's exam takes %d hours.\n"
             "  Each shift is 4 hours long. How many shifts can you take?\n", free_h, study);
    else
        sayf("  This week you have %d free hours. Studying takes %d hours and you keep\n"
             "  %d hours for rest. Each shift is 4 hours PLUS 1 hour commute.\n"
             "  How many whole shifts can you take?\n", free_h, study, rest);

    while (left > 0) {
        if (!ask_int("  Shifts > ", &guess)) continue;
        if (guess == answer) { say("  Dana: \"That works. See you Tuesday!\"\n"); return 1; }
        left--;
        say(guess > answer ? "  Dana: \"That's too many - you'd miss your study time.\"\n"
                           : "  Dana: \"You could fit more than that.\"\n");
        if (left) sayf("  (%d %s left)\n", left, left == 1 ? "try" : "tries");
    }
    return 0;
}

/* PUZZLE 4: mock interview (pick the best answers) */
static int puzzle_interview(void)
{
    static const char *q[3] = {
        "\"Tell me about yourself.\"",
        "\"What is your biggest weakness?\"",
        "\"Why should we hire you?\""
    };
    static const char *a[3][3] = {
        { "Recite your whole life story, starting in kindergarten.",
          "Share a short story linking your studies to your goals.",
          "\"I don't know, I just need a job.\"" },
        { "\"I'm a perfectionist.\"",
          "\"I don't have any weaknesses.\"",
          "Name a real one and say how you're improving it." },
        { "Describe a specific result you delivered on a project.",
          "\"Because I'm really nice.\"",
          "\"Because I need the money.\"" }
    };
    static const char right[3] = { '2', '3', '1' };
    int score = 0, need = G.hard ? 3 : 2;

    say("\n  --- PUZZLE: Mock interview ---\n"
        "  Pick the best answer to each question.\n");
    for (int i = 0; i < 3; i++) {
        sayf("\n  Interviewer: %s\n   1) %s\n   2) %s\n   3) %s\n", q[i], a[i][0], a[i][1], a[i][2]);
        char c = ask_key("  Your answer (1-3): ", "123");
        if (c == right[i]) {
            score++;
            if (!G.hard) say("  Great answer!\n");
        } else if (!G.hard) {
            say("  Hmm, not the strongest answer.\n");
        }
    }
    sayf("\n  Interview score: %d out of 3 (you need %d).\n", score, need);
    return score >= need;
}

/* PUZZLE 5: team conflict (put the steps in order) */
static int puzzle_order(void)
{
    int left = tries();
    say("\n  --- PUZZLE: Team conflict ---\n"
        "  Put these steps in the best order. Type four digits, like 1234.\n"
        "   1) Split the tasks by strengths\n"
        "   2) Hold a check-in before the deadline\n"
        "   3) Hear every teammate out\n"
        "   4) Agree on one shared goal\n");
    while (left > 0) {
        char line[64], digits[8];
        int n = 0;
        say("  Order > ");
        read_line(line, sizeof line);
        for (char *p = line; *p && n < 4; p++)
            if (*p >= '1' && *p <= '4') digits[n++] = *p;
        digits[n] = '\0';
        if (n != 4) { say("  Please type four digits from 1 to 4.\n"); continue; }
        if (strcmp(digits, "3412") == 0) {
            say("  The team nods. Everyone feels heard, and the work gets done.\n");
            return 1;
        }
        left--;
        say("  The team argues for another hour... that order doesn't work.\n");
        if (left) sayf("  (%d %s left)\n", left, left == 1 ? "try" : "tries");
    }
    return 0;
}

/* PUZZLE 6: final tally (arithmetic with your own stats) */
static int puzzle_tally(void)
{
    int vals[3] = { G.stat[ENERGY], G.stat[SOCIAL], 4 };
    int n = G.hard ? 3 : 2;
    int answer = asm_sum_array(vals, n);                       /* assembly total */
    int guess, left = tries();

    say("\n  --- PUZZLE: Final tally ---\n");
    show_stats();
    say(G.hard ? "  Enter the code: Energy + Social + 4.\n"
               : "  Enter the code: Energy + Social.\n");
    while (left > 0) {
        if (!ask_int("  Code > ", &guess)) continue;
        if (guess == answer) { say("  *click* The diploma case opens!\n"); return 1; }
        left--;
        say("  The lock stays shut.\n");
        if (left) sayf("  (%d %s left)\n", left, left == 1 ? "try" : "tries");
    }
    say("  A staff member opens the case for you. (Embarrassing, but it works.)\n");
    return 0;
}

/* After talking to family at graduation: pick your plan (gated choices). */
static void plan_choice(void)
{
    say("\n  \"So... what's the plan after graduation?\"\n"
        "   1) Take a job          (needs your Resume from the Career Center)\n"
        "   2) Go to grad school   (needs GPA 3.00 or higher)\n"
        "   3) Take a gap year     (always open)\n");
    for (;;) {
        char c = ask_key("  > ", "123");
        if (c == '1') {
            if (!G.have[ROOM_CAREER]) { say("  You never picked up your Resume! Pick another plan.\n"); continue; }
            G.plan = 1;
        } else if (c == '2') {
            if (G.stat[GPA] < 300) {
                sayf("  Your GPA (%d.%02d) is under 3.00. Pick another plan.\n",
                     G.stat[GPA] / 100, G.stat[GPA] % 100);
                continue;
            }
            G.plan = 2;
        } else {
            G.plan = 3;
        }
        break;
    }
    say("  Your family cheers. Plan locked in!\n");
}

/* ---------- scenes ---------- */

typedef struct {
    int         room;
    const char *title;
    const char *intro;
    const char *npc;
    const char *exam[2];          /* [0] easy text, [1] hard text */
    const char *talk[2];
    const char *puzzle_name;
    int       (*puzzle)(void);
    void      (*after_talk)(void);
    const char *choice_q;         /* NULL = no decision in this scene */
    const char *opt[3];
    const char *res[3];
    int         eff[3][4];
    int         win[4];
    int         lose[4];
} Scene;

static const Scene SCENES[NROOMS] = {
 { ROOM_DORM, "Move-In Day",
   "Move-in day! Your roommate Sam is already unpacking.",
   "Roommate Sam",
   { "Planner note: \"Sam studies 9-11 PM and wakes up at 7 AM.\" Protect BOTH.",
     "Planner note: \"Sam studies 9-11 PM and wakes up at 7 AM.\"" },
   { "Sam: \"Let's set quiet hours that cover my studying AND my sleep!\"",
     "Sam: \"Quiet hours, yes, but max 10 hours in total. My friends visit!\"" },
   "Roommate agreement", puzzle_quiet, NULL,
   "Orientation week - how do you spend it?",
   { "Join a club         (+Social, -Energy)",
     "Visit your advisor   (+GPA, -Social)",
     "Rest and explore     (+Energy)" },
   { "  New friends, less sleep.",
     "  Great study tips, fewer parties.",
     "  Pizza, naps, and a campus tour." },
   { {0, 0, -15, 15}, {10, 0, 0, -5}, {0, 0, 15, 0} },
   {5, 0, 0, 5}, {0, 0, -5, -5} },

 { ROOM_ADV, "Registration",
   "Registration day. Dr. Rivera waves you in.",
   "Dr. Rivera",
   { "Catalog note: \"Full-time means 12 to 18 credits.\"",
     "Catalog note: \"English Comp is required for freshmen.\"" },
   { "Rivera: \"Anything from 12 to 18 credits works. Don't overdo it!\"",
     "Rivera: \"I want EXACTLY 15 credits from you.\"" },
   "Build a schedule", puzzle_schedule, NULL,
   "Pick your major track:",
   { "STEM                (+GPA, -Energy)",
     "Business            (+Social)",
     "Arts & Humanities   (+Energy)" },
   { "  Hard labs, strong grades.",
     "  Networking everywhere.",
     "  Reading under a tree beats a 3 AM lab." },
   { {10, 0, -20, 0}, {0, 0, 0, 15}, {0, 0, 15, 0} },
   {10, 0, 0, 0}, {-10, 0, -5, 0} },

 { ROOM_CAFE, "Part-Time Job",
   "Money is tight. The cafe is hiring, and Manager Dana is at the counter.",
   "Manager Dana",
   { "Work schedule: \"Every shift is 4 hours long.\"",
     "Work schedule: \"Every shift is 4 hours, plus 1 hour to commute.\"" },
   { "Dana: \"Fit in as many shifts as you can, but study for Friday's exam!\"",
     "Dana: \"Keep 2 hours free for rest, too. Burnout is real.\"" },
   "Shift conflict", puzzle_shifts, NULL,
   "Take a part-time job?",
   { "No job              (+Energy, -Money)",
     "10 hours a week     (+Money, -Energy)",
     "20 hours a week     (++Money, -GPA, -Energy)" },
   { "  Free evenings, thin wallet.",
     "  A steady paycheck and a tired smile.",
     "  Rich, tired, and behind on reading." },
   { {0, -50, 15, 0}, {0, 200, -15, 0}, {-15, 400, -10, 0} },
   {0, 50, 0, 0}, {-10, 0, -10, 0} },

 { ROOM_CAREER, "Opportunities",
   "Junior year! Counselor Patel has a stack of brochures.",
   "Counselor Patel",
   { "Your Resume: thin but promising. (You'll want it after graduation!)",
     "Your Resume: thin but promising. (You'll want it after graduation!)" },
   { "Patel: \"Great answers are specific, honest, and show growth.\"",
     "Patel: \"I can't give answers. Think like the interviewer.\"" },
   "Mock interview", puzzle_interview, NULL,
   "Choose your path:",
   { "Internship          (+Money, -Energy)",
     "Study abroad        (-Money, +Social)",
     "Research lab        (+GPA, -Social)" },
   { "  Real work, real paycheck.",
     "  New country, empty wallet.",
     "  Late nights with a patient professor." },
   { {0, 250, -10, 0}, {0, -300, 0, 20}, {15, 0, 0, -10} },
   {5, 50, 0, 5}, {0, 0, 0, -10} },

 { ROOM_STUDIO, "Final Project",
   "Senior year. The studio smells like coffee and panic. Your team is arguing.",
   "Advisor Dr. Chen",
   { "Portfolio note: \"Listen to everyone, agree on a goal, split the work, check in.\"",
     "Portfolio: nothing about teamwork in here." },
   { "Chen: \"Listen first, set a goal, split tasks, then check in.\"",
     "Chen: \"Never split work before a shared goal. Check-ins come last.\n"
     "  And EVERYONE gets heard first.\"" },
   "Team conflict", puzzle_order, NULL,
   "Capstone crunch - your plan?",
   { "All-nighters        (+GPA, --Energy)",
     "Split work fairly   (+Social, +GPA)",
     "Ask for extension   (-GPA, +Energy)" },
   { "  You ship at sunrise, fueled by snacks.",
     "  Everyone pulls their weight.",
     "  Dr. Chen sighs, but agrees." },
   { {15, 0, -30, 0}, {5, 0, -5, 10}, {-10, 0, 10, 0} },
   {5, 0, 0, 10}, {-10, 0, -10, -5} },

 { ROOM_HALL, "Walk the Stage",
   "Cap, gown, and a huge crowd. This is it!",
   "Sam and family",
   { "Case note: \"Lock code = your Energy + your Social.\"",
     "Case note: \"Lock code = your Energy + your Social + 4.\"" },
   { "Sam and your family hug you, crying happy tears.",
     "Sam and your family hug you, crying happy tears." },
   "Final tally", puzzle_tally, plan_choice,
   NULL, { NULL, NULL, NULL }, { NULL, NULL, NULL }, { {0}, {0}, {0} },
   {0, 0, 0, 5}, {0, 0, 0, -5} }
};

static void run_scene(int idx)
{
    const Scene *S = &SCENES[idx];
    int ex = 0, tk = 0, solved;

    G.loc = S->room;
    sayf("\n  ===== %s: %s =====\n\n", ROOM_NAME[S->room], S->title);
    say(ROOM_ART[S->room]);
    sayf("\n  %s\n", S->intro);

    do {
        sayf("\n  1) Examine the %s%s\n"
             "  2) Talk to %s%s\n"
             "  3) Puzzle: %s%s\n"
             "  M) Map   I) Info\n",
             ITEM_NAME[S->room], ex ? " (done)" : "",
             S->npc, tk ? " (done)" : "",
             S->puzzle_name, (ex && tk) ? "" : "  [do 1 and 2 first]");
        char c = ask_key("  > ", "123MI");
        solved = 0;
        if (c == '1') {
            sayf("\n  %s\n", S->exam[G.hard]);
            if (!G.have[S->room]) {
                G.have[S->room] = 1;
                sayf("  ** KEY ITEM FOUND: %s **\n", ITEM_NAME[S->room]);
            }
            ex = 1;
        } else if (c == '2') {
            sayf("\n  %s\n", S->talk[G.hard]);
            if (S->after_talk) S->after_talk();
            tk = 1;
        } else if (c == '3') {
            if (!(ex && tk)) {
                say("  You need clues first! Examine the item and talk to the person.\n");
                continue;
            }
            if (S->puzzle()) {
                say("  *** PUZZLE SOLVED! ***\n");
                apply(S->win[0], S->win[1], S->win[2], S->win[3]);
            } else {
                say("  Puzzle failed... but life goes on.\n");
                apply(S->lose[0], S->lose[1], S->lose[2], S->lose[3]);
            }
            solved = 1;
        } else if (c == 'M') {
            show_map(g_next);
        } else {
            show_info();
        }
    } while (!solved);

    if (S->choice_q) {
        sayf("\n  DECISION - %s\n   1) %s\n   2) %s\n   3) %s\n",
             S->choice_q, S->opt[0], S->opt[1], S->opt[2]);
        int k = ask_key("  > ", "123") - '1';
        G.choice[S->room] = k;
        sayf("%s\n", S->res[k]);
        apply(S->eff[k][0], S->eff[k][1], S->eff[k][2], S->eff[k][3]);
    }
}

/* ---------- optional side activities (exploring the map) ---------- */

static const struct { const char *ask; const char *did; int eff[4]; } SIDE[NROOMS] = {
    { "  Take a quick nap? (y/n) ", "  You nap. You dream of a giant calendar chasing you.", {0, 0, 10, 0} },
    { "  Browse the study-tips shelf? (y/n) ", "  You pick up a great study trick.", {5, 0, -5, 0} },
    { "  Buy a coffee? (costs a little money) (y/n) ", "  Hot, bitter, perfect.", {0, -10, 8, 0} },
    { "  Grab free pizza at an info session? (y/n) ", "  You chat with strangers over pepperoni.", {0, 0, 0, 5} },
    { "  Do a quiet study hour? (y/n) ", "  Silence. Focus. Progress.", {5, 0, -5, 0} },
    { "", "", {0, 0, 0, 0} }
};

static void side_visit(int room)
{
    G.loc = room;
    sayf("\n  You wander over to the %s. Nothing urgent happens here right now.\n", ROOM_NAME[room]);
    if (G.side_done[room]) { say("  You already enjoyed the extra here.\n"); return; }
    if (ask_key(SIDE[room].ask, "YN") == 'Y') {
        say(SIDE[room].did);
        say("\n");
        apply(SIDE[room].eff[0], SIDE[room].eff[1], SIDE[room].eff[2], SIDE[room].eff[3]);
        G.side_done[room] = 1;
    }
}

/* ---------- endings ---------- */

static void lose_screen(const char *title, const char *msg)
{
    say("\n");
    say(ART_GAMEOVER);
    sayf("\n  ==================================================\n"
         "   ENDING: %s\n"
         "  ==================================================\n"
         "  %s\n\n  Final stats:\n", title, msg);
    show_stats();
    say("\n  Every ending is a lesson. Pick \"New Game\" and try a different path!\n");
    pause_enter();
}

/* One row of the diploma box, padded so the right edge lines up. */
static void diploma_line(const char *fmt, ...)
{
    char text[128];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    sayf("  |%-48.48s|\n", text);
}

static void win_screen(void)
{
    const char *title = G.stat[GPA] >= 350 ? "HONORS GRADUATE"
                      : G.stat[GPA] >= 250 ? "BALANCED GRADUATE"
                                           : "SCRAPED BY (BUT YOU MADE IT!)";
    static const char *epilogue[4] = {
        "",
        "Monday morning you start your first real job. Your badge photo is terrible.",
        "The acceptance email lands at 2 AM. You scream into a pillow (happily).",
        "You buy a one-way ticket and a very large backpack. The story continues..."
    };
    char who[32];

    snprintf(who, sizeof who, "%.20s", G.name);
    say("\n  ****************************************************\n"
        "  *     C O N G R A T U L A T I O N S ,   G R A D !   *\n"
        "  ****************************************************\n\n");
    say(ART_TROPHY);
    say("\n");
    say("   ________________________________________________\n"
        "  /                                                \\\n");
    diploma_line("        * * *   DIPLOMA OF GRADUATION   * * *");
    diploma_line("");
    diploma_line("   Awarded to:  %s", who);
    diploma_line("   Honor:       %s", title);
    diploma_line("   Major:       %s", MAJOR_NAME[G.choice[ROOM_ADV]]);
    diploma_line("   Class of:    The Four-Year Quest");
    say("  \\________________________________________________/\n\n");
    sayf("  Difficulty: %s     Character: %s\n", G.hard ? "HARD" : "EASY", CLASS_NAME[G.cls]);
    say("  Final stats:\n");
    show_stats();
    sayf("\n  Along the way you chose a %s for junior year.\n", JUNIOR_NAME[G.choice[ROOM_CAREER]]);
    sayf("  %s\n", epilogue[G.plan]);
    say("\n  YOU WIN! Thanks for playing FOUR YEARS, YOUR CALL.\n");
    pause_enter();
}

/* ---------- the Safety Net (year-end failures) ---------- */

static int tutoring_center(void)
{
    static const char *q[5] = {
        "12 x 12 = ?",
        "If 3x + 4 = 19, what is x?",
        "Which is spelled correctly?  1) recieve   2) receive   3) receeve",
        "What is 15 percent of 200?",
        "Which is the biggest?  1) 3/4   2) 0.8   3) 70 percent"
    };
    static const int ans[5] = { 144, 5, 2, 30, 2 };
    int need = G.hard ? 4 : 3, score = 0;

    say("\n  ------ TUTORING CENTER: PROBATION ------\n"
        "  Tutor Mia slides a study plan across the table: \"Retake the exam. You need\n");
    sayf("  %d out of 5 right (60 percent or better passes). I believe in you!\"\n", need);
    for (int i = 0; i < 5; i++) {
        int g;
        sayf("\n  Question %d: %s\n", i + 1, q[i]);
        while (!ask_int("  Answer > ", &g)) { }
        if (g == ans[i]) { score++; say("  Correct!\n"); } else say("  Not quite.\n");
    }
    sayf("\n  Exam result: %d out of 5.\n", score);
    return score >= need;
}

/* returns 1 = take leave and repeat the year, 0 = withdraw */
static int counseling_center(void)
{
    say("\n  ------ COUNSELING CENTER: BURNOUT ------\n"
        "  Dr. Lee hands you a wellness plan: \"You're running on empty. You can't keep\n"
        "  this up. Let's rebuild your schedule.\"\n"
        "   L) Take a semester of leave (Energy back to 80, repeat this year)\n"
        "   W) Withdraw from school\n");
    if (ask_key("  > ", "LW") == 'L') {
        G.stat[ENERGY] = 80;
        say("  You rest, recover, and come back stronger. You repeat the year.\n");
        return 1;
    }
    return 0;
}

/* returns 0 = passed, 1 = repeat the year, 2 = game over */
static int year_check(void)
{
    int gpa_ok = G.stat[GPA] >= 200, en_ok = G.stat[ENERGY] > 0;

    sayf("\n  YEAR CHECK (need GPA 2.00+ and Energy above 0): GPA %d.%02d, Energy %d -> %s\n",
         G.stat[GPA] / 100, G.stat[GPA] % 100, G.stat[ENERGY],
         (gpa_ok && en_ok) ? "PASSED!" : "NOT PASSED");
    if (gpa_ok && en_ok) return 0;

    say("  The Safety Net catches you!\n");
    if (!gpa_ok) {
        if (!tutoring_center()) {
            lose_screen("ACADEMIC DISMISSAL", "You failed the retake exam. The university parts ways with you.");
            return 2;
        }
        G.stat[GPA] = 200;
        say("  PASSED! Your GPA is set to 2.00 and you resume your year.\n");
    }
    if (G.stat[ENERGY] <= 0) {
        if (counseling_center()) return 1;
        lose_screen("BURNOUT EXIT", "You withdrew to rest. Health comes first, but the degree will wait.");
        return 2;
    }
    return 0;
}

/* ---------- years and the campus hub ---------- */

static const int YEAR_STOPS[5][2] = {
    { ROOM_DORM, ROOM_ADV }, { ROOM_CAFE, -1 }, { ROOM_CAREER, -1 },
    { ROOM_STUDIO, -1 }, { ROOM_HALL, -1 }
};
static const char *YEAR_NAME[5] = {
    "YEAR 1 - FRESHMAN", "YEAR 2 - SOPHOMORE", "YEAR 3 - JUNIOR",
    "YEAR 4 - SENIOR", "GRADUATION DAY"
};
static const char *YEAR_GOAL[5] = {
    "Move in at the Dorm Room, then register at the Advisor's Office.",
    "Money is tight. Find work at the Campus Cafe.",
    "Time to plan your future at the Career Center.",
    "The final project awaits at the Capstone Studio.",
    "Head to the Commencement Hall and walk the stage!"
};

static int room_from_key(char c)
{
    for (int i = 0; i < NROOMS; i++) if (ROOM_KEY[i] == c) return i;
    return -1;
}

static void run_stops(int y)
{
    const int *stops = YEAR_STOPS[y - 1];
    int n = (stops[1] >= 0) ? 2 : 1, done = 0;

    sayf("\n\n  ########  %s  ########\n  %s\n", YEAR_NAME[y - 1], YEAR_GOAL[y - 1]);
    show_stats();
    if (y == 1) show_map(stops[0]);

    while (done < n) {
        int next = stops[done];
        g_next = next;
        sayf("\n  Next stop: %s (!)   Go to: [D]orm [A]dvisor [C]afe [K]Career [S]tudio [H]all\n"
            "  [M]ap  [I]nfo  [Q]uit\n", ROOM_NAME[next]);
        char c = ask_key("  > ", "DACKSHMIQ");
        if (c == 'M') { show_map(next); continue; }
        if (c == 'I') { show_info(); continue; }
        if (c == 'Q') {
            if (ask_key("  Quit the game? (y/n) ", "YN") == 'Y') { say("  Bye!\n"); exit(0); }
            continue;
        }
        int room = room_from_key(c);
        if (room == next) { run_scene(room); done++; }
        else if (room == ROOM_HALL && y < 5)
            say("  The Commencement Hall is locked until Graduation Day.\n");
        else side_visit(room);
    }
}

/* returns 0 = keep going, -1 = game over */
static int play_year(int y)
{
    G.year = y;
    for (;;) {
        run_stops(y);
        if (y == 5) return 0;
        int r = year_check();
        if (r == 0) break;
        if (r == 2) return -1;
        say("\n  Back to the start of the year...\n");
    }
    if (G.stat[ENERGY] < 100) { say("  Summer break:\n"); apply(0, 0, 20, 0); }
    return 0;
}

/* ---------- new game, menus, main ---------- */

static void how_to_play(void)
{
    say("\n  ================ HOW TO PLAY ================\n"
        "  You will live four years of college. Each year you visit a place on the\n"
        "  campus map, then work through it step by step:\n"
        "     1) Examine the key item  -> it gives you a clue\n"
        "     2) Talk to the person    -> another clue\n"
        "     3) Solve the puzzle      -> a bonus if you win, a penalty if you fail\n"
        "     4) Make a decision       -> it changes your stats\n"
        "  Your four stats are GPA, Money, Energy and Social.\n"
        "  At the end of each year you need GPA 2.00 or higher and Energy above 0.\n"
        "  If you slip, the Safety Net gives you one more chance.\n"
        "  Type M any time you see a menu to show the MAP. It marks your position (@),\n"
        "  your next stop (!) and the key items you haven't found yet (*).\n"
        "  Type a letter or number and press Enter. Explore the other rooms for\n"
        "  small bonuses!\n"
        "  EASY: more tries and extra hints.   HARD: fewer tries, vague clues, and\n"
        "  every loss hurts 1.5x more.\n"
        "  Finish all four years and walk the stage to win!\n");
    pause_enter();
}

static void new_game(void)
{
    char line[128];
    int d[4];

    memset(&G, 0, sizeof G);
    G.rng = port_seed() ^ 0x9E3779B9u;           /* SysTick timer value when you press New Game */
    if (G.rng == 0) G.rng = 1;

    say("\n  ---------- NEW GAME ----------\n"
        "  Choose your difficulty:\n"
        "   E) EASY - extra tries, helpful clues, standard penalties\n"
        "   H) HARD - fewer tries, vague clues, losses hurt 1.5x, less starting cash\n");
    G.hard = (ask_key("  > ", "EH") == 'H');

    say("\n  What is your name? ");
    read_line(line, sizeof line);
    char *p = line;
    while (*p == ' ') p++;
    snprintf(G.name, sizeof G.name, "%.20s", *p ? p : "Alex");

    say("\n  Choose your character:\n\n");
    sayf("  %-22s%-22s%-22s\n", "1) Scholar", "2) Social Butterfly", "3) Hustler");
    for (int r = 0; r < 7; r++)
        sayf("  %-22s%-22s%-22s\n", PORTRAIT[0][r], PORTRAIT[1][r], PORTRAIT[2][r]);
    say("\n");
    for (int i = 0; i < 3; i++) sayf("   %d) %s - %s\n", i + 1, CLASS_NAME[i], CLASS_DESC[i]);
    G.cls = ask_key("  > ", "123") - '1';

    /* starting stats from the flowchart: GPA 3.00, $500, Energy 100, Social 50 */
    G.stat[GPA] = 300;
    G.stat[MONEY] = G.hard ? 300 : 500;
    G.stat[ENERGY] = G.hard ? 90 : 100;
    G.stat[SOCIAL] = 50;
    for (int i = 0; i < 4; i++) d[i] = CLASS_BONUS[G.cls][i];
    asm_apply_delta(G.stat, d, 0);                   /* character bonus (assembly) */
    G.loc = ROOM_DORM;
    G.year = 1;

    sayf("\n  Welcome to campus, %s the %s! (%s mode)\n", G.name, CLASS_NAME[G.cls], G.hard ? "HARD" : "EASY");
}

static void run_game(void)
{
    for (int y = 1; y <= 5; y++)
        if (play_year(y) < 0) return;
    win_screen();
}

void game_main(void)
{
    port_init();
    for (;;) {
        say("\n");
        say(ART_TITLE);
        say("\n   1) New Game\n   2) How to Play\n   3) Quit\n");
        char c = ask_key("  > ", "123");
        if (c == '3') break;
        if (c == '2') how_to_play();
        else { new_game(); run_game(); }
    }
    say("\n  Thanks for playing. Goodbye!\n");
}
