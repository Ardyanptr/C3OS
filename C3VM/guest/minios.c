// Cooperative single-address-space kernel. The VM zeroes BSS at load.
typedef unsigned word;
typedef struct {
    word *sp;
    word wake;
    word stack[256] __attribute__((aligned(16)));
} Task;

static Task tasks[2];
static word *kernel_sp;
static Task *current;
static word ticks;
static volatile word mailbox;
extern void switch_stack(word **save, word *next);

static void print(const char *s) {
    while (*s) *(volatile unsigned char *)0x10000000 = *s++;
}

static void sleep_ticks(word n) {
    current->wake = ticks + n;
    switch_stack(&current->sp, kernel_sp);
}

static void producer(void) {
    word ch = '0';
    for (;;) {
        if (!mailbox) {
            mailbox = ch;
            ch = ch == '9' ? '0' : ch + 1;
        }
        sleep_ticks(50);
    }
}

static void terminal(void) {
    for (;;) {
        if (mailbox) {
            print("msg ");
            *(volatile unsigned char *)0x10000000 = mailbox;
            print("\n");
            mailbox = 0;
        }
        sleep_ticks(2);
    }
}

static void spawn(Task *task, void (*entry)(void)) {
    task->sp = task->stack + 256 - 16;
    task->sp[0] = (word)entry;
}

void kernel(void) {
    print("MiniOS boot\n2 tasks ready\n");
    spawn(&tasks[0], producer);
    spawn(&tasks[1], terminal);
    for (;;) {
        for (Task *task = tasks; task != tasks + 2; ++task) {
            if ((int)(ticks - task->wake) < 0) continue;
            current = task;
            switch_stack(&kernel_sp, task->sp);
        }
        // Idle delay in guest instructions, not a wall-clock timer.
        for (word i = 0; i < 5000; ++i) __asm__ volatile ("nop");
        ++ticks;
    }
}
